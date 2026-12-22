#include "MarkdownHighlighter.h"

#include <QColor>
#include <QFont>
#include <QSet>
#include <QTextBlock>
#include <QTextDocument>
#include <QVector>

MarkdownHighlighter::MarkdownHighlighter(QTextDocument *parent)
    : QSyntaxHighlighter(parent)
{
    m_theme = Theme::byName(QStringLiteral("github"));
    rebuildRules();
}

void MarkdownHighlighter::setTheme(const Theme &theme)
{
    m_theme = theme;
    rebuildRules();
    rehighlight();
}

void MarkdownHighlighter::rebuildRules()
{
    m_rules.clear();

    m_headingFormat = QTextCharFormat();
    m_headingFormat.setForeground(QColor(m_theme.accent));
    m_headingFormat.setFontWeight(QFont::Bold);

    m_codeFenceFormat = QTextCharFormat();
    m_codeFenceFormat.setForeground(QColor(m_theme.muted));

    m_quoteFormat = QTextCharFormat();
    m_quoteFormat.setForeground(QColor(m_theme.muted));
    m_quoteFormat.setFontItalic(true);

    m_listFormat = QTextCharFormat();
    m_listFormat.setForeground(QColor(m_theme.accent));
    m_listFormat.setFontWeight(QFont::DemiBold);

    m_inlineCodeFormat = QTextCharFormat();
    m_inlineCodeFormat.setForeground(QColor(m_theme.dark ? QStringLiteral("#e0af68") : QStringLiteral("#b3541e")));
    m_inlineCodeFormat.setFontFamilies({QStringLiteral("Consolas"), QStringLiteral("DejaVu Sans Mono")});

    QTextCharFormat bold;
    bold.setFontWeight(QFont::Bold);

    QTextCharFormat italic;
    italic.setFontItalic(true);

    QTextCharFormat link;
    link.setForeground(QColor(m_theme.accent));
    link.setFontUnderline(true);

    QTextCharFormat strike;
    strike.setFontStrikeOut(true);
    strike.setForeground(QColor(m_theme.muted));

    m_rules.append({QRegularExpression(QStringLiteral("^(#{1,6})\\s.*$")), m_headingFormat});
    m_rules.append({QRegularExpression(QStringLiteral("^[ \\t]*[>]")), m_quoteFormat});
    m_rules.append({QRegularExpression(QStringLiteral("^[ \\t]*[-*+]\\s")), m_listFormat});
    m_rules.append({QRegularExpression(QStringLiteral("^[ \\t]*\\d{1,3}[.)]\\s")), m_listFormat});
    m_rules.append({QRegularExpression(QStringLiteral("`[^`\\n]+`")), m_inlineCodeFormat});
    m_rules.append({QRegularExpression(QStringLiteral("\\*\\*[^*]+\\*\\*")), bold});
    m_rules.append({QRegularExpression(QStringLiteral("__[^_]+__")), bold});
    m_rules.append({QRegularExpression(QStringLiteral("(?<!\\*)\\*[^*\\n]+\\*(?!\\*)")), italic});
    m_rules.append({QRegularExpression(QStringLiteral("~~[^~]+~~")), strike});
    m_rules.append({QRegularExpression(QStringLiteral("!\\[[^\\]]*\\]\\([^)]*\\)")), link});
    m_rules.append({QRegularExpression(QStringLiteral("\\[[^\\]]+\\]\\([^)]*\\)")), link});
    m_rules.append({QRegularExpression(QStringLiteral("<[^>]+>")), link});
}

void MarkdownHighlighter::setLiveMode(bool enabled)
{
    if (m_liveMode == enabled)
        return;
    m_liveMode = enabled;
    if (!enabled)
        m_activeBlock = -1;
    rehighlight();
}

namespace {

bool isTableSeparatorLine(const QString &line);
QVector<int> tableRowsAround(QTextBlock block);

} // namespace

void MarkdownHighlighter::setActiveBlock(int blockNumber)
{
    if (!m_liveMode || m_activeBlock == blockNumber)
        return;
    const int previous = m_activeBlock;
    m_activeBlock = blockNumber;

    if (!document())
        return;

    QSet<int> affected;
    auto rowsFor = [this](int number) {
        QVector<int> rows;
        if (number < 0 || !document())
            return rows;
        const QTextBlock block = document()->findBlockByNumber(number);
        if (!block.isValid())
            return rows;
        return tableRowsAround(block);
    };

    const QVector<int> previousRows = rowsFor(previous);
    const QVector<int> currentRows = rowsFor(blockNumber);

    // Moving between rows of the same table does not change its visual state:
    // the whole table is either source (active row inside) or a painted grid.
    // Avoid re-highlighting every row while the caret moves inside it.
    if (!previousRows.isEmpty() && previousRows == currentRows)
        return;

    auto addTableOrBlock = [this, &affected](int number) {
        if (number < 0 || !document())
            return;
        const QTextBlock block = document()->findBlockByNumber(number);
        if (!block.isValid())
            return;
        const QVector<int> tableRows = tableRowsAround(block);
        if (tableRows.isEmpty()) {
            affected.insert(number);
        } else {
            for (int row : tableRows)
                affected.insert(row);
        }
    };
    addTableOrBlock(previous);
    addTableOrBlock(blockNumber);

    for (int number : affected) {
        const QTextBlock block = document()->findBlockByNumber(number);
        if (block.isValid())
            rehighlightBlock(block);
    }
}

namespace {

bool isTableSeparatorLine(const QString &line)
{
    const QString t = line.trimmed();
    if (!t.contains(QLatin1Char('|')) || t.count(QLatin1Char('-')) < 2)
        return false;
    for (const QChar c : t) {
        if (c != QLatin1Char('|') && c != QLatin1Char(':') && c != QLatin1Char('-')
            && !c.isSpace())
            return false;
    }
    return true;
}

bool tableHasSeparatorAbove(QTextBlock block)
{
    for (int guard = 0; guard < 40 && block.isValid(); ++guard) {
        if (isTableSeparatorLine(block.text()))
            return true;
        if (!block.text().contains(QLatin1Char('|')))
            return false;
        block = block.previous();
    }
    return false;
}

// All blocks that belong to the same pipe table as `block`, including the
// separator row. Empty when the block is not part of a table.
QVector<int> tableRowsAround(QTextBlock block)
{
    QVector<int> result;
    if (!block.isValid() || !block.text().contains(QLatin1Char('|')))
        return result;

    QTextBlock top = block;
    while (top.previous().isValid()
           && top.previous().text().contains(QLatin1Char('|'))
           && !top.previous().text().trimmed().isEmpty()) {
        top = top.previous();
    }

    QTextBlock bottom = block;
    while (bottom.next().isValid()
           && bottom.next().text().contains(QLatin1Char('|'))
           && !bottom.next().text().trimmed().isEmpty()) {
        bottom = bottom.next();
    }

    bool hasSeparator = false;
    for (QTextBlock row = top; row.isValid(); row = row.next()) {
        if (isTableSeparatorLine(row.text())) {
            hasSeparator = true;
            break;
        }
        if (row == bottom)
            break;
    }
    if (!hasSeparator)
        return result;

    for (QTextBlock row = top; row.isValid(); row = row.next()) {
        if (!row.text().contains(QLatin1Char('|')))
            break;
        result.append(row.blockNumber());
        if (row == bottom)
            break;
    }
    return result;
}

} // namespace

QTextCharFormat MarkdownHighlighter::hiddenFormat() const
{
    QTextCharFormat format;
    format.setForeground(QColor(m_theme.editorBg));
    format.setFontPointSize(0.8);
    return format;
}

QTextCharFormat MarkdownHighlighter::headingLiveFormat(int level) const
{
    int base = 12;
    if (document())
        base = qMax(8, document()->defaultFont().pointSize());
    static const double scale[6] = {2.0, 1.6, 1.35, 1.18, 1.05, 0.95};

    QTextCharFormat format;
    format.setFontPointSize(base * scale[qBound(0, level - 1, 5)]);
    format.setFontWeight(level <= 4 ? QFont::Bold : QFont::DemiBold);
    format.setForeground(QColor(m_theme.editorFg));
    format.setFontFamilies(QStringList() << QStringLiteral("Segoe UI")
                                         << QStringLiteral("Microsoft YaHei")
                                         << QStringLiteral("Noto Sans CJK SC"));
    return format;
}

void MarkdownHighlighter::hide(int start, int length)
{
    if (start >= 0 && length > 0)
        setFormat(start, length, hiddenFormat());
}

void MarkdownHighlighter::hidePreservingWidth(int start, int length)
{
    if (start < 0 || length <= 0)
        return;
    QTextCharFormat format;
    format.setForeground(QColor(m_theme.editorBg));
    setFormat(start, length, format);
}

void MarkdownHighlighter::style(int start, int length, const QTextCharFormat &format)
{
    if (start >= 0 && length > 0)
        setFormat(start, length, format);
}

void MarkdownHighlighter::highlightLiveBlock(const QString &text)
{
    QTextCharFormat base;
    base.setForeground(QColor(m_theme.editorFg));
    setFormat(0, text.size(), base);

    // Heading: hide the hashes, keep the title at a Typora-like size.
    static const QRegularExpression reHeading(QStringLiteral("^(#{1,6})[ \\t]+(.*)$"));
    const QRegularExpressionMatch heading = reHeading.match(text);
    if (heading.hasMatch()) {
        const int level = heading.capturedLength(1);
        hide(0, heading.capturedStart(2));
        style(heading.capturedStart(2), heading.capturedLength(2), headingLiveFormat(level));
        const QString tail = heading.captured(2);
        const QRegularExpression trailing(QStringLiteral("[ \\t]+#+[ \\t]*$"));
        const QRegularExpressionMatch tm = trailing.match(tail);
        if (tm.hasMatch())
            hide(heading.capturedStart(2) + tm.capturedStart(0), tm.capturedLength(0));
    }

    // Blockquote: hide the leading markers, mute the quoted paragraph.
    static const QRegularExpression reQuote(QStringLiteral("^((?:[ \\t]*>)+[ \\t]?)(.*)$"));
    const QRegularExpressionMatch quote = reQuote.match(text);
    if (quote.hasMatch()) {
        hide(0, quote.capturedLength(1));
        QTextCharFormat quoted;
        quoted.setForeground(QColor(m_theme.muted));
        quoted.setFontItalic(true);
        style(quote.capturedStart(2), quote.capturedLength(2), quoted);
    }

    // List marker: unordered bullets are painted as • by the editor;
    // ordered numbers keep their text and are tinted like Typora.
    static const QRegularExpression reList(
        QStringLiteral("^([ \\t]*)([-*+]|\\d{1,3}[.)])([ \\t]+)"));
    const QRegularExpressionMatch list = reList.match(text);
    if (list.hasMatch()) {
        const QString markerText = list.captured(2);
        if (markerText.at(0).isDigit()) {
            QTextCharFormat marker;
            marker.setForeground(QColor(m_theme.accent));
            marker.setFontWeight(QFont::DemiBold);
            style(list.capturedStart(2), list.capturedLength(2), marker);
        } else {
            hidePreservingWidth(list.capturedStart(2), list.capturedLength(2));
        }

        // Task list checkbox: hide the textual checkbox, draw it in paintEvent.
        static const QRegularExpression reTask(
            QStringLiteral("^([ \\t]*)([-*+])([ \\t]+)(\\[[ xX]\\])([ \\t]+)(.*)$"));
        const QRegularExpressionMatch task = reTask.match(text);
        if (task.hasMatch())
            hidePreservingWidth(task.capturedStart(4), task.capturedLength(4));
    }

    // Inline code: hide the backticks, keep a mono chip.
    static const QRegularExpression reCode(QStringLiteral("`([^`\\n]+)`"));
    QRegularExpressionMatchIterator codeIt = reCode.globalMatch(text);
    while (codeIt.hasNext()) {
        const QRegularExpressionMatch m = codeIt.next();
        hide(m.capturedStart(0), 1);
        hide(m.capturedEnd(0) - 1, 1);
        QTextCharFormat code;
        code.setFontFamilies(QStringList() << QStringLiteral("Consolas")
                                           << QStringLiteral("Cascadia Mono"));
        code.setForeground(QColor(m_theme.codeFg));
        code.setBackground(QColor(m_theme.codeBg));
        style(m.capturedStart(1), m.capturedLength(1), code);
    }

    // Bold.
    static const QRegularExpression reBold(QStringLiteral("\\*\\*([^*\\n]+)\\*\\*"));
    QRegularExpressionMatchIterator boldIt = reBold.globalMatch(text);
    while (boldIt.hasNext()) {
        const QRegularExpressionMatch m = boldIt.next();
        hide(m.capturedStart(0), 2);
        hide(m.capturedEnd(0) - 2, 2);
        QTextCharFormat bold;
        bold.setFontWeight(QFont::Bold);
        bold.setForeground(QColor(m_theme.editorFg));
        style(m.capturedStart(1), m.capturedLength(1), bold);
    }
    static const QRegularExpression reBold2(QStringLiteral("__([^_\\n]+)__"));
    boldIt = reBold2.globalMatch(text);
    while (boldIt.hasNext()) {
        const QRegularExpressionMatch m = boldIt.next();
        hide(m.capturedStart(0), 2);
        hide(m.capturedEnd(0) - 2, 2);
        QTextCharFormat bold;
        bold.setFontWeight(QFont::Bold);
        style(m.capturedStart(1), m.capturedLength(1), bold);
    }

    // Strikethrough.
    static const QRegularExpression reStrike(QStringLiteral("~~([^~\\n]+)~~"));
    QRegularExpressionMatchIterator strikeIt = reStrike.globalMatch(text);
    while (strikeIt.hasNext()) {
        const QRegularExpressionMatch m = strikeIt.next();
        hide(m.capturedStart(0), 2);
        hide(m.capturedEnd(0) - 2, 2);
        QTextCharFormat strike;
        strike.setFontStrikeOut(true);
        style(m.capturedStart(1), m.capturedLength(1), strike);
    }

    // Highlight.
    static const QRegularExpression reHighlight(QStringLiteral("==([^=\\n]+)=="));
    QRegularExpressionMatchIterator hiIt = reHighlight.globalMatch(text);
    while (hiIt.hasNext()) {
        const QRegularExpressionMatch m = hiIt.next();
        hide(m.capturedStart(0), 2);
        hide(m.capturedEnd(0) - 2, 2);
        QTextCharFormat hi;
        hi.setBackground(QColor(m_theme.dark ? QStringLiteral("#5a4a1f") : QStringLiteral("#fff2a8")));
        style(m.capturedStart(1), m.capturedLength(1), hi);
    }

    // Italic (single asterisks not part of bold).
    static const QRegularExpression reItalic(
        QStringLiteral("(?<!\\*)\\*([^*\\n]+)\\*(?!\\*)"));
    QRegularExpressionMatchIterator italicIt = reItalic.globalMatch(text);
    while (italicIt.hasNext()) {
        const QRegularExpressionMatch m = italicIt.next();
        hide(m.capturedStart(0), 1);
        hide(m.capturedEnd(0) - 1, 1);
        QTextCharFormat italic;
        italic.setFontItalic(true);
        style(m.capturedStart(1), m.capturedLength(1), italic);
    }

    // Links: keep the label, hide the brackets and the destination.
    static const QRegularExpression reLink(
        QStringLiteral("\\[([^\\]]+)\\]\\(([^)\\s]+)(?:\\s+[\\\"'][^\\\"']*[\\\"'])?\\)"));
    QRegularExpressionMatchIterator linkIt = reLink.globalMatch(text);
    while (linkIt.hasNext()) {
        const QRegularExpressionMatch m = linkIt.next();
        hide(m.capturedStart(0), m.capturedStart(1) - m.capturedStart(0));
        hide(m.capturedEnd(1), m.capturedEnd(0) - m.capturedEnd(1));
        QTextCharFormat link;
        link.setForeground(QColor(m_theme.link));
        link.setFontUnderline(true);
        style(m.capturedStart(1), m.capturedLength(1), link);
    }

    // Images: hide the syntax, show the alt text as a muted placeholder.
    static const QRegularExpression reImage(
        QStringLiteral("!\\[([^\\]]*)\\]\\(([^)\\s]+)(?:\\s+[\\\"'][^\\\"']*[\\\"'])?\\)"));
    QRegularExpressionMatchIterator imageIt = reImage.globalMatch(text);
    while (imageIt.hasNext()) {
        const QRegularExpressionMatch m = imageIt.next();
        hide(m.capturedStart(0), 2);
        hide(m.capturedEnd(1), m.capturedEnd(0) - m.capturedEnd(1));
        QTextCharFormat alt;
        alt.setForeground(QColor(m_theme.muted));
        alt.setFontItalic(true);
        style(m.capturedStart(1), m.capturedLength(1), alt);
    }

    // [TOC]: hidden in rendered paragraphs; the editor paints a small label.
    if (text.trimmed().compare(QLatin1String("[TOC]"), Qt::CaseInsensitive) == 0) {
        hide(0, text.size());
        return;
    }

    // Table rows: hide pipes while keeping their width, style the header,
    // and drop the separator row entirely.
    const QString trimmed = text.trimmed();
    if (isTableSeparatorLine(text)) {
        hide(0, text.size());
        return;
    }
    const bool tableRow = text.contains(QLatin1Char('|'));
    if (tableRow) {
        const QTextBlock next = currentBlock().next();
        const bool isHeader = next.isValid() && isTableSeparatorLine(next.text());
        const bool isBody = !isHeader && tableHasSeparatorAbove(currentBlock().previous());
        if (isHeader || isBody) {
            // If the caret is anywhere in this table, keep the whole table in
            // source form; otherwise the editor paints a real grid.
            QTextBlock tableTop = currentBlock();
            while (tableTop.previous().isValid()
                   && tableTop.previous().text().contains(QLatin1Char('|')))
                tableTop = tableTop.previous();
            for (QTextBlock row = tableTop; row.isValid() && row.text().contains(QLatin1Char('|'));
                 row = row.next()) {
                if (row.blockNumber() == m_activeBlock)
                    return;
            }
            // The editor paints the table grid and cell text; source pipes and
            // separators stay hidden but keep their metrics so rows do not jump.
            hidePreservingWidth(0, text.size());
        }
    }
}

void MarkdownHighlighter::highlightBlock(const QString &text)
{
    const bool active = currentBlock().blockNumber() == m_activeBlock;
    const bool liveProse = m_liveMode && !active;

    // Fenced code: state 1 while inside a block.
    if (text.trimmed().startsWith(QLatin1String("```"))) {
        if (liveProse) {
            hide(0, text.size());
            setCurrentBlockState(currentBlockState() == 1 ? 0 : 1);
            return;
        }
        setFormat(0, text.size(), m_codeFenceFormat);
        setCurrentBlockState(currentBlockState() == 1 ? 0 : 1);
        return;
    }

    if (previousBlockState() == 1) {
        setCurrentBlockState(1);
        QTextCharFormat codeFmt;
        codeFmt.setForeground(QColor(m_theme.dark ? QStringLiteral("#9ece6a") : QStringLiteral("#2f6f4f")));
        codeFmt.setFontFamilies({QStringLiteral("Consolas"), QStringLiteral("DejaVu Sans Mono")});
        if (liveProse) {
            codeFmt.setBackground(QColor(m_theme.codeBg));
            setFormat(0, text.size(), codeFmt);
        } else {
            setFormat(0, text.size(), codeFmt);
        }
        return;
    }

    if (liveProse) {
        highlightLiveBlock(text);
        return;
    }

    for (const Rule &rule : m_rules) {
        QRegularExpressionMatchIterator it = rule.pattern.globalMatch(text);
        while (it.hasNext()) {
            const QRegularExpressionMatch m = it.next();
            setFormat(m.capturedStart(), m.capturedLength(), rule.format);
        }
    }

    // In live mode the active paragraph still shows Markdown, but headings
    // keep their visual size so the layout does not jump while typing.
    if (m_liveMode) {
        static const QRegularExpression reHeading(QStringLiteral("^(#{1,6})[ \\t]+(.*)$"));
        const QRegularExpressionMatch m = reHeading.match(text);
        if (m.hasMatch()) {
            style(m.capturedStart(2), m.capturedLength(2),
                  headingLiveFormat(m.capturedLength(1)));
        }
    }
}
