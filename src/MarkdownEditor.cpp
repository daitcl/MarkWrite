#include "MarkdownEditor.h"

#include <QDir>
#include <QFontDatabase>
#include <QHash>
#include <QImage>
#include <QKeyEvent>
#include <QMimeData>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <QTextBlock>
#include <QWheelEvent>

namespace {

bool editorTableSeparator(const QString &line)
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

QStringList splitTableCells(const QString &line)
{
    QString t = line.trimmed();
    if (t.startsWith(QLatin1Char('|')))
        t.remove(0, 1);
    if (t.endsWith(QLatin1Char('|')))
        t.chop(1);
    QStringList cells = t.split(QLatin1Char('|'));
    for (QString &cell : cells) {
        cell = cell.trimmed();
        cell.replace(QStringLiteral("\\|"), QStringLiteral("|"));
    }
    return cells;
}

} // namespace

LineNumberArea::LineNumberArea(MarkdownEditor *editor)
    : QWidget(editor)
    , m_editor(editor)
{
}

QSize LineNumberArea::sizeHint() const
{
    return QSize(m_editor->lineNumberAreaWidth(), 0);
}

void LineNumberArea::paintEvent(QPaintEvent *event)
{
    m_editor->lineNumberAreaPaintEvent(event);
}

MarkdownEditor::MarkdownEditor(QWidget *parent)
    : QPlainTextEdit(parent)
    , m_lineNumberArea(new LineNumberArea(this))
{
    setFrameShape(QFrame::NoFrame);
    setLineWrapMode(QPlainTextEdit::WidgetWidth);
    setTabStopDistance(m_indentWidth * fontMetrics().horizontalAdvance(QLatin1Char(' ')));

    QFont f = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    f.setPointSize(12);
    m_editorFont = f;
    setFont(f);

    // Typora 的源码模式没有行号、留白很大。
    document()->setDocumentMargin(48);

    connect(this, &QPlainTextEdit::blockCountChanged, this, &MarkdownEditor::updateLineNumberAreaWidth);
    connect(this, &QPlainTextEdit::updateRequest, this, &MarkdownEditor::updateLineNumberArea);
    connect(this, &QPlainTextEdit::cursorPositionChanged, this, &MarkdownEditor::updateCurrentLine);

    updateLineNumberAreaWidth(0);
    updateCurrentLine();
}

int MarkdownEditor::lineNumberAreaWidth() const
{
    if (!m_lineNumbers)
        return 0;

    int digits = 1;
    int max = qMax(1, blockCount());
    while (max >= 10) {
        max /= 10;
        ++digits;
    }
    const int space = 12 + fontMetrics().horizontalAdvance(QLatin1Char('9')) * digits;
    return space;
}

void MarkdownEditor::setLineNumbersVisible(bool visible)
{
    m_lineNumbers = visible;
    m_lineNumberArea->setVisible(visible);
    updateLineNumberAreaWidth(0);
}

void MarkdownEditor::setTheme(const Theme &theme)
{
    m_theme = theme;
    QPalette pal = palette();
    pal.setColor(QPalette::Base, QColor(theme.editorBg));
    pal.setColor(QPalette::Text, QColor(theme.editorFg));
    pal.setColor(QPalette::Highlight, QColor(theme.selectionBg));
    setPalette(pal);
    updateCurrentLine();
    m_lineNumberArea->update();
}

void MarkdownEditor::setLiveMode(bool enabled)
{
    if (m_liveMode == enabled)
        return;
    m_liveMode = enabled;
    viewport()->update();
}

void MarkdownEditor::setLiveTypography(bool enabled)
{
    if (m_liveTypography == enabled)
        return;
    m_liveTypography = enabled;
    QFont f = m_editorFont;
    if (enabled)
        f.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Microsoft YaHei"),
                       QStringLiteral("Noto Sans CJK SC")});
    setFont(f);
    setTabStopDistance(m_indentWidth * fontMetrics().horizontalAdvance(QLatin1Char(' ')));
    updateLineNumberAreaWidth(0);
}

void MarkdownEditor::setTypewriterMode(bool enabled)
{
    m_typewriter = enabled;
    if (enabled)
        centerCursor();
}

void MarkdownEditor::setFocusMode(bool enabled)
{
    m_focusMode = enabled;
    updateCurrentLine();
}

void MarkdownEditor::setEditorFont(const QFont &font)
{
    m_editorFont = font;
    QFont applied = font;
    if (m_liveTypography)
        applied.setFamilies({QStringLiteral("Segoe UI"), QStringLiteral("Microsoft YaHei"),
                             QStringLiteral("Noto Sans CJK SC")});
    setFont(applied);
    setTabStopDistance(m_indentWidth * fontMetrics().horizontalAdvance(QLatin1Char(' ')));
    updateLineNumberAreaWidth(0);
}

void MarkdownEditor::setIndentWidth(int spaces)
{
    m_indentWidth = qBound(1, spaces, 8);
    setTabStopDistance(m_indentWidth * fontMetrics().horizontalAdvance(QLatin1Char(' ')));
}

void MarkdownEditor::setAlignIndent(bool enabled)
{
    m_alignIndent = enabled;
}

void MarkdownEditor::setMatchBrackets(bool enabled)
{
    m_matchBrackets = enabled;
}

void MarkdownEditor::centerCursor()
{
    if (!m_typewriter)
        return;
    centerCursorInViewport();
}

void MarkdownEditor::centerCursorInViewport()
{
    // QPlainTextEdit 的滚动条以块/行偏移计量，内置 centerCursor() 才能正确处理；
    // 原先按像素计算滚动值在长文档里会被 clamp 到底部。
    QPlainTextEdit::centerCursor();
}

void MarkdownEditor::gotoLine(int line, int column, int selectCharacters)
{
    if (line < 1)
        line = 1;
    QTextBlock block = document()->findBlockByNumber(line - 1);
    if (!block.isValid())
        block = document()->lastBlock();
    QTextCursor cursor(block);
    cursor.movePosition(QTextCursor::StartOfBlock);
    const int maxColumn = qMax(0, block.length() - 1);
    cursor.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, qBound(0, column - 1, maxColumn));
    if (selectCharacters > 0)
        cursor.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, selectCharacters);
    setTextCursor(cursor);
    centerCursor();
    ensureCursorVisible();
}

void MarkdownEditor::updateCurrentLine()
{
    QList<QTextEdit::ExtraSelection> selections;

    // Focus mode: dim every block except the one holding the caret.
    if (m_focusMode) {
        QColor dim(m_theme.muted);
        dim.setAlpha(m_theme.dark ? 120 : 140);
        QTextBlock block = document()->firstBlock();
        const int current = textCursor().blockNumber();
        while (block.isValid()) {
            if (block.blockNumber() != current) {
                QTextEdit::ExtraSelection faded;
                faded.format.setForeground(dim);
                QTextCursor bc(block);
                bc.movePosition(QTextCursor::StartOfBlock);
                bc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
                if (!bc.hasSelection())
                    bc.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, 1);
                faded.cursor = bc;
                selections.append(faded);
            }
            block = block.next();
        }
    }

    QTextEdit::ExtraSelection current;
    current.format.setBackground(QColor(m_theme.currentLine));
    current.format.setProperty(QTextFormat::FullWidthSelection, true);
    current.cursor = textCursor();
    current.cursor.clearSelection();
    selections.append(current);

    setExtraSelections(selections);

    if (m_typewriter)
        centerCursor();
}

void MarkdownEditor::paintEvent(QPaintEvent *event)
{
    QPlainTextEdit::paintEvent(event);
    if (!m_liveMode)
        return;

    QPainter painter(viewport());
    painter.setRenderHint(QPainter::Antialiasing, true);
    const QFontMetrics fm(font());
    const QPointF offset = contentOffset();
    const int activeBlock = textCursor().blockNumber();

    // Live mode hides the fences, so give the remaining code lines a clear
    // block boundary. Character backgrounds alone stop at the last glyph and
    // look like ordinary coloured text.
    auto drawCodeBlockDecorations = [&]() {
        QTextBlock scan = firstVisibleBlock();
        // If the viewport starts inside a fenced block, walk back to its
        // opening fence. Otherwise start at the first visible block.
        if (scan.isValid() && scan.userState() == 1) {
            QTextBlock probe = scan.previous();
            while (probe.isValid() && probe.userState() == 1) {
                if (probe.text().trimmed().startsWith(QLatin1String("```"))) {
                    scan = probe;
                    break;
                }
                probe = probe.previous();
            }
        }

        while (scan.isValid()) {
            const QRectF scanRect =
                blockBoundingGeometry(scan).translated(contentOffset());
            if (scanRect.top() > viewport()->height())
                break;
            if (!scan.text().trimmed().startsWith(QLatin1String("```"))
                || scan.userState() != 1) {
                scan = scan.next();
                continue;
            }

            QTextBlock firstContent = scan.next();
            QTextBlock lastContent = firstContent;
            QTextBlock closing;
            QTextBlock cursor = firstContent;
            while (cursor.isValid()) {
                if (cursor.text().trimmed().startsWith(QLatin1String("```"))) {
                    closing = cursor;
                    break;
                }
                lastContent = cursor;
                cursor = cursor.next();
            }
            if (!firstContent.isValid())
                break;

            const QTextBlock bottomBlock = closing.isValid() ? closing : lastContent;
            if (!bottomBlock.isValid())
                break;
            const QRectF topRect =
                blockBoundingGeometry(firstContent).translated(contentOffset());
            const QRectF bottomRect =
                blockBoundingGeometry(bottomBlock).translated(contentOffset());
            const qreal left =
                qMax<qreal>(0, topRect.left() + document()->documentMargin() - 4);
            const qreal right =
                qMin<qreal>(viewport()->width(),
                            viewport()->width() - document()->documentMargin() + 4);
            QRectF box(left, topRect.top() - 2, qMax<qreal>(0, right - left),
                       bottomRect.bottom() - topRect.top() + 4);
            if (box.bottom() >= 0 && box.top() <= viewport()->height()) {
                painter.setPen(QPen(QColor(m_theme.border), 1));
                painter.setBrush(Qt::NoBrush);
                painter.drawRoundedRect(box.adjusted(0.5, 0.5, -0.5, -0.5), 3, 3);
                painter.fillRect(QRectF(box.left() + 1, box.top() + 4, 3,
                                        qMax<qreal>(0, box.height() - 8)),
                                 QColor(m_theme.accent));
            }

            scan = closing.isValid() ? closing.next() : lastContent.next();
        }
    };
    drawCodeBlockDecorations();

    QTextBlock block = firstVisibleBlock();

    static const QRegularExpression reBullet(
        QStringLiteral("^([ \\t]*)([-*+])([ \\t]+)(\\[[ xX]\\])?"));
    static const QRegularExpression reImage(QStringLiteral("!\\[([^\\]]*)\\]\\(([^)]*)\\)"));

    struct TableLayout
    {
        QHash<int, QStringList> rows;
        QHash<int, bool> header;
        QVector<qreal> widths;
        bool valid = false;
    } table;

    auto buildTableLayout = [&](QTextBlock headerBlock) {
        TableLayout layout;
        if (!headerBlock.isValid())
            return layout;
        layout.rows.insert(headerBlock.blockNumber(), splitTableCells(headerBlock.text()));
        layout.header.insert(headerBlock.blockNumber(), true);
        QTextBlock row = headerBlock.next();
        if (row.isValid() && editorTableSeparator(row.text()))
            row = row.next();
        while (row.isValid() && row.text().contains(QLatin1Char('|'))
               && !editorTableSeparator(row.text())) {
            layout.rows.insert(row.blockNumber(), splitTableCells(row.text()));
            layout.header.insert(row.blockNumber(), false);
            row = row.next();
        }
        int columns = 0;
        for (auto it = layout.rows.cbegin(); it != layout.rows.cend(); ++it)
            columns = qMax(columns, it.value().size());
        layout.widths.fill(0, columns);
        for (auto it = layout.rows.cbegin(); it != layout.rows.cend(); ++it) {
            const QStringList &cells = it.value();
            for (int c = 0; c < cells.size(); ++c)
                layout.widths[c] = qMax<qreal>(layout.widths.at(c),
                                               fm.horizontalAdvance(cells.at(c)) + 18);
        }
        qreal total = 0;
        for (qreal w : layout.widths)
            total += w;
        const qreal available = viewport()->width() - 2 * (document()->documentMargin() + 2);
        if (total > available && total > 0) {
            const qreal factor = available / total;
            for (qreal &w : layout.widths)
                w = qMax<qreal>(42, w * factor);
        }
        layout.valid = columns > 0;
        return layout;
    };

    auto drawTableRow = [&](QTextBlock rowBlock, const QStringList &cells, bool headerRow,
                            const QVector<qreal> &widths) {
        if (!rowBlock.isVisible())
            return;
        const QRectF rowRect = blockBoundingGeometry(rowBlock).translated(offset);
        const qreal tableLeft = rowRect.left() + document()->documentMargin() + 2;
        qreal tableWidth = 0;
        for (qreal w : widths)
            tableWidth += w;

        if (headerRow) {
            QColor fill(m_theme.codeBg);
            fill.setAlpha(m_theme.dark ? 150 : 110);
            painter.fillRect(QRectF(tableLeft, rowRect.top(), tableWidth, rowRect.height()), fill);
        }
        painter.setPen(QPen(QColor(m_theme.border), 1));
        painter.drawLine(QPointF(tableLeft, rowRect.top()),
                         QPointF(tableLeft + tableWidth, rowRect.top()));
        painter.drawLine(QPointF(tableLeft, rowRect.bottom()),
                         QPointF(tableLeft + tableWidth, rowRect.bottom()));

        QFont rowFont = font();
        if (headerRow)
            rowFont.setBold(true);
        painter.setFont(rowFont);
        const QFontMetrics rowFm(rowFont);
        painter.setPen(QColor(m_theme.editorFg));
        qreal x = tableLeft;
        for (int c = 0; c < widths.size(); ++c) {
            const qreal width = widths.at(c);
            const QString cell = c < cells.size() ? cells.at(c) : QString();
            const QString shown = rowFm.elidedText(cell, Qt::ElideRight, qMax(10, int(width) - 14));
            painter.drawText(QRectF(x + 7, rowRect.top(), width - 14, rowRect.height()),
                             Qt::AlignVCenter | Qt::AlignLeft, shown);
            x += width;
        }
    };

    // A table may begin above the viewport; scan back to its header so rows
    // keep their column geometry when scrolled.
    QTextBlock tableHeader;
    for (QTextBlock scan = block; scan.isValid(); scan = scan.previous()) {
        if (scan.text().contains(QLatin1Char('|')) && scan.next().isValid()
            && editorTableSeparator(scan.next().text())) {
            tableHeader = scan;
            break;
        }
        if (scan.text().trimmed().isEmpty() && !tableHeader.isValid())
            break;
    }
    if (tableHeader.isValid())
        table = buildTableLayout(tableHeader);

    while (block.isValid()) {
        const QRectF rect = blockBoundingGeometry(block).translated(offset);
        if (rect.top() > viewport()->height())
            break;
        const int number = block.blockNumber();
        const QString text = block.text();

        if (block.isVisible() && number != activeBlock && rect.height() > 0) {
            const QRegularExpressionMatch bullet = reBullet.match(text);
            if (bullet.hasMatch() && !text.at(bullet.capturedStart(2)).isDigit()) {
                const QString marker = bullet.captured(2);
                const qreal blockLeft = rect.left() + document()->documentMargin() + 2;
                const qreal markerX = blockLeft
                    + fm.horizontalAdvance(text.left(bullet.capturedStart(2)))
                    + fm.horizontalAdvance(marker) / 2.0;
                painter.setPen(QColor(m_theme.accent));
                painter.setFont(font());
                painter.drawText(QPointF(markerX - fm.horizontalAdvance(QStringLiteral("•")) / 2.0,
                                         rect.top() + fm.ascent()),
                                 QStringLiteral("•"));

                if (!bullet.captured(4).isEmpty()) {
                    const qreal checkX = blockLeft
                        + fm.horizontalAdvance(text.left(bullet.capturedStart(4)));
                    const qreal size = qMax<qreal>(10, fm.height() * 0.62);
                    const qreal top = rect.top() + (rect.height() - size) / 2.0;
                    QRectF box(checkX, top, size, size);
                    painter.setPen(QPen(QColor(m_theme.muted), 1));
                    painter.setBrush(QColor(m_theme.editorBg));
                    painter.drawRoundedRect(box, 2, 2);
                    if (bullet.captured(4).contains(QLatin1Char('x'))
                        || bullet.captured(4).contains(QLatin1Char('X'))) {
                        painter.setPen(QPen(QColor(m_theme.accent), 1.4));
                        painter.drawLine(box.topLeft() + QPointF(size * 0.22, size * 0.5),
                                         box.topLeft() + QPointF(size * 0.42, size * 0.72));
                        painter.drawLine(box.topLeft() + QPointF(size * 0.42, size * 0.72),
                                         box.topLeft() + QPointF(size * 0.78, size * 0.28));
                    }
                }
            }

            if (text.trimmed().compare(QLatin1String("[TOC]"), Qt::CaseInsensitive) == 0) {
                const qreal blockLeft = rect.left() + document()->documentMargin() + 2;
                QRectF pill(blockLeft, rect.top() + 1, 54, qMax<qreal>(18, rect.height() - 4));
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(m_theme.codeBg));
                painter.drawRoundedRect(pill, 3, 3);
                painter.setPen(QColor(m_theme.muted));
                QFont labelFont = font();
                labelFont.setPointSizeF(qMax<qreal>(7.5, font().pointSizeF() - 1.5));
                painter.setFont(labelFont);
                painter.drawText(pill, Qt::AlignCenter, QStringLiteral("目录"));
            }

            if (!table.valid && text.contains(QLatin1Char('|')) && block.next().isValid()
                && editorTableSeparator(block.next().text())) {
                const TableLayout local = buildTableLayout(block);
                for (auto it = local.rows.cbegin(); it != local.rows.cend(); ++it) {
                    const QTextBlock rowBlock = document()->findBlockByNumber(it.key());
                    drawTableRow(rowBlock, it.value(), local.header.value(it.key()), local.widths);
                }
            } else if (table.valid && table.rows.contains(number) && text.contains(QLatin1Char('|'))
                       && !table.rows.contains(activeBlock)) {
                drawTableRow(block, table.rows.value(number), table.header.value(number), table.widths);
            } else if (text.contains(reImage)) {
                const QRegularExpressionMatch imageMatch = reImage.match(text);
                QString target = imageMatch.hasMatch() ? imageMatch.captured(2).trimmed() : QString();
                if (target.startsWith(QLatin1Char('<')) || target.startsWith(QLatin1Char('"'))) {
                    const int closing = target.indexOf(QRegularExpression(QStringLiteral("[\\\"']\\s")));
                    if (closing > 0)
                        target = target.left(closing).trimmed();
                }
                QImage thumbnail;
                QString cacheKey;
                if (!target.startsWith(QLatin1String("http://")) && !target.startsWith(QLatin1String("https://"))
                    && !target.startsWith(QLatin1String("data:"))) {
                    const QString localPath = QDir(m_documentBaseDir).absoluteFilePath(target);
                    const qreal maxHeight = qMax<qreal>(26, fm.height() * 1.6);
                    cacheKey = localPath + QLatin1Char('|')
                        + QString::number(int(maxHeight));
                    if (m_thumbnailCache.contains(cacheKey)) {
                        thumbnail = m_thumbnailCache.value(cacheKey);
                    } else {
                        QImage sourceImage(localPath);
                        if (!sourceImage.isNull()) {
                            thumbnail = sourceImage.scaledToHeight(int(maxHeight),
                                                                   Qt::SmoothTransformation);
                            m_thumbnailCache.insert(cacheKey, thumbnail);
                        }
                    }
                }
                if (!thumbnail.isNull()) {
                    const qreal x = rect.right() - document()->documentMargin() - thumbnail.width();
                    painter.drawImage(QPointF(x, rect.top() + 2), thumbnail);
                } else {
                    painter.setPen(QColor(m_theme.muted));
                    QFont iconFont = font();
                    iconFont.setPointSizeF(qMax<qreal>(8, font().pointSizeF() - 2));
                    painter.setFont(iconFont);
                    painter.drawText(QPointF(rect.right() - 16 - document()->documentMargin(),
                                             rect.top() + fm.ascent() - 2),
                                     QStringLiteral("▣"));
                }
            }
        }
        block = block.next();
    }
}

void MarkdownEditor::resizeEvent(QResizeEvent *event)
{
    QPlainTextEdit::resizeEvent(event);
    const QRect cr = contentsRect();
    m_lineNumberArea->setGeometry(QRect(cr.left(), cr.top(), lineNumberAreaWidth(), cr.height()));
}

void MarkdownEditor::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        QFont f = font();
        int size = f.pointSize();
        size += event->angleDelta().y() > 0 ? 1 : -1;
        size = qBound(7, size, 36);
        f.setPointSize(size);
        setFont(f);
        setTabStopDistance(4 * fontMetrics().horizontalAdvance(QLatin1Char(' ')));
        emit zoomChanged(size);
        event->accept();
        return;
    }
    QPlainTextEdit::wheelEvent(event);
}

void MarkdownEditor::setDocumentBaseDir(const QString &dir)
{
    if (m_documentBaseDir == dir)
        return;
    m_documentBaseDir = dir;
    m_thumbnailCache.clear();
}

void MarkdownEditor::insertFromMimeData(const QMimeData *source)
{
    // 只有“纯图片”粘贴才走上传；图文混排（Word/网页复制）保留文字粘贴。
    const bool hasText = source && source->hasText() && !source->text().trimmed().isEmpty();
    if (source && source->hasImage() && !hasText) {
        const QImage image = qvariant_cast<QImage>(source->imageData());
        if (!image.isNull()) {
            // 源码模式与 LiveMode 共用 MainWindow 的图片服务：配置了
            // PicGo 就上传图床，否则写入本地文件夹并插入相对路径。
            emit imagePasted(image);
            return;
        }
    }
    QPlainTextEdit::insertFromMimeData(source);
}

void MarkdownEditor::keyPressEvent(QKeyEvent *event)
{
    // Tab inserts spaces instead of moving focus. With "align indent" on,
    // the caret goes to the next indentation stop instead of always adding
    // a fixed number of spaces.
    if (event->key() == Qt::Key_Tab && !(event->modifiers() & Qt::ControlModifier)) {
        QTextCursor cursor = textCursor();
        if (event->modifiers() & Qt::ShiftModifier) {
            const QTextBlock block = cursor.block();
            const int blockStart = block.position();
            const int column = cursor.positionInBlock();
            const QString line = block.text();
            int spaces = 0;
            while (spaces < m_indentWidth && column - spaces - 1 >= 0
                   && line.at(column - spaces - 1) == QLatin1Char(' ')) {
                ++spaces;
            }
            if (spaces > 0) {
                QTextCursor remove(cursor);
                remove.setPosition(blockStart + column - spaces);
                remove.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, spaces);
                remove.removeSelectedText();
                return;
            }
            QPlainTextEdit::keyPressEvent(event);
            return;
        }

        int count = m_indentWidth;
        if (m_alignIndent) {
            const int column = cursor.positionInBlock();
            count = m_indentWidth - (column % m_indentWidth);
            if (count <= 0)
                count = m_indentWidth;
        }
        cursor.insertText(QString(count, QLatin1Char(' ')));
        setTextCursor(cursor);
        return;
    }

    // Paired brackets and quotes. This is intentionally limited to the
    // source editor: Vditor has its own input pipeline in LiveMode.
    if (m_matchBrackets && !(event->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
        QTextCursor cursor = textCursor();
        if (!cursor.hasSelection()) {
            if (event->key() == Qt::Key_Backspace && cursor.position() > 0) {
                const QString text = toPlainText();
                const int position = cursor.position();
                if (position < text.size()) {
                    const QChar before = text.at(position - 1);
                    const QChar after = text.at(position);
                    QString closing;
                    if (before == QLatin1Char('(')) closing = QStringLiteral(")");
                    else if (before == QLatin1Char('[')) closing = QStringLiteral("]");
                    else if (before == QLatin1Char('{')) closing = QStringLiteral("}");
                    else if (before == QLatin1Char('"')) closing = QStringLiteral("\"");
                    else if (before == QLatin1Char('\'')) closing = QStringLiteral("'");
                    else if (before == QLatin1Char('`')) closing = QStringLiteral("`");
                    if (!closing.isEmpty() && after == closing.at(0)) {
                        QTextCursor remove = cursor;
                        remove.setPosition(position - 1);
                        remove.movePosition(QTextCursor::Right, QTextCursor::KeepAnchor, 2);
                        remove.removeSelectedText();
                        return;
                    }
                }
            }

            const QString text = event->text();
            if (text.size() == 1) {
                const QChar typed = text.at(0);
                const QString plain = toPlainText();
                const int position = cursor.position();

                // Typing a closing character just steps over the auto-inserted
                // partner instead of producing "())".
                const bool isClosing = typed == QLatin1Char(')') || typed == QLatin1Char(']')
                                       || typed == QLatin1Char('}') || typed == QLatin1Char('"')
                                       || typed == QLatin1Char('\'') || typed == QLatin1Char('`');
                if (isClosing && position < plain.size() && plain.at(position) == typed) {
                    cursor.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, 1);
                    setTextCursor(cursor);
                    return;
                }

                QString closing;
                if (typed == QLatin1Char('(')) closing = QStringLiteral(")");
                else if (typed == QLatin1Char('[')) closing = QStringLiteral("]");
                else if (typed == QLatin1Char('{')) closing = QStringLiteral("}");
                else if (typed == QLatin1Char('"')) closing = QStringLiteral("\"");
                else if (typed == QLatin1Char('\'')) closing = QStringLiteral("'");
                else if (typed == QLatin1Char('`')) closing = QStringLiteral("`");

                if (!closing.isEmpty()) {
                    if (position < plain.size() && plain.at(position) == closing.at(0)) {
                        cursor.movePosition(QTextCursor::Right, QTextCursor::MoveAnchor, 1);
                        setTextCursor(cursor);
                        return;
                    }
                    cursor.insertText(QString(typed) + closing);
                    cursor.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, 1);
                    setTextCursor(cursor);
                    return;
                }
            }
        }
    }

    // Keep the cursor vertically centered in typewriter mode after navigation.
    QPlainTextEdit::keyPressEvent(event);
    if (m_typewriter)
        centerCursor();
}

void MarkdownEditor::updateLineNumberAreaWidth(int)
{
    setViewportMargins(lineNumberAreaWidth(), 0, 0, 0);
}

void MarkdownEditor::updateLineNumberArea(const QRect &rect, int dy)
{
    if (dy)
        m_lineNumberArea->scroll(0, dy);
    else
        m_lineNumberArea->update(0, rect.y(), m_lineNumberArea->width(), rect.height());

    if (rect.contains(viewport()->rect()))
        updateLineNumberAreaWidth(0);
}

void MarkdownEditor::lineNumberAreaPaintEvent(QPaintEvent *event)
{
    if (!m_lineNumbers)
        return;
    QPainter painter(m_lineNumberArea);
    painter.fillRect(event->rect(), QColor(m_theme.gutterBg));

    QTextBlock block = firstVisibleBlock();
    int blockNumber = block.blockNumber();
    int top = qRound(blockBoundingGeometry(block).translated(contentOffset()).top());
    int bottom = top + qRound(blockBoundingRect(block).height());

    painter.setPen(QColor(m_theme.gutterFg));
    while (block.isValid() && top <= event->rect().bottom()) {
        if (block.isVisible() && bottom >= event->rect().top()) {
            const QString number = QString::number(blockNumber + 1);
            painter.drawText(0, top, m_lineNumberArea->width() - 8, fontMetrics().height(),
                             Qt::AlignRight, number);
        }
        block = block.next();
        top = bottom;
        bottom = top + qRound(blockBoundingRect(block).height());
        ++blockNumber;
    }
}
