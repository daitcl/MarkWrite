#include "ImageReferences.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QUrl>

namespace {

QString decodeMarkdownEscapes(const QString &raw)
{
    static const QString escapable = QStringLiteral("\\`*_{}[]()#+-.!<>|~ \"'&");
    QString out;
    out.reserve(raw.size());
    for (int i = 0; i < raw.size(); ++i) {
        const QChar ch = raw.at(i);
        if (ch == QLatin1Char('\\') && i + 1 < raw.size()
            && escapable.contains(raw.at(i + 1))) {
            out += raw.at(++i);
        } else {
            out += ch;
        }
    }
    return out;
}

QString decodeHtmlEntities(const QString &raw)
{
    QString out = raw;
    out.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    out.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    out.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    out.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    out.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return out;
}

bool isRemoteTarget(const QString &target)
{
    const QString lower = target.trimmed().toLower();
    if (lower.isEmpty())
        return true;
    return lower.startsWith(QStringLiteral("http://"))
        || lower.startsWith(QStringLiteral("https://"))
        || lower.startsWith(QStringLiteral("data:"))
        || lower.startsWith(QStringLiteral("//"))
        || lower.startsWith(QStringLiteral("#"))
        || lower.startsWith(QStringLiteral("mailto:"))
        || lower.startsWith(QStringLiteral("ftp://"))
        || lower.startsWith(QStringLiteral("tel:"));
}

QString resolveTargetToLocalPath(const QString &rawTarget, bool angleWrapped,
                                 bool htmlAttribute, const QString &documentPath)
{
    QString target = rawTarget;
    if (angleWrapped)
        target = decodeMarkdownEscapes(target);
    else if (htmlAttribute)
        target = decodeHtmlEntities(target);
    else
        target = decodeMarkdownEscapes(target);
    target = target.trimmed();
    if (isRemoteTarget(target))
        return QString();

    const QString lower = target.toLower();
    if (lower.startsWith(QStringLiteral("file://"))) {
        const QString local = QUrl(target).toLocalFile();
        if (local.isEmpty())
            return QString();
        return QDir::cleanPath(QFileInfo(local).absoluteFilePath());
    }

    QString decoded = QUrl::fromPercentEncoding(target.toUtf8());
    if (decoded.isEmpty())
        decoded = target;
    if (QDir::isAbsolutePath(decoded))
        return QDir::cleanPath(QFileInfo(decoded).absoluteFilePath());

    const QString baseDir = documentPath.trimmed().isEmpty()
        ? QDir::currentPath()
        : QFileInfo(documentPath).absolutePath();
    const QString joined = QDir(baseDir).filePath(decoded);
    return QDir::cleanPath(QFileInfo(joined).absoluteFilePath());
}

QString normalizedComparablePath(const QString &path)
{
    const QFileInfo info(path);
    const QString absolute = info.exists() ? info.canonicalFilePath()
                                           : QDir::cleanPath(info.absoluteFilePath());
    if (absolute.isEmpty())
        return QDir::cleanPath(info.absoluteFilePath());
#ifdef Q_OS_WIN
    return absolute.toLower();
#else
    return absolute;
#endif
}

bool sameLocalPath(const QString &a, const QString &b)
{
    return normalizedComparablePath(a) == normalizedComparablePath(b);
}

QString escapeHtmlAttribute(const QString &value)
{
    QString out = value;
    out.replace(QStringLiteral("&"), QStringLiteral("&amp;"));
    out.replace(QStringLiteral("\""), QStringLiteral("&quot;"));
    out.replace(QStringLiteral("'"), QStringLiteral("&#39;"));
    out.replace(QStringLiteral("<"), QStringLiteral("&lt;"));
    out.replace(QStringLiteral(">"), QStringLiteral("&gt;"));
    return out;
}

bool containsUnsafeMarkdownDestination(const QString &value)
{
    for (const QChar ch : value) {
        if (ch.isSpace() || ch == QLatin1Char('(') || ch == QLatin1Char(')')
            || ch == QLatin1Char('<') || ch == QLatin1Char('>'))
            return true;
    }
    return false;
}

void appendReference(QVector<ImageReference> &out, int start, int end,
                     const QString &rawTarget, bool angleWrapped,
                     bool htmlAttribute, const QString &documentPath)
{
    if (end <= start)
        return;
    const QString localPath = resolveTargetToLocalPath(rawTarget, angleWrapped,
                                                       htmlAttribute, documentPath);
    ImageReference ref;
    ref.start = start;
    ref.end = end;
    ref.target = rawTarget;
    ref.isLocal = !localPath.isEmpty();
    ref.localPath = localPath;
    ref.angleWrapped = angleWrapped;
    ref.htmlAttribute = htmlAttribute;
    out.append(ref);
}

bool isInlineCodeClose(const QString &line, int pos, int runLength)
{
    if (pos + runLength > line.size())
        return false;
    if (pos > 0 && line.at(pos - 1) == QLatin1Char('`'))
        return false;
    if (pos + runLength < line.size()
        && line.at(pos + runLength) == QLatin1Char('`'))
        return false;
    for (int k = 0; k < runLength; ++k) {
        if (line.at(pos + k) != QLatin1Char('`'))
            return false;
    }
    return true;
}

// Scans a single line outside fenced code blocks for Markdown images and inline <img>.
void scanLine(const QString &line, int lineOffset, const QString &documentPath,
              QVector<ImageReference> &out)
{
    const int n = line.size();
    int i = 0;
    while (i < n) {
        const QChar ch = line.at(i);

        // Skip inline code spans so `![x](local.png)` in documentation is ignored.
        if (ch == QLatin1Char('`')) {
            int run = 1;
            while (i + run < n && line.at(i + run) == QLatin1Char('`'))
                ++run;
            int close = -1;
            for (int j = i + run; j + run <= n; ++j) {
                if (isInlineCodeClose(line, j, run)) {
                    close = j;
                    break;
                }
            }
            if (close >= 0) {
                i = close + run;
                continue;
            }
            i += run;
            continue;
        }

        // Markdown inline image: ![alt](destination "optional title")
        if (ch == QLatin1Char('!') && i + 1 < n && line.at(i + 1) == QLatin1Char('[')) {
            int j = i + 2;
            int bracketDepth = 0;
            bool foundClose = false;
            while (j < n) {
                const QChar c = line.at(j);
                if (c == QLatin1Char('\\') && j + 1 < n) {
                    j += 2;
                    continue;
                }
                if (c == QLatin1Char('[')) {
                    ++bracketDepth;
                } else if (c == QLatin1Char(']')) {
                    if (bracketDepth == 0) {
                        foundClose = true;
                        break;
                    }
                    --bracketDepth;
                }
                ++j;
            }
            if (!foundClose || j + 1 >= n || line.at(j + 1) != QLatin1Char('(')) {
                i += 2;
                continue;
            }

            int p = j + 2;
            while (p < n && line.at(p).isSpace())
                ++p;
            if (p >= n) {
                i = j + 2;
                continue;
            }

            int targetStart = -1;
            int targetEnd = -1;
            bool angleWrapped = false;
            int afterTarget = -1;
            if (line.at(p) == QLatin1Char('<')) {
                const int innerStart = p + 1;
                int q = innerStart;
                while (q < n) {
                    if (line.at(q) == QLatin1Char('\\') && q + 1 < n) {
                        q += 2;
                        continue;
                    }
                    if (line.at(q) == QLatin1Char('>'))
                        break;
                    ++q;
                }
                if (q >= n) {
                    i = p + 1;
                    continue;
                }
                targetStart = innerStart;
                targetEnd = q;
                angleWrapped = true;
                afterTarget = q + 1;
            } else {
                const int innerStart = p;
                int q = p;
                int parenDepth = 0;
                while (q < n) {
                    const QChar c = line.at(q);
                    if (c == QLatin1Char('\\') && q + 1 < n) {
                        q += 2;
                        continue;
                    }
                    if (c == QLatin1Char('(')) {
                        ++parenDepth;
                        ++q;
                        continue;
                    }
                    if (c == QLatin1Char(')')) {
                        if (parenDepth == 0)
                            break;
                        --parenDepth;
                        ++q;
                        continue;
                    }
                    if (c.isSpace())
                        break;
                    ++q;
                }
                targetStart = innerStart;
                targetEnd = q;
                afterTarget = q;
            }

            if (targetEnd <= targetStart || afterTarget < 0) {
                i = p + 1;
                continue;
            }

            // Confirm this is a complete image link with a closing parenthesis.
            bool hasClosing = false;
            int q = afterTarget;
            QChar quote;
            int parenDepth = 0;
            while (q < n) {
                const QChar c = line.at(q);
                if (c == QLatin1Char('\\') && q + 1 < n) {
                    q += 2;
                    continue;
                }
                if (!quote.isNull()) {
                    if (c == quote)
                        quote = QChar();
                    ++q;
                    continue;
                }
                if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
                    quote = c;
                    ++q;
                    continue;
                }
                if (c == QLatin1Char('(')) {
                    ++parenDepth;
                    ++q;
                    continue;
                }
                if (c == QLatin1Char(')')) {
                    if (parenDepth == 0) {
                        hasClosing = true;
                        break;
                    }
                    --parenDepth;
                }
                ++q;
            }
            if (!hasClosing) {
                i = p + 1;
                continue;
            }

            const QString rawTarget = line.mid(targetStart, targetEnd - targetStart);
            appendReference(out, lineOffset + targetStart, lineOffset + targetEnd,
                            rawTarget, angleWrapped, false, documentPath);
            i = q + 1;
            continue;
        }

        // Inline HTML image: <img ... src="..."> with quoted or unquoted src.
        if (ch == QLatin1Char('<') && i + 4 <= n
            && line.mid(i, 4).compare(QStringLiteral("<img"), Qt::CaseInsensitive) == 0
            && (i + 4 == n || line.at(i + 4).isSpace()
                || line.at(i + 4) == QLatin1Char('>')
                || line.at(i + 4) == QLatin1Char('/'))) {
            int q = i + 4;
            QChar quote;
            while (q < n) {
                const QChar c = line.at(q);
                if (!quote.isNull()) {
                    if (c == quote)
                        quote = QChar();
                    ++q;
                    continue;
                }
                if (c == QLatin1Char('"') || c == QLatin1Char('\'')) {
                    quote = c;
                    ++q;
                    continue;
                }
                if (c == QLatin1Char('>'))
                    break;
                ++q;
            }
            if (q >= n) {
                ++i;
                continue;
            }
            const int tagStart = i;
            const int tagEnd = q + 1;
            const QString tag = line.mid(tagStart, tagEnd - tagStart);
            static const QRegularExpression srcRe(
                QStringLiteral("\\bsrc\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+))"),
                QRegularExpression::CaseInsensitiveOption);
            const QRegularExpressionMatch match = srcRe.match(tag);
            if (match.hasMatch()) {
                int group = -1;
                for (int g = 1; g <= 3; ++g) {
                    if (match.capturedStart(g) >= 0) {
                        group = g;
                        break;
                    }
                }
                if (group > 0) {
                    const int start = tagStart + match.capturedStart(group);
                    const int end = tagStart + match.capturedEnd(group);
                    appendReference(out, lineOffset + start, lineOffset + end,
                                    match.captured(group), false, true, documentPath);
                }
            }
            i = tagEnd;
            continue;
        }

        ++i;
    }
}

bool lineStartsOrEndsFence(const QString &line, bool &inFence, QChar &fenceChar,
                           int &fenceLen)
{
    int spaces = 0;
    while (spaces < line.size() && spaces < 3 && line.at(spaces) == QLatin1Char(' '))
        ++spaces;
    if (spaces >= line.size())
        return false;
    const QChar c = line.at(spaces);
    if (c != QLatin1Char('`') && c != QLatin1Char('~'))
        return false;
    int run = 0;
    while (spaces + run < line.size() && line.at(spaces + run) == c)
        ++run;
    if (run < 3)
        return false;
    if (!inFence) {
        // Backtick fence info string cannot contain a backtick (CommonMark).
        if (c == QLatin1Char('`') && line.mid(spaces + run).contains(QLatin1Char('`')))
            return false;
        inFence = true;
        fenceChar = c;
        fenceLen = run;
        return true;
    }
    if (c != fenceChar || run < fenceLen)
        return false;
    for (int i = spaces + run; i < line.size(); ++i) {
        if (!line.at(i).isSpace())
            return false;
    }
    inFence = false;
    fenceChar = QChar();
    fenceLen = 0;
    return true;
}

} // namespace

QVector<ImageReference> findImageReferences(const QString &markdown,
                                            const QString &documentPath)
{
    QVector<ImageReference> refs;
    bool inFence = false;
    QChar fenceChar;
    int fenceLen = 0;

    int lineStart = 0;
    while (lineStart <= markdown.size()) {
        int lineEnd = markdown.indexOf(QLatin1Char('\n'), lineStart);
        if (lineEnd < 0)
            lineEnd = markdown.size();
        int contentEnd = lineEnd;
        if (contentEnd > lineStart && markdown.at(contentEnd - 1) == QLatin1Char('\r'))
            --contentEnd;
        const QString line = markdown.mid(lineStart, contentEnd - lineStart);

        if (lineStartsOrEndsFence(line, inFence, fenceChar, fenceLen)) {
            // Fence marker lines are never image content.
        } else if (!inFence) {
            scanLine(line, lineStart, documentPath, refs);
        }

        if (lineEnd >= markdown.size())
            break;
        lineStart = lineEnd + 1;
    }
    return refs;
}

QString resolveLocalImagePath(const QString &target, const QString &documentPath)
{
    QString raw = target.trimmed();
    bool angleWrapped = false;
    if (raw.size() >= 2 && raw.startsWith(QLatin1Char('<')) && raw.endsWith(QLatin1Char('>'))) {
        raw = raw.mid(1, raw.size() - 2);
        angleWrapped = true;
    }
    return resolveTargetToLocalPath(raw, angleWrapped, false, documentPath);
}

QString replaceLocalImagePath(const QString &markdown, const QString &documentPath,
                              const QString &absolutePath, const QString &newTarget)
{
    const QString replacementUrl = newTarget.trimmed();
    if (replacementUrl.isEmpty())
        return markdown;

    const QVector<ImageReference> refs = findImageReferences(markdown, documentPath);
    QVector<ImageReference> matches;
    for (const ImageReference &ref : refs) {
        if (ref.isLocal && ref.localPath == absolutePath)
            matches.append(ref);
        else if (ref.isLocal && sameLocalPath(ref.localPath, absolutePath))
            matches.append(ref);
    }
    if (matches.isEmpty())
        return markdown;

    QString result = markdown;
    for (int i = matches.size() - 1; i >= 0; --i) {
        const ImageReference &ref = matches.at(i);
        QString replacement;
        if (ref.htmlAttribute) {
            replacement = escapeHtmlAttribute(replacementUrl);
        } else if (!ref.angleWrapped && containsUnsafeMarkdownDestination(replacementUrl)) {
            replacement = QStringLiteral("<%1>").arg(replacementUrl);
        } else {
            replacement = replacementUrl;
        }
        result.replace(ref.start, ref.end - ref.start, replacement);
    }
    return result;
}