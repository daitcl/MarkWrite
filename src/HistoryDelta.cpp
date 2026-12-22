#include "HistoryDelta.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>
#include <QVector>

#include <algorithm>

namespace {

struct Hunk
{
    int at = 0;
    int deleted = 0;
    QStringList inserted;
};

QStringList splitLines(const QString &text)
{
    // KeepEmptyParts is important: a trailing newline is represented by a
    // final empty line, and join('\n') then round-trips the exact text.
    return text.split(QLatin1Char('\n'), Qt::KeepEmptyParts);
}

QVector<QPair<int, int>> matchingLines(const QStringList &a, const QStringList &b)
{
    const int n = a.size();
    const int m = b.size();
    QVector<QPair<int, int>> matches;

    // Myers keeps one frontier snapshot per edit distance. The trace is
    // O((N+M)^2) ints in the worst case, so cap the input well below the
    // point where it could exhaust memory. Large files fall back to one
    // prefix/suffix replace hunk, which is correct and still compressed well.
    if (n + m > 6000 || static_cast<qint64>(n + m) * (n + m) > 16000000LL)
        return matches;

    const int max = n + m;
    const int offset = max;
    QVector<int> v(2 * max + 1, 0);
    QVector<QVector<int>> trace;
    trace.reserve(max + 1);

    int finalD = -1;
    for (int d = 0; d <= max; ++d) {
        trace.append(v);
        bool done = false;
        for (int k = -d; k <= d; k += 2) {
            int x;
            if (k == -d || (k != d && v[k - 1 + offset] < v[k + 1 + offset]))
                x = v[k + 1 + offset];
            else
                x = v[k - 1 + offset] + 1;
            int y = x - k;
            while (x < n && y < m && a.at(x) == b.at(y)) {
                ++x;
                ++y;
            }
            v[k + offset] = x;
            if (x >= n && y >= m) {
                finalD = d;
                done = true;
                break;
            }
        }
        if (done)
            break;
    }

    if (finalD < 0)
        return matches;

    int x = n;
    int y = m;
    for (int d = finalD; d >= 0; --d) {
        const QVector<int> &snapshot = trace.at(d);
        const int k = x - y;
        int prevK;
        if (k == -d || (k != d && snapshot[k - 1 + offset] < snapshot[k + 1 + offset]))
            prevK = k + 1;
        else
            prevK = k - 1;
        const int prevX = snapshot[prevK + offset];
        const int prevY = prevX - prevK;

        while (x > prevX && y > prevY) {
            matches.append(qMakePair(x - 1, y - 1));
            --x;
            --y;
        }
        if (d > 0) {
            if (x == prevX)
                --y; // insertion
            else
                --x; // deletion
        }
    }

    std::reverse(matches.begin(), matches.end());
    return matches;
}

QVector<Hunk> fallbackHunks(const QStringList &a, const QStringList &b)
{
    int prefix = 0;
    while (prefix < a.size() && prefix < b.size() && a.at(prefix) == b.at(prefix))
        ++prefix;
    int suffix = 0;
    while (suffix < a.size() - prefix && suffix < b.size() - prefix
           && a.at(a.size() - 1 - suffix) == b.at(b.size() - 1 - suffix))
        ++suffix;

    Hunk hunk;
    hunk.at = prefix;
    hunk.deleted = a.size() - prefix - suffix;
    hunk.inserted = b.mid(prefix, b.size() - prefix - suffix);
    if (hunk.deleted == 0 && hunk.inserted.isEmpty())
        return {};
    return {hunk};
}

QVector<Hunk> diffLines(const QStringList &a, const QStringList &b)
{
    const QVector<QPair<int, int>> matches = matchingLines(a, b);
    if (matches.isEmpty())
        return fallbackHunks(a, b);

    QVector<Hunk> hunks;
    int ai = 0;
    int bi = 0;
    for (const QPair<int, int> &match : matches) {
        if (match.first > ai || match.second > bi) {
            Hunk hunk;
            hunk.at = ai;
            hunk.deleted = match.first - ai;
            hunk.inserted = b.mid(bi, match.second - bi);
            hunks.append(hunk);
        }
        ai = match.first + 1;
        bi = match.second + 1;
    }
    if (ai < a.size() || bi < b.size()) {
        Hunk hunk;
        hunk.at = ai;
        hunk.deleted = a.size() - ai;
        hunk.inserted = b.mid(bi);
        hunks.append(hunk);
    }
    return hunks;
}

} // namespace

namespace HistoryDelta {

QString sha256Hex(const QByteArray &data)
{
    return QString::fromLatin1(
        QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex());
}

QByteArray makePatch(const QString &parent, const QString &target)
{
    const QStringList parentLines = splitLines(parent);
    const QStringList targetLines = splitLines(target);
    const QVector<Hunk> hunks = diffLines(parentLines, targetLines);

    QJsonArray patchHunks;
    for (const Hunk &hunk : hunks) {
        if (hunk.deleted == 0 && hunk.inserted.isEmpty())
            continue;
        QJsonObject item;
        item.insert(QStringLiteral("at"), hunk.at);
        item.insert(QStringLiteral("del"), hunk.deleted);
        QJsonArray inserted;
        for (const QString &line : hunk.inserted)
            inserted.append(line);
        item.insert(QStringLiteral("ins"), inserted);
        patchHunks.append(item);
    }

    QJsonObject root;
    root.insert(QStringLiteral("v"), 1);
    root.insert(QStringLiteral("parentSha"), sha256Hex(parent.toUtf8()));
    root.insert(QStringLiteral("targetSha"), sha256Hex(target.toUtf8()));
    root.insert(QStringLiteral("hunks"), patchHunks);
    return QJsonDocument(root).toJson(QJsonDocument::Compact);
}

QString applyPatch(const QString &parent, const QByteArray &patch, bool *ok)
{
    if (ok)
        *ok = false;

    QJsonParseError error;
    const QJsonDocument document = QJsonDocument::fromJson(patch, &error);
    if (error.error != QJsonParseError::NoError || !document.isObject())
        return QString();

    const QJsonObject root = document.object();
    if (root.value(QStringLiteral("v")).toInt() != 1)
        return QString();
    if (root.value(QStringLiteral("parentSha")).toString()
        != sha256Hex(parent.toUtf8()))
        return QString();
    const QJsonArray hunks = root.value(QStringLiteral("hunks")).toArray();

    const QStringList parentLines = splitLines(parent);
    QStringList result;
    result.reserve(parentLines.size());
    int position = 0;
    for (const QJsonValue &value : hunks) {
        const QJsonObject hunk = value.toObject();
        const int at = hunk.value(QStringLiteral("at")).toInt(-1);
        const int deleted = hunk.value(QStringLiteral("del")).toInt(-1);
        if (at < position || deleted < 0 || at + deleted > parentLines.size())
            return QString();

        for (int i = position; i < at; ++i)
            result.append(parentLines.at(i));
        const QJsonArray inserted = hunk.value(QStringLiteral("ins")).toArray();
        for (const QJsonValue &line : inserted)
            result.append(line.toString());
        position = at + deleted;
    }
    for (int i = position; i < parentLines.size(); ++i)
        result.append(parentLines.at(i));

    const QString joined = result.join(QLatin1Char('\n'));
    if (root.value(QStringLiteral("targetSha")).toString()
        != sha256Hex(joined.toUtf8()))
        return QString();

    if (ok)
        *ok = true;
    return joined;
}

} // namespace HistoryDelta
