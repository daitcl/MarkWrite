#include "FileIndex.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSet>

#include <algorithm>
#include <functional>

namespace {

QString normalizedExtension(const QString &path)
{
    return QFileInfo(path).suffix().toLower();
}

bool isMarkdownLike(const QString &path)
{
    static const QStringList suffixes = {
        QStringLiteral("md"), QStringLiteral("markdown"), QStringLiteral("mdown"),
        QStringLiteral("mkd"), QStringLiteral("txt")
    };
    return suffixes.contains(normalizedExtension(path));
}

bool isSkippedDirectory(const QString &name)
{
    const QString lower = name.toLower();
    if (lower.startsWith(QLatin1Char('.')))
        return true;
    static const QStringList exact = {
        QStringLiteral("node_modules"), QStringLiteral("dist"), QStringLiteral("build"),
        QStringLiteral("assets"), QStringLiteral("images"), QStringLiteral("target"),
        QStringLiteral("bin"), QStringLiteral("obj"), QStringLiteral("__pycache__"),
        QStringLiteral("vendor"), QStringLiteral("third_party")
    };
    if (exact.contains(lower))
        return true;
    return lower.startsWith(QStringLiteral("build-"));
}

} // namespace

QStringList FileIndex::collectMarkdownFiles(const QString &root, int maxFiles)
{
    QStringList result;
    QFileInfo rootInfo(root);
    if (root.isEmpty() || !rootInfo.exists() || !rootInfo.isDir())
        return result;

    const QString canonicalRoot = rootInfo.canonicalFilePath();
    if (canonicalRoot.isEmpty())
        return result;

    std::function<void(const QDir &, int)> scan = [&](const QDir &dir, int depth) {
        if (result.size() >= maxFiles || depth > 12)
            return;

        const QFileInfoList entries = dir.entryInfoList(
            QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot,
            QDir::Name | QDir::IgnoreCase);
        for (const QFileInfo &entry : entries) {
            if (result.size() >= maxFiles)
                return;
            if (entry.isDir()) {
                if (!isSkippedDirectory(entry.fileName()))
                    scan(QDir(entry.absoluteFilePath()), depth + 1);
                continue;
            }
            if (entry.isFile() && isMarkdownLike(entry.fileName()))
                result.append(entry.absoluteFilePath());
        }
    };

    scan(QDir(canonicalRoot), 0);
    std::sort(result.begin(), result.end(), [&canonicalRoot](const QString &a, const QString &b) {
        const QString ra = QDir(canonicalRoot).relativeFilePath(a).toLower();
        const QString rb = QDir(canonicalRoot).relativeFilePath(b).toLower();
        return ra < rb;
    });
    return result;
}

int FileIndex::fuzzyScore(const QString &query, const QString &path)
{
    const QString q = query.trimmed().toLower();
    if (q.isEmpty())
        return 0;

    const QFileInfo info(path);
    const QString name = info.fileName().toLower();
    const QString full = path.toLower();

    // A literal hit in the filename is the strongest signal. A hit in the
    // directory part still ranks above a scattered subsequence match.
    const int nameHit = name.indexOf(q);
    if (nameHit >= 0)
        return 1200 - nameHit * 8 - q.size();
    const int pathHit = full.indexOf(q);
    if (pathHit >= 0)
        return 900 - pathHit * 2 - full.size();

    // Fuzzy subsequence: "tpg" -> "Typora-guide.md". Consecutive characters
    // and word boundaries get a small bonus to keep results intuitive.
    int score = 0;
    int from = 0;
    int previous = -2;
    for (const QChar &ch : q) {
        const int found = name.indexOf(ch, from);
        if (found < 0) {
            score = 0;
            break;
        }
        score += 10;
        if (found == previous + 1)
            score += 8;
        if (found == 0 || name.at(found - 1) == QLatin1Char('-')
            || name.at(found - 1) == QLatin1Char('_')
            || name.at(found - 1) == QLatin1Char('.')) {
            score += 14;
        }
        previous = found;
        from = found + 1;
    }
    if (score > 0)
        return 300 + score - name.size();

    // Last chance: match the whole relative path.
    int pathScore = 0;
    from = 0;
    for (const QChar &ch : q) {
        const int found = full.indexOf(ch, from);
        if (found < 0) {
            pathScore = 0;
            break;
        }
        pathScore += 6;
        from = found + 1;
    }
    return pathScore > 0 ? 100 + pathScore - full.size() : -1;
}

QStringList FileIndex::filterPaths(const QStringList &paths, const QString &query, int limit)
{
    if (query.trimmed().isEmpty())
        return paths.mid(0, limit > 0 ? limit : paths.size());

    struct Ranked { QString path; int score; int index; };
    QVector<Ranked> ranked;
    ranked.reserve(paths.size());
    for (int i = 0; i < paths.size(); ++i) {
        const int score = fuzzyScore(query, paths.at(i));
        if (score >= 0)
            ranked.append({paths.at(i), score, i});
    }
    std::sort(ranked.begin(), ranked.end(), [](const Ranked &a, const Ranked &b) {
        if (a.score != b.score)
            return a.score > b.score;
        return a.index < b.index;
    });

    QStringList result;
    const int cap = limit > 0 ? qMin(limit, ranked.size()) : ranked.size();
    result.reserve(cap);
    for (int i = 0; i < cap; ++i)
        result.append(ranked.at(i).path);
    return result;
}

QVector<FileSearchHit> FileIndex::searchText(const QString &root, const QString &query,
                                             bool caseSensitive, int maxHits)
{
    QVector<FileSearchHit> hits;
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty() || maxHits <= 0)
        return hits;

    const QStringList files = collectMarkdownFiles(root, 5000);
    const Qt::CaseSensitivity cs = caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
    qint64 bytesRead = 0;

    for (const QString &path : files) {
        if (hits.size() >= maxHits)
            break;
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        if (file.size() > 5 * 1024 * 1024) {
            file.close();
            continue;
        }
        const QByteArray bytes = file.readAll();
        file.close();
        bytesRead += bytes.size();
        if (bytesRead > 96 * 1024 * 1024)
            break;

        const QString text = QString::fromUtf8(bytes);
        if (text.contains(QChar(0)))
            continue;

        const QStringList lines = text.split(QLatin1Char('\n'), Qt::KeepEmptyParts);
        for (int i = 0; i < lines.size() && hits.size() < maxHits; ++i) {
            const QString &line = lines.at(i);
            const int offset = line.indexOf(trimmed, 0, cs);
            if (offset < 0)
                continue;

            QString preview = line.trimmed();
            if (preview.size() > 180) {
                const int context = qMax(0, offset - 54);
                preview = (context > 0 ? QStringLiteral("…") : QString())
                          + line.mid(context, 150).trimmed()
                          + QStringLiteral("…");
            }
            hits.append({path, i + 1, offset + 1, preview});
        }
    }
    return hits;
}
