#include "ImageReferences.h"

#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <QtGlobal>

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
    auto resolvedLocalPath = [](const QString &path) {
        const QFileInfo info(path);
        if (info.exists())
            return QDir::cleanPath(info.absoluteFilePath());
        // “重新加载所有图片”会给 src 追加 ?mw_reload=...，这里按真实文件路径解码。
        const int query = path.indexOf(QLatin1Char('?'));
        if (query > 0) {
            const QFileInfo base(path.left(query));
            if (base.exists())
                return QDir::cleanPath(base.absoluteFilePath());
        }
        return QDir::cleanPath(info.absoluteFilePath());
    };
    if (QDir::isAbsolutePath(decoded))
        return resolvedLocalPath(decoded);

    const QString baseDir = documentPath.trimmed().isEmpty()
        ? QDir::currentPath()
        : QFileInfo(documentPath).absolutePath();
    const QString joined = QDir(baseDir).filePath(decoded);
    return resolvedLocalPath(joined);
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
                     int fullStart, int fullEnd, const QString &rawTarget,
                     const QString &alt, bool angleWrapped, bool htmlAttribute,
                     bool isHtml, int zoomPercent, const QString &documentPath)
{
    if (end <= start)
        return;
    const QString localPath = resolveTargetToLocalPath(rawTarget, angleWrapped,
                                                       htmlAttribute, documentPath);
    ImageReference ref;
    ref.start = start;
    ref.end = end;
    ref.fullStart = fullStart;
    ref.fullEnd = fullEnd;
    ref.target = rawTarget;
    ref.alt = alt;
    ref.isLocal = !localPath.isEmpty();
    ref.localPath = localPath;
    ref.angleWrapped = angleWrapped;
    ref.htmlAttribute = htmlAttribute;
    ref.isHtml = isHtml;
    ref.zoomPercent = qBound(1, zoomPercent, 1000);
    out.append(ref);
}

QString htmlAttributeValue(const QString &tag, const QString &name)
{
    const QRegularExpression re(
        QStringLiteral("\\b%1\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+))")
            .arg(QRegularExpression::escape(name)),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch match = re.match(tag);
    if (!match.hasMatch())
        return QString();
    QString value = match.captured(1);
    if (value.isEmpty())
        value = match.captured(2);
    if (value.isEmpty())
        value = match.captured(3);
    return decodeHtmlEntities(value);
}

int htmlZoomPercent(const QString &tag)
{
    const QRegularExpression styleRe(
        QStringLiteral("\\bstyle\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+))"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch styleMatch = styleRe.match(tag);
    if (!styleMatch.hasMatch())
        return 100;
    QString style = styleMatch.captured(1);
    if (style.isEmpty())
        style = styleMatch.captured(2);
    if (style.isEmpty())
        style = styleMatch.captured(3);
    const QRegularExpression zoomRe(QStringLiteral("(?:^|;)\\s*zoom\\s*:\\s*(\\d+)\\s*%"),
                                    QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch zoomMatch = zoomRe.match(style);
    if (!zoomMatch.hasMatch())
        return 100;
    return qBound(1, zoomMatch.captured(1).toInt(), 1000);
}

QString htmlImageTag(const QString &src, const QString &alt, int zoomPercent)
{
    QString tag = QStringLiteral("<img src=\"%1\" alt=\"%2\"")
                      .arg(escapeHtmlAttribute(src), escapeHtmlAttribute(alt));
    if (zoomPercent != 100)
        tag += QStringLiteral(" style=\"zoom:%1%;\"").arg(zoomPercent);
    tag += QStringLiteral(" />");
    return tag;
}

QString htmlImageTagWithZoom(const QString &tag, int percent)
{
    static const QRegularExpression styleRe(
        QStringLiteral("\\bstyle\\s*=\\s*(?:\"([^\"]*)\"|'([^']*)'|([^\\s>]+))"),
        QRegularExpression::CaseInsensitiveOption);
    const QRegularExpressionMatch styleMatch = styleRe.match(tag);
    QString style = styleMatch.hasMatch() ? styleMatch.captured(1) : QString();
    if (style.isEmpty() && styleMatch.hasMatch())
        style = styleMatch.captured(2);
    if (style.isEmpty() && styleMatch.hasMatch())
        style = styleMatch.captured(3);

    QStringList declarations;
    for (const QString &part : style.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const QString trimmed = part.trimmed();
        if (trimmed.isEmpty())
            continue;
        if (trimmed.startsWith(QStringLiteral("zoom"), Qt::CaseInsensitive))
            continue;
        declarations.append(trimmed);
    }
    if (percent != 100)
        declarations.append(QStringLiteral("zoom:%1%").arg(percent));
    const QString newStyle = declarations.join(QStringLiteral("; "));

    QString result = tag;
    if (styleMatch.hasMatch()) {
        const int start = styleMatch.capturedStart(0);
        const int length = styleMatch.capturedLength(0);
        if (newStyle.isEmpty())
            result.remove(start, length);
        else
            result.replace(start, length,
                           QStringLiteral("style=\"%1\"").arg(escapeHtmlAttribute(newStyle)));
        return result;
    }
    if (newStyle.isEmpty())
        return result;

    int insertAt = result.size();
    if (result.endsWith(QStringLiteral("/>")))
        insertAt -= 2;
    else if (result.endsWith(QLatin1Char('>')))
        insertAt -= 1;
    while (insertAt > 0 && result.at(insertAt - 1).isSpace())
        --insertAt;
    result.insert(insertAt,
                  QStringLiteral(" style=\"%1\"").arg(escapeHtmlAttribute(newStyle)));
    return result;
}

QString markdownImageSyntax(const QString &target, const QString &alt)
{
    QString escapedAlt = alt;
    escapedAlt.replace(QStringLiteral("\\"), QStringLiteral("\\\\"));
    escapedAlt.replace(QStringLiteral("["), QStringLiteral("\\["));
    escapedAlt.replace(QStringLiteral("]"), QStringLiteral("\\]"));
    QString destination = target;
    if (containsUnsafeMarkdownDestination(destination))
        destination = QStringLiteral("<%1>").arg(destination);
    return QStringLiteral("![%1](%2)").arg(escapedAlt, destination);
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
            const QString alt = decodeMarkdownEscapes(line.mid(i + 2, j - (i + 2)));
            appendReference(out, lineOffset + targetStart, lineOffset + targetEnd,
                            lineOffset + i, lineOffset + q + 1, rawTarget, alt,
                            angleWrapped, false, false, 100, documentPath);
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
                                    lineOffset + tagStart, lineOffset + tagEnd,
                                    match.captured(group), htmlAttributeValue(tag, QStringLiteral("alt")),
                                    false, true, true, htmlZoomPercent(tag), documentPath);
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

QString decodedImageTarget(const ImageReference &reference)
{
    QString target = reference.target.trimmed();
    if (reference.isHtml)
        return decodeHtmlEntities(target);
    return decodeMarkdownEscapes(target);
}

QString replaceImageTarget(const QString &markdown, const QString &documentPath,
                           const QString &source, const QString &newTarget)
{
    const QString replacementUrl = newTarget.trimmed();
    if (replacementUrl.isEmpty())
        return markdown;
    const QVector<ImageReference> matches =
        findImageReferencesForSource(markdown, documentPath, source);
    if (matches.isEmpty())
        return markdown;

    QString result = markdown;
    for (int i = matches.size() - 1; i >= 0; --i) {
        const ImageReference &ref = matches.at(i);
        QString replacement;
        if (ref.htmlAttribute) {
            replacement = escapeHtmlAttribute(replacementUrl);
        } else if (!ref.angleWrapped
                   && containsUnsafeMarkdownDestination(replacementUrl)) {
            replacement = QStringLiteral("<%1>").arg(replacementUrl);
        } else {
            replacement = replacementUrl;
        }
        result.replace(ref.start, ref.end - ref.start, replacement);
    }
    return result;
}

bool sameLocalFilePath(const QString &left, const QString &right)
{
    if (left.trimmed().isEmpty() || right.trimmed().isEmpty())
        return false;
    return sameLocalPath(left, right);
}

bool imageReferenceMatchesSource(const ImageReference &reference,
                                 const QString &documentPath,
                                 const QString &source)
{
    const QString wanted = source.trimmed();
    if (wanted.isEmpty())
        return false;
    if (reference.isLocal) {
        const QString sourceLocal = resolveLocalImagePath(wanted, documentPath);
        if (!sourceLocal.isEmpty() && sameLocalPath(reference.localPath, sourceLocal))
            return true;
        if (reference.target.trimmed() == wanted)
            return true;
        return false;
    }
    const QString target = reference.isHtml ? decodeHtmlEntities(reference.target.trimmed())
                                             : reference.target.trimmed();
    if (target == wanted)
        return true;
    // Vditor/Chromium may percent-encode characters in the rendered src.
    return QUrl::fromPercentEncoding(target.toUtf8()) == QUrl::fromPercentEncoding(wanted.toUtf8());
}

QVector<ImageReference> findImageReferencesForSource(const QString &markdown,
                                                     const QString &documentPath,
                                                     const QString &source)
{
    QVector<ImageReference> matches;
    for (const ImageReference &ref : findImageReferences(markdown, documentPath)) {
        if (imageReferenceMatchesSource(ref, documentPath, source))
            matches.append(ref);
    }
    return matches;
}

QString convertImageSyntax(const QString &markdown, const QString &documentPath,
                           const QString &source, bool toHtml, int zoomPercent)
{
    const QVector<ImageReference> matches =
        findImageReferencesForSource(markdown, documentPath, source);
    if (matches.isEmpty())
        return markdown;

    QString result = markdown;
    for (int i = matches.size() - 1; i >= 0; --i) {
        const ImageReference &ref = matches.at(i);
        if (ref.fullEnd <= ref.fullStart)
            continue;
        QString replacement;
        if (toHtml) {
            if (ref.isHtml) {
                if (zoomPercent >= 0) {
                    replacement = htmlImageTagWithZoom(
                        markdown.mid(ref.fullStart, ref.fullEnd - ref.fullStart),
                        qBound(25, zoomPercent, 400));
                } else {
                    continue;
                }
            } else {
                const QString src = decodeMarkdownEscapes(ref.target);
                const int zoom = zoomPercent > 0 ? qBound(25, zoomPercent, 400)
                                                  : ref.zoomPercent;
                replacement = htmlImageTag(src, ref.alt, zoom);
            }
        } else {
            if (!ref.isHtml)
                continue;
            replacement = markdownImageSyntax(decodeHtmlEntities(ref.target), ref.alt);
        }
        result.replace(ref.fullStart, ref.fullEnd - ref.fullStart, replacement);
    }
    return result;
}

QString setImageZoom(const QString &markdown, const QString &documentPath,
                     const QString &source, int percent)
{
    const int zoom = qBound(25, percent, 400);
    const QVector<ImageReference> matches =
        findImageReferencesForSource(markdown, documentPath, source);
    if (matches.isEmpty())
        return markdown;

    QString result = markdown;
    for (int i = matches.size() - 1; i >= 0; --i) {
        const ImageReference &ref = matches.at(i);
        if (ref.fullEnd <= ref.fullStart)
            continue;
        QString replacement;
        if (ref.isHtml) {
            const QString raw = markdown.mid(ref.fullStart, ref.fullEnd - ref.fullStart);
            replacement = htmlImageTagWithZoom(raw, zoom);
        } else if (zoom != 100) {
            replacement = htmlImageTag(decodeMarkdownEscapes(ref.target), ref.alt, zoom);
        } else {
            continue;
        }
        if (replacement != markdown.mid(ref.fullStart, ref.fullEnd - ref.fullStart))
            result.replace(ref.fullStart, ref.fullEnd - ref.fullStart, replacement);
    }
    return result;
}

QString removeImageReferences(const QString &markdown, const QString &documentPath,
                              const QString &source)
{
    const QVector<ImageReference> matches =
        findImageReferencesForSource(markdown, documentPath, source);
    if (matches.isEmpty())
        return markdown;

    QString result = markdown;
    for (int i = matches.size() - 1; i >= 0; --i) {
        const ImageReference &ref = matches.at(i);
        if (ref.fullEnd > ref.fullStart)
            result.remove(ref.fullStart, ref.fullEnd - ref.fullStart);
    }
    return result;
}

QString replaceEmptyImagePlaceholder(const QString &markdown, int line, int column,
                                     const QString &imageMarkdown, int *newColumn)
{
    if (imageMarkdown.isEmpty())
        return markdown;
    const int targetLine = qMax(1, line);
    int lineStart = 0;
    int currentLine = 1;
    while (currentLine < targetLine) {
        const int newline = markdown.indexOf(QLatin1Char('\n'), lineStart);
        if (newline < 0) {
            lineStart = markdown.size();
            break;
        }
        lineStart = newline + 1;
        ++currentLine;
    }
    int lineEnd = markdown.indexOf(QLatin1Char('\n'), lineStart);
    if (lineEnd < 0)
        lineEnd = markdown.size();
    if (lineEnd > lineStart && markdown.at(lineEnd - 1) == QLatin1Char('\r'))
        --lineEnd;

    const QString placeholder = QStringLiteral("![]()");
    const int placeholderLen = placeholder.size();
    int offset = lineStart + qBound(0, column - 1, lineEnd - lineStart);
    if (offset < lineStart + placeholderLen
        || markdown.mid(offset - placeholderLen, placeholderLen) != placeholder) {
        const int found = markdown.mid(lineStart, lineEnd - lineStart).indexOf(placeholder);
        if (found < 0)
            return markdown;
        offset = lineStart + found + placeholderLen;
    }
    const int replaceStart = offset - placeholderLen;
    if (newColumn) {
        *newColumn = (replaceStart - lineStart) + imageMarkdown.size() + 1;
    }
    return markdown.left(replaceStart) + imageMarkdown + markdown.mid(offset);
}