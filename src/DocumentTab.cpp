#include "DocumentTab.h"

#include "HistoryManager.h"
#include "CloudSync.h"
#include "ImageLayout.h"
#include "MermaidRenderer.h"
#include "RemoteImages.h"

#include <QAbstractTextDocumentLayout>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QFrame>
#include <QHBoxLayout>
#include <QHash>
#include <QLabel>
#include <QPageSize>
#include <QPdfWriter>
#include <QPrinter>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScrollBar>
#include <QSet>
#include <QSizePolicy>
#include <QSplitter>
#include <QStringConverter>
#include <QTextBlock>
#include <QTextBlockFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFormat>
#include <QTextStream>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <cmath>

namespace {

int countWords(const QString &text)
{
    int words = 0;
    bool inWord = false;
    for (const QChar &c : text) {
        const QChar::Category cat = c.category();
        const bool cjk = (cat == QChar::Letter_Other || cat == QChar::Letter_Modifier);
        const bool latin = c.isLetterOrNumber() || c == QLatin1Char('\'') || c == QLatin1Char('_');

        if (cjk) {
            ++words;
            inWord = false;
        } else if (latin) {
            if (!inWord) {
                ++words;
                inWord = true;
            }
        } else {
            inWord = false;
        }
    }
    return words;
}

QString normalizeNewlines(QString text)
{
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
    return text;
}

bool readMarkdownFile(const QString &path, QString *text, QString *error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    const QString value = normalizeNewlines(QString::fromUtf8(file.readAll()));
    file.close();
    if (text)
        *text = value;
    return true;
}

} // namespace

DocumentTab::DocumentTab(QWidget *parent)
    : QWidget(parent)
{
    m_theme = Theme::byName(QStringLiteral("github"));

    m_splitter = new QSplitter(Qt::Horizontal, this);
    m_splitter->setChildrenCollapsible(false);

    m_editor = new MarkdownEditor(m_splitter);
    m_preview = new PreviewView(m_splitter);
    m_vditor = new VditorView(m_splitter);

    m_splitter->addWidget(m_editor);
    m_splitter->addWidget(m_preview);
    m_splitter->addWidget(m_vditor);
    m_vditor->hide();
    m_splitter->setStretchFactor(0, 1);
    m_splitter->setStretchFactor(1, 1);
    m_splitter->setStretchFactor(2, 1);
    m_splitter->setSizes(QList<int>() << 600 << 600 << 600);

    m_externalNotice = new QFrame(this);
    m_externalNotice->setObjectName(QStringLiteral("externalChangeNotice"));
    m_externalNotice->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    QHBoxLayout *noticeLayout = new QHBoxLayout(m_externalNotice);
    noticeLayout->setContentsMargins(12, 7, 12, 7);
    noticeLayout->setSpacing(8);
    m_externalNoticeLabel = new QLabel(m_externalNotice);
    m_externalNoticeLabel->setObjectName(QStringLiteral("externalChangeNoticeLabel"));
    m_externalNoticeLabel->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_keepLocalButton = new QPushButton(QStringLiteral("保留我的修改"), m_externalNotice);
    m_reloadExternalButton = new QPushButton(QStringLiteral("放弃修改并载入外部版本"), m_externalNotice);
    m_keepLocalButton->setCursor(Qt::PointingHandCursor);
    m_reloadExternalButton->setCursor(Qt::PointingHandCursor);
    noticeLayout->addWidget(m_externalNoticeLabel, 1);
    noticeLayout->addWidget(m_keepLocalButton);
    noticeLayout->addWidget(m_reloadExternalButton);
    m_externalNotice->hide();

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    layout->addWidget(m_externalNotice);
    layout->addWidget(m_splitter, 1);

    m_highlighter = new MarkdownHighlighter(m_editor->document());

    m_renderTimer = new QTimer(this);
    m_renderTimer->setSingleShot(true);
    m_renderTimer->setInterval(150);

    // 统计和大纲扫描全文：LiveMode 不能每次按键都跑，像 Typora 一样防抖。
    m_statsTimer = new QTimer(this);
    m_statsTimer->setSingleShot(true);
    m_statsTimer->setInterval(220);

    // 监视已打开文件及其所在目录：其他编辑器可能用“临时文件 + 原子重命名”
    // 替换目标，只看文件路径会丢掉监视，所以目录事件也要监听并补挂。
    m_watcher = new QFileSystemWatcher(this);
    m_watchTimer = new QTimer(this);
    m_watchTimer->setSingleShot(true);
    m_watchTimer->setInterval(320);
    auto scheduleExternalCheck = [this](const QString &) {
        if (!m_path.isEmpty())
            m_watchTimer->start();
    };
    connect(m_watcher, &QFileSystemWatcher::fileChanged, this, scheduleExternalCheck);
    connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, scheduleExternalCheck);
    connect(m_watchTimer, &QTimer::timeout, this, &DocumentTab::checkExternalChange);
    connect(m_keepLocalButton, &QPushButton::clicked, this, &DocumentTab::keepLocalVersion);
    connect(m_reloadExternalButton, &QPushButton::clicked, this,
            &DocumentTab::reloadExternalVersion);

    connect(m_editor, &QPlainTextEdit::textChanged, this, [this]() {
        if (m_syncing)
            return;
        // 语法高亮/格式刷新也会让 QPlainTextEdit 发 textChanged；正文没变就不算编辑。
        const QString currentText = m_editor->toPlainText();
        if (currentText == m_lastEditorText)
            return;
        m_lastEditorText = currentText;
        scheduleRender();
        if (!m_modified)
            setModified(true);
    });
    connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, &DocumentTab::reportCursor);
    connect(m_editor, &QPlainTextEdit::cursorPositionChanged, this, [this]() {
        if (m_mode == LiveMode)
            m_highlighter->setActiveBlock(m_editor->textCursor().blockNumber());
    });
    connect(m_renderTimer, &QTimer::timeout, this, &DocumentTab::renderPreview);
    connect(m_statsTimer, &QTimer::timeout, this, &DocumentTab::emitDocumentMetrics);

    connect(m_editor->verticalScrollBar(), &QScrollBar::valueChanged, this, &DocumentTab::syncFromEditor);
    connect(m_preview->verticalScrollBar(), &QScrollBar::valueChanged, this, &DocumentTab::syncFromPreview);
    connect(m_vditor, &VditorView::contentChanged, this, &DocumentTab::onVditorContentChanged);
    connect(m_vditor, &VditorView::readyChanged, this, &DocumentTab::onVditorReadyChanged);
    connect(m_vditor, &VditorView::imageContextMenuRequested,
            this, &DocumentTab::imageContextMenuRequested);
    connect(m_vditor, &VditorView::cursorPositionChanged, this, [this](int line, int column) {
        m_vditorCursorLine = qMax(1, line);
        m_vditorCursorColumn = qMax(1, column);
        if (m_mode == LiveMode)
            emit cursorPositionChanged(m_vditorCursorLine, m_vditorCursorColumn);
    });

    setTheme(m_theme);
    m_highlighter->setActiveBlock(0);
    renderPreview();
    reportCursor();
}

QString DocumentTab::displayName() const
{
    if (m_path.isEmpty())
        return QStringLiteral("未命名");
    return QFileInfo(m_path).fileName();
}

QString DocumentTab::markdown() const
{
    if (m_mode == LiveMode || m_mode == ReadMode)
        return m_liveMarkdown;
    return m_editor->toPlainText();
}

void DocumentTab::setMarkdown(const QString &text, const QString &path)
{
    m_path = path;
    m_liveMarkdown = text;
    m_vditorCursorLine = 1;
    m_vditorCursorColumn = 1;
    m_syncing = true;
    m_lastEditorText = text;
    m_editor->setPlainText(text);
    QTextCursor start = m_editor->document()->firstBlock().isValid()
        ? QTextCursor(m_editor->document()->firstBlock())
        : m_editor->textCursor();
    start.movePosition(QTextCursor::Start);
    m_editor->setTextCursor(start);
    m_syncing = false;
    m_highlighter->setActiveBlock(0);
    const QString baseDir = path.isEmpty() ? QDir::currentPath() : QFileInfo(path).absolutePath();
    m_preview->setBaseDirectory(baseDir);
    m_editor->setDocumentBaseDir(baseDir);
    m_vditor->setBaseDirectory(QUrl::fromLocalFile(baseDir + QLatin1Char('/')).toString());
    m_vditor->setMarkdown(text);
    m_diskMarkdown.clear();
    if (path.isEmpty()) {
        installWatcher(QString());
        m_diskSize = -1;
        m_diskMtime = 0;
        m_diskMissing = true;
    } else {
        if (QFileInfo::exists(path))
            readMarkdownFile(path, &m_diskMarkdown, nullptr);
        installWatcher(path);
        refreshDiskMetadata(path);
    }
    clearExternalNotice();
    setModified(false);
    renderPreview();
    emitDocumentMetrics();
}

void DocumentTab::replaceMarkdown(const QString &text, int caretLine, int caretColumn)
{
    if (text == markdown())
        return;

    int line = 1;
    int column = 1;
    if (caretLine > 0 && caretColumn > 0) {
        line = caretLine;
        column = caretColumn;
    } else if (m_mode == LiveMode || m_mode == ReadMode) {
        line = qMax(1, m_vditorCursorLine);
        column = qMax(1, m_vditorCursorColumn);
    } else {
        const QTextCursor current = m_editor->textCursor();
        line = current.blockNumber() + 1;
        column = current.positionInBlock() + 1;
    }

    m_renderTimer->stop();
    m_statsTimer->stop();
    m_liveMarkdown = text;
    m_syncing = true;
    m_lastEditorText = text;
    m_editor->setPlainText(text);
    QTextDocument *doc = m_editor->document();
    const int lineCount = qMax(1, doc->blockCount());
    const int clampedLine = qBound(1, line, lineCount);
    QTextBlock block = doc->findBlockByNumber(clampedLine - 1);
    QTextCursor cursor = m_editor->textCursor();
    if (block.isValid()) {
        const int maxColumn = qMax(0, block.length() - 1);
        cursor.setPosition(block.position() + qMin(qMax(0, column - 1), maxColumn));
    } else {
        cursor.movePosition(QTextCursor::End);
    }
    m_editor->setTextCursor(cursor);
    m_syncing = false;
    m_vditorCursorLine = clampedLine;
    m_vditorCursorColumn = qMax(1, column);
    m_highlighter->setActiveBlock(cursor.blockNumber());
    if (m_mode == SourceMode || m_mode == SplitMode)
        m_editor->ensureCursorVisible();

    const QString baseDir = m_path.isEmpty() ? QDir::currentPath() : QFileInfo(m_path).absolutePath();
    m_preview->setBaseDirectory(baseDir);
    m_editor->setDocumentBaseDir(baseDir);
    const QString url = QUrl::fromLocalFile(baseDir + QLatin1Char('/')).toString();
    m_vditor->setBaseDirectory(url);
    if (m_mode == LiveMode)
        m_vditor->setMarkdownAt(text, m_vditorCursorLine, m_vditorCursorColumn);
    else
        m_vditor->setMarkdown(text);

    setModified(true);
    renderPreview();
    emit outlineChanged();
    emitDocumentMetrics();
    if (m_mode == LiveMode || m_mode == ReadMode) {
        emit cursorPositionChanged(m_vditorCursorLine, m_vditorCursorColumn);
    } else {
        const QTextCursor actual = m_editor->textCursor();
        emit cursorPositionChanged(actual.blockNumber() + 1, actual.positionInBlock() + 1);
    }
}

int DocumentTab::cursorLine() const
{
    if (m_mode == LiveMode || m_mode == ReadMode)
        return qMax(1, m_vditorCursorLine);
    return m_editor->textCursor().blockNumber() + 1;
}

int DocumentTab::cursorColumn() const
{
    if (m_mode == LiveMode || m_mode == ReadMode)
        return qMax(1, m_vditorCursorColumn);
    return m_editor->textCursor().positionInBlock() + 1;
}

void DocumentTab::setModified(bool modified)
{
    if (m_modified == modified)
        return;
    m_modified = modified;
    emit modificationChanged(m_modified);
}

bool DocumentTab::loadFile(const QString &path, QString *error)
{
    QString text;
    if (!readMarkdownFile(path, &text, error))
        return false;

    m_path = path;
    m_liveMarkdown = text;
    m_diskMarkdown = text;
    m_vditorCursorLine = 1;
    m_vditorCursorColumn = 1;
    m_syncing = true;
    m_lastEditorText = text;
    m_editor->setPlainText(text);
    QTextCursor start(m_editor->document()->firstBlock());
    start.movePosition(QTextCursor::Start);
    m_editor->setTextCursor(start);
    m_syncing = false;
    m_highlighter->setActiveBlock(0);
    const QString baseDir = QFileInfo(path).absolutePath();
    m_preview->setBaseDirectory(baseDir);
    m_editor->setDocumentBaseDir(baseDir);
    m_vditor->setBaseDirectory(QUrl::fromLocalFile(baseDir + QLatin1Char('/')).toString());
    m_vditor->setMarkdown(text);
    installWatcher(path);
    refreshDiskMetadata(path);
    clearExternalNotice();
    setModified(false);
    renderPreview();
    emit outlineChanged();
    emitDocumentMetrics();
    return true;
}

bool DocumentTab::saveFile(const QString &path, QString *error)
{
    // 先规范化成 LF 作为磁盘基线；下面再按用户的新行偏好写出物理字节。
    const QString normalized = normalizeNewlines(markdown());
    QString text = normalized;
    if (m_newlineStyle.compare(QStringLiteral("CRLF"), Qt::CaseInsensitive) == 0)
        text.replace(QStringLiteral("\n"), QStringLiteral("\r\n"));
    const QByteArray data = text.toUtf8();

    // 原子写入，避免外部软件正在读取或同时修改时留下被截断的空文件。
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        if (error)
            *error = file.errorString();
        return false;
    }
    if (file.write(data) != data.size()) {
        if (error)
            *error = file.errorString();
        file.cancelWriting();
        return false;
    }
    if (!file.commit()) {
        if (error)
            *error = file.errorString();
        return false;
    }

    m_path = path;
    m_diskMarkdown = normalized;
    const QString baseDir = QFileInfo(path).absolutePath();
    m_preview->setBaseDirectory(baseDir);
    m_editor->setDocumentBaseDir(baseDir);
    m_vditor->setBaseDirectory(QUrl::fromLocalFile(baseDir + QLatin1Char('/')).toString());
    installWatcher(path);
    refreshDiskMetadata(path);
    clearExternalNotice();
    HistoryManager::snapshot(path, markdown());
    CloudSync::instance()->scheduleUpload(path);
    setModified(false);
    return true;
}

void DocumentTab::setTheme(const Theme &theme)
{
    m_theme = theme;
    m_editor->setTheme(theme);
    m_preview->applyTheme(theme);
    m_highlighter->setTheme(theme);
    m_vditor->applyTheme(theme);
    updateExternalNoticeStyle();
    renderPreview();
}

void DocumentTab::setTypewriterMode(bool enabled)
{
    m_editor->setTypewriterMode(enabled);
    m_vditor->setTypewriterMode(enabled);
}

void DocumentTab::setFocusMode(bool enabled)
{
    m_editor->setFocusMode(enabled);
    m_vditor->setFocusMode(enabled);
}

void DocumentTab::setEditorFont(const QFont &font)
{
    m_editor->setEditorFont(font);
    m_vditor->setEditorFont(font);
}

void DocumentTab::setNewlineStyle(const QString &style)
{
    m_newlineStyle = style.compare(QStringLiteral("LF"), Qt::CaseInsensitive) == 0
                         ? QStringLiteral("LF")
                         : QStringLiteral("CRLF");
}

void DocumentTab::setLineNumbersVisible(bool visible)
{
    m_lineNumbersPreference = visible;
    m_editor->setLineNumbersVisible(visible && m_mode != LiveMode && m_mode != ReadMode);
}

void DocumentTab::setMode(Mode mode)
{
    const bool wasVditorMode = (m_mode == LiveMode || m_mode == ReadMode);
    const bool willUseVditor = (mode == LiveMode || mode == ReadMode);
    const bool leavingVditor = wasVditorMode && !willUseVditor;
    const bool enteringVditor = !wasVditorMode && willUseVditor;

    int preserveLine = 1;
    int preserveColumn = 1;

    if (leavingVditor) {
        // Vditor 是 Live/Read 的唯一事实来源；回到源码/分栏时一次性写回旧编辑器，
        // 并把源码行列从 Vditor 光标带到 QPlainTextEdit，避免跳回文档开头。
        preserveLine = m_vditorCursorLine;
        preserveColumn = m_vditorCursorColumn;
        m_syncing = true;
        m_lastEditorText = m_liveMarkdown;
        m_editor->setPlainText(m_liveMarkdown);
        m_syncing = false;
    } else if (enteringVditor) {
        // 记住源码编辑器的当前行列，渲染完 Vditor 后按该行列恢复 DOM 光标。
        const QTextCursor cur = m_editor->textCursor();
        preserveLine = cur.blockNumber() + 1;
        preserveColumn = cur.positionInBlock() + 1;
        m_liveMarkdown = m_editor->toPlainText();
        m_vditorCursorLine = qMax(1, preserveLine);
        m_vditorCursorColumn = qMax(1, preserveColumn);
    }

    auto placeSourceCursor = [this](int line, int column) {
        QTextDocument *doc = m_editor->document();
        const int lineCount = qMax(1, doc->blockCount());
        const int clampedLine = qBound(1, line, lineCount);
        QTextBlock block = doc->findBlockByNumber(clampedLine - 1);
        QTextCursor cursor = m_editor->textCursor();
        if (block.isValid()) {
            const int maxColumn = qMax(0, block.length() - 1);
            cursor.setPosition(block.position() + qMin(qMax(0, column - 1), maxColumn));
        } else {
            cursor.movePosition(QTextCursor::End);
        }
        m_editor->setTextCursor(cursor);
        m_editor->centerCursorInViewport();
        m_editor->ensureCursorVisible();
        // 刚取消隐藏/设置全文时布局可能尚未刷新，下一轮事件循环再居中一次。
        QTimer::singleShot(0, this, [this]() {
            if (m_mode == SourceMode || m_mode == SplitMode)
                m_editor->centerCursorInViewport();
        });
        const QTextCursor actual = m_editor->textCursor();
        m_vditorCursorLine = actual.blockNumber() + 1;
        m_vditorCursorColumn = actual.positionInBlock() + 1;
    };

    m_mode = mode;
    const bool live = (mode == LiveMode);
    m_preview->setVisible(mode == SplitMode);
    m_editor->setVisible(mode == SourceMode || mode == SplitMode);
    m_vditor->setVisible(willUseVditor);
    m_highlighter->setLiveMode(false);
    m_editor->setLiveMode(false);
    m_editor->setLiveTypography(false);
    m_editor->setLineNumbersVisible(m_lineNumbersPreference && mode == SourceMode);

    if (willUseVditor) {
        const QString baseDir = m_path.isEmpty() ? QDir::currentPath() : QFileInfo(m_path).absolutePath();
        m_vditor->setBaseDirectory(QUrl::fromLocalFile(baseDir + QLatin1Char('/')).toString());
        if (enteringVditor) {
            m_vditor->setReadOnly(!live);
            if (live) {
                m_vditor->setMarkdownAt(m_liveMarkdown, preserveLine, preserveColumn);
                m_vditor->focusEditor();
            } else {
                m_vditor->setMarkdown(m_liveMarkdown);
            }
        } else {
            // Live <-> Read 共用同一个 Vditor DOM：只切换只读状态并恢复光标，
            // 不重新 setValue，否则会把光标与滚动位置重置到开头。
            m_vditor->setReadOnly(!live);
            if (live) {
                m_vditor->restoreCursorPosition(m_vditorCursorLine, m_vditorCursorColumn);
                m_vditor->focusEditor();
            }
        }
    } else if (mode == SplitMode) {
        m_splitter->setSizes(QList<int>() << 1 << 1 << 0);
        if (leavingVditor)
            placeSourceCursor(preserveLine, preserveColumn);
        m_editor->setFocus();
        renderPreview();
    } else if (mode == SourceMode) {
        if (leavingVditor)
            placeSourceCursor(preserveLine, preserveColumn);
        m_editor->setFocus();
    } else {
        renderPreview();
    }
    emit modeChanged(int(mode));
}

void DocumentTab::setPreviewVisible(bool visible)
{
    setMode(visible ? ReadMode : SourceMode);
}

RenderTheme DocumentTab::renderTheme() const
{
    RenderTheme rt;
    rt.fg = m_theme.previewFg;
    rt.bg = m_theme.previewBg;
    rt.muted = m_theme.muted;
    rt.accent = m_theme.accent;
    rt.link = m_theme.link;
    rt.codeBg = m_theme.codeBg;
    rt.codeFg = m_theme.codeFg;
    rt.border = m_theme.border;
    rt.quoteBar = m_theme.quoteBar;
    rt.headingRule = m_theme.headingRule;
    rt.bodyFont = m_theme.bodyFont;
    rt.monoFont = m_theme.monoFont;
    return rt;
}

void DocumentTab::scheduleRender()
{
    if (m_mode == LiveMode) {
        m_statsTimer->start();
        return;
    }
    m_renderTimer->start();
}

void DocumentTab::emitDocumentMetrics()
{
    const QString text = markdown();
    const int lines = text.isEmpty() ? 1 : text.count(QLatin1Char('\n')) + 1;
    emit statisticsChanged(text.size(), countWords(text), lines);
    emit outlineChanged();
}

void DocumentTab::refreshMetrics()
{
    emitDocumentMetrics();
}

void DocumentTab::onVditorContentChanged(const QString &markdown)
{
    if (m_syncing)
        return;
    // Vditor 在初始化/程序化 setMarkdownAt 后可能延迟回传同样的内容；
    // 内容没变就不能把干净文档误标成“已修改”，否则关闭时会弹出保存询问。
    // 空文档在 Vditor 里可能被序列化成空行（如 "\n"），同样视为没有修改。
    const bool bothEmpty = markdown.trimmed().isEmpty() && m_liveMarkdown.trimmed().isEmpty();
    if (markdown == m_liveMarkdown || bothEmpty)
        return;
    m_liveMarkdown = markdown;
    if (!m_modified)
        setModified(true);
    m_statsTimer->start();
}

void DocumentTab::onVditorReadyChanged(bool ready)
{
    if (!ready || m_mode != LiveMode)
        return;
    const QString baseDir = m_path.isEmpty() ? QDir::currentPath() : QFileInfo(m_path).absolutePath();
    m_vditor->setBaseDirectory(QUrl::fromLocalFile(baseDir + QLatin1Char('/')).toString());
    m_vditor->setMarkdownAt(m_liveMarkdown, m_vditorCursorLine, m_vditorCursorColumn);
}

void DocumentTab::pushEditorToVditor()
{
    m_liveMarkdown = m_editor->toPlainText();
    const QString baseDir = m_path.isEmpty() ? QDir::currentPath() : QFileInfo(m_path).absolutePath();
    m_vditor->setBaseDirectory(QUrl::fromLocalFile(baseDir + QLatin1Char('/')).toString());
    m_vditor->setMarkdown(m_liveMarkdown);
}

void DocumentTab::renderPreview()
{
    if (m_mode == LiveMode) {
        m_statsTimer->start();
        return;
    }
    QScrollBar *bar = m_preview->verticalScrollBar();
    const double ratio = bar->maximum() > 0 ? double(bar->value()) / double(bar->maximum()) : 0.0;

    MarkdownRenderer renderer(renderTheme());
    const QString html = renderer.renderDocument(markdown());
    m_preview->setRenderedHtml(html);

    QTimer::singleShot(0, this, [this, ratio]() {
        QScrollBar *b = m_preview->verticalScrollBar();
        if (b->maximum() > 0) {
            m_syncing = true;
            b->setValue(int(ratio * b->maximum()));
            m_syncing = false;
        }
    });

    emitDocumentMetrics();
}

void DocumentTab::syncFromEditor()
{
    if (m_syncing || !m_preview->isVisible())
        return;
    QScrollBar *src = m_editor->verticalScrollBar();
    QScrollBar *dst = m_preview->verticalScrollBar();
    if (src->maximum() <= 0 || dst->maximum() <= 0)
        return;
    m_syncing = true;
    dst->setValue(int(double(src->value()) / double(src->maximum()) * dst->maximum()));
    m_syncing = false;
}

void DocumentTab::syncFromPreview()
{
    if (m_syncing)
        return;
    QScrollBar *src = m_preview->verticalScrollBar();
    QScrollBar *dst = m_editor->verticalScrollBar();
    if (src->maximum() <= 0 || dst->maximum() <= 0)
        return;
    m_syncing = true;
    dst->setValue(int(double(src->value()) / double(src->maximum()) * dst->maximum()));
    m_syncing = false;
}

void DocumentTab::reportCursor()
{
    if (m_mode == LiveMode || m_mode == ReadMode) {
        emit cursorPositionChanged(m_vditorCursorLine, m_vditorCursorColumn);
        return;
    }
    const QTextCursor cursor = m_editor->textCursor();
    emit cursorPositionChanged(cursor.blockNumber() + 1, cursor.positionInBlock() + 1);
}

void DocumentTab::installWatcher(const QString &path)
{
    if (!m_watcher)
        return;
    const QStringList oldFiles = m_watcher->files();
    if (!oldFiles.isEmpty())
        m_watcher->removePaths(oldFiles);
    const QStringList oldDirs = m_watcher->directories();
    if (!oldDirs.isEmpty())
        m_watcher->removePaths(oldDirs);
    if (path.isEmpty())
        return;

    const QFileInfo fi(path);
    const QString absolutePath = fi.absoluteFilePath();
    if (fi.exists() && !m_watcher->files().contains(absolutePath))
        m_watcher->addPath(absolutePath);
    const QString directory = fi.absolutePath();
    if (!directory.isEmpty() && QDir(directory).exists()
        && !m_watcher->directories().contains(directory)) {
        m_watcher->addPath(directory);
    }
}

void DocumentTab::refreshDiskMetadata(const QString &path)
{
    const QFileInfo fi(path);
    if (path.isEmpty() || !fi.exists()) {
        m_diskSize = -1;
        m_diskMtime = 0;
        m_diskMissing = true;
        return;
    }
    m_diskSize = fi.size();
    m_diskMtime = fi.lastModified().toUTC().toMSecsSinceEpoch();
    m_diskMissing = false;
}

void DocumentTab::updateExternalNoticeStyle()
{
    if (!m_externalNotice)
        return;
    const QColor previewBg(m_theme.previewBg);
    const bool dark = previewBg.isValid() && previewBg.lightness() < 128;
    const QString panel = dark ? QStringLiteral("#3a3120") : QStringLiteral("#fff8e6");
    const QString fg = dark ? QStringLiteral("#f5e6c8") : QStringLiteral("#5f4300");
    const QString border = dark ? QStringLiteral("#8a6d3b") : QStringLiteral("#e0b25c");
    const QString buttonBg = dark ? QStringLiteral("#4a3e28") : QStringLiteral("#ffffff");
    const QString buttonHover = dark ? QStringLiteral("#5a4b31") : QStringLiteral("#fff1d0");
    m_externalNotice->setStyleSheet(QStringLiteral(
        "QFrame#externalChangeNotice { background:%1; border:1px solid %2; border-radius:6px; }"
        "QLabel#externalChangeNoticeLabel { color:%3; background:transparent; }"
        "QPushButton { color:%3; background:%4; border:1px solid %2; border-radius:4px;"
        " padding:4px 10px; }"
        "QPushButton:hover { background:%5; }")
        .arg(panel, border, fg, buttonBg, buttonHover));
}

void DocumentTab::showExternalConflict()
{
    if (!m_externalNotice)
        return;
    m_externalNoticeLabel->setText(
        QStringLiteral("“%1”已在外部被修改，当前文档还有未保存的修改。").arg(displayName()));
    m_externalNotice->setVisible(true);
}

void DocumentTab::clearExternalNotice()
{
    m_externalConflict = false;
    m_externalConflictMarkdown.clear();
    if (m_externalNotice)
        m_externalNotice->hide();
}

void DocumentTab::keepLocalVersion()
{
    // 保留本地缓冲区；同步基线已是最新磁盘内容，后续保存会覆盖它。
    m_externalConflict = false;
    m_externalConflictMarkdown.clear();
    if (m_externalNotice)
        m_externalNotice->hide();
}

void DocumentTab::reloadExternalVersion()
{
    if (!m_externalConflict)
        return;
    QString text = m_externalConflictMarkdown;
    const QFileInfo fi(m_path);
    if (fi.exists()) {
        QString latest;
        if (readMarkdownFile(m_path, &latest, nullptr)) {
            text = latest;
            m_diskMarkdown = latest;
        }
        refreshDiskMetadata(m_path);
    }
    applyExternalReload(text);
    emit externalChangeReloaded();
}

void DocumentTab::applyExternalReload(const QString &text)
{
    int line = 1;
    int column = 1;
    if (m_mode == LiveMode || m_mode == ReadMode) {
        line = qMax(1, m_vditorCursorLine);
        column = qMax(1, m_vditorCursorColumn);
    } else {
        const QTextCursor current = m_editor->textCursor();
        line = current.blockNumber() + 1;
        column = current.positionInBlock() + 1;
    }

    m_renderTimer->stop();
    m_statsTimer->stop();
    m_liveMarkdown = text;
    m_syncing = true;
    m_lastEditorText = text;
    m_editor->setPlainText(text);
    QTextDocument *doc = m_editor->document();
    const int lineCount = qMax(1, doc->blockCount());
    const int clampedLine = qBound(1, line, lineCount);
    QTextBlock block = doc->findBlockByNumber(clampedLine - 1);
    QTextCursor cursor = m_editor->textCursor();
    if (block.isValid()) {
        const int maxColumn = qMax(0, block.length() - 1);
        cursor.setPosition(block.position() + qMin(qMax(0, column - 1), maxColumn));
    } else {
        cursor.movePosition(QTextCursor::End);
    }
    m_editor->setTextCursor(cursor);
    m_syncing = false;
    m_vditorCursorLine = clampedLine;
    m_vditorCursorColumn = qMax(1, column);
    m_highlighter->setActiveBlock(cursor.blockNumber());
    if (m_mode == SourceMode || m_mode == SplitMode)
        m_editor->ensureCursorVisible();

    const QString baseDir = m_path.isEmpty() ? QDir::currentPath() : QFileInfo(m_path).absolutePath();
    m_preview->setBaseDirectory(baseDir);
    m_editor->setDocumentBaseDir(baseDir);
    const QString url = QUrl::fromLocalFile(baseDir + QLatin1Char('/')).toString();
    m_vditor->setBaseDirectory(url);
    if (m_mode == LiveMode) {
        m_vditor->setMarkdownAt(text, m_vditorCursorLine, m_vditorCursorColumn);
    } else {
        m_vditor->setMarkdown(text);
    }

    setModified(false);
    clearExternalNotice();
    renderPreview();
    emit outlineChanged();
    emitDocumentMetrics();
    if (m_mode == LiveMode || m_mode == ReadMode) {
        emit cursorPositionChanged(m_vditorCursorLine, m_vditorCursorColumn);
    } else {
        const QTextCursor actual = m_editor->textCursor();
        emit cursorPositionChanged(actual.blockNumber() + 1, actual.positionInBlock() + 1);
    }
}

void DocumentTab::checkExternalChange()
{
    if (m_path.isEmpty() || !m_watcher)
        return;

    const QFileInfo fi(m_path);
    const QString absolutePath = fi.absoluteFilePath();
    if (!fi.exists()) {
        // 外部删除或原子替换的空档阶段：保留当前内容，继续监听目录等待文件回来。
        m_diskMissing = true;
        m_diskSize = -1;
        m_diskMtime = 0;
        const QStringList watchedFiles = m_watcher->files();
        if (!watchedFiles.isEmpty())
            m_watcher->removePaths(watchedFiles);
        const QString directory = fi.absolutePath();
        if (!directory.isEmpty() && QDir(directory).exists()
            && !m_watcher->directories().contains(directory)) {
            m_watcher->addPath(directory);
        }
        if (m_externalConflict)
            clearExternalNotice();
        return;
    }

    if (!m_watcher->files().contains(absolutePath))
        m_watcher->addPath(absolutePath);
    const QString directory = fi.absolutePath();
    if (!directory.isEmpty() && QDir(directory).exists()
        && !m_watcher->directories().contains(directory)) {
        m_watcher->addPath(directory);
    }

    const qint64 sizeBefore = fi.size();
    const qint64 mtimeBefore = fi.lastModified().toUTC().toMSecsSinceEpoch();
    if (!m_diskMissing && m_diskSize == sizeBefore && m_diskMtime == mtimeBefore)
        return;
    m_diskMissing = false;

    QString text;
    if (!readMarkdownFile(m_path, &text, nullptr)) {
        // 其他编辑器可能正持有写锁或处于替换瞬间，等下一次文件系统事件再读。
        return;
    }

    const QFileInfo after(m_path);
    if (!after.exists())
        return;
    const qint64 sizeAfter = after.size();
    const qint64 mtimeAfter = after.lastModified().toUTC().toMSecsSinceEpoch();
    if (sizeAfter != sizeBefore || mtimeAfter != mtimeBefore) {
        // 文件还在写入，等它稳定后再判定，避免把半截内容同步进编辑器。
        m_watchTimer->start(160);
        return;
    }
    m_diskSize = sizeAfter;
    m_diskMtime = mtimeAfter;

    if (text == m_diskMarkdown)
        return;
    m_diskMarkdown = text;

    if (!m_modified) {
        applyExternalReload(text);
        emit externalChangeReloaded();
        return;
    }

    m_externalConflict = true;
    m_externalConflictMarkdown = text;
    showExternalConflict();
    emit externalConflictDetected();
}

void DocumentTab::exportHtml(const QString &path, QString *error)
{
    MarkdownRenderer renderer(renderTheme());
    renderer.setBrowserCodeBlocks(true);
    const QString baseDir = m_path.isEmpty() ? QDir::currentPath() : QFileInfo(m_path).absolutePath();
    QString html = renderer.renderDocument(markdown(), baseDir);
    html = MermaidRenderer::inlineImages(html);

    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text | QIODevice::Truncate)) {
        if (error)
            *error = file.errorString();
        return;
    }
    QTextStream stream(&file);
    stream.setEncoding(QStringConverter::Utf8);
    stream << html;
    file.close();
}

void DocumentTab::buildPrintDocument(QTextDocument &doc, const QSizeF &pageSize) const
{
    RenderTheme printTheme = renderTheme();
    printTheme.bg = QStringLiteral("#ffffff");
    printTheme.fg = QStringLiteral("#111111");
    printTheme.muted = QStringLiteral("#666666");
    printTheme.accent = QStringLiteral("#0b5cad");
    printTheme.link = QStringLiteral("#0b5cad");
    printTheme.codeBg = QStringLiteral("#f5f5f5");
    printTheme.codeFg = QStringLiteral("#24292e");
    printTheme.border = QStringLiteral("#d8dde2");
    printTheme.quoteBar = QStringLiteral("#b8c0c8");
    printTheme.headingRule = QStringLiteral("#d8dde2");
    MarkdownRenderer renderer(printTheme);
    const QString baseDir = m_path.isEmpty() ? QDir::currentPath() : QFileInfo(m_path).absolutePath();
    doc.setPageSize(pageSize);
    doc.setBaseUrl(QUrl::fromLocalFile(baseDir + QLatin1Char('/')));
    const QString html = renderer.renderDocument(markdown(), baseDir, true);
    doc.setHtml(html);
    // Remote badges/images (shields.io etc.) are invisible to Qt's text engine;
    // download them first so the printed page matches the live preview.
    const QHash<QString, QSize> remoteSizes = RemoteImages::attach(&doc, html);
    ImageLayout::fitToWidth(&doc, int(doc.pageSize().width() * 0.96), doc.baseUrl(),
                            int(doc.pageSize().height() * 0.72),
                            remoteSizes.isEmpty() ? nullptr : &remoteSizes);

    // Keep headings attached to a following table or long code block. Qt's
    // HTML subset has no page-break-after:avoid, so apply the block policy.
    QSet<QString> keepWithNext;
    const QStringList lines = markdown().split(QLatin1Char('\n'));
    static const QRegularExpression reHeading(QStringLiteral("^(#{1,6})\\s+(.*)$"));
    for (int i = 0; i < lines.size(); ++i) {
        const QRegularExpressionMatch m = reHeading.match(lines.at(i));
        if (!m.hasMatch())
            continue;
        int j = i + 1;
        while (j < lines.size() && lines.at(j).trimmed().isEmpty())
            ++j;
        if (j >= lines.size())
            continue;
        const QString next = lines.at(j).trimmed();
        if (next.startsWith(QLatin1Char('|'))) {
            keepWithNext.insert(m.captured(2).trimmed());
        } else if (next.startsWith(QLatin1String("```"))) {
            int closing = j + 1;
            while (closing < lines.size() && !lines.at(closing).trimmed().startsWith(QLatin1String("```")))
                ++closing;
            if (closing - j > 12)
                keepWithNext.insert(m.captured(2).trimmed());
        }
    }
    // Keep a heading attached to a following table / long code block, but only
    // when it actually sits near the bottom of a page: Qt has no
    // page-break-after:avoid, and an unconditional break leaves pages that are
    // almost empty.
    QTextBlock block = doc.firstBlock();
    const qreal pageHeight = qMax<qreal>(1.0, doc.pageSize().height());
    QAbstractTextDocumentLayout *layout = doc.documentLayout();
    while (block.isValid()) {
        if (block != doc.firstBlock()
            && block.blockFormat().headingLevel() > 0
            && keepWithNext.contains(block.text().trimmed())
            && layout) {
            const QRectF rect = layout->blockBoundingRect(block);
            const qreal offset = std::fmod(qMax<qreal>(0.0, rect.top()), pageHeight);
            if (offset > pageHeight * 0.62) {
                QTextCursor cursor(block);
                QTextBlockFormat format = block.blockFormat();
                format.setPageBreakPolicy(QTextFormat::PageBreak_AlwaysBefore);
                cursor.setBlockFormat(format);
            }
        }
        block = block.next();
    }
}

void DocumentTab::exportPdf(const QString &path, QString *error)
{
    QPdfWriter writer(path);
    writer.setPageSize(QPageSize(QPageSize::A4));
    writer.setPageMargins(QMarginsF(18, 18, 16, 16), QPageLayout::Millimeter);
    writer.setResolution(300);

    QTextDocument doc;
    buildPrintDocument(doc, writer.pageLayout().paintRect(QPageLayout::Point).size());
    doc.print(&writer);
}

void DocumentTab::printToPrinter(QPrinter *printer)
{
    if (!printer)
        return;
    QTextDocument doc;
    buildPrintDocument(doc, printer->pageLayout().paintRect(QPageLayout::Point).size());
    doc.print(printer);
}

QVector<QPair<int, QString>> DocumentTab::outline() const
{
    QVector<QPair<int, QString>> result;
    static const QRegularExpression re(QStringLiteral("^(#{1,6})\\s+(.+)$"));

    const QStringList lines = markdown().split(QLatin1Char('\n'));
    bool inFence = false;
    for (int i = 0; i < lines.size(); ++i) {
        const QString text = lines.at(i);
        if (text.trimmed().startsWith(QLatin1String("```"))) {
            inFence = !inFence;
        } else if (!inFence) {
            const QRegularExpressionMatch m = re.match(text);
            if (m.hasMatch())
                result.append({i, m.captured(2).trimmed()});
        }
    }
    return result;
}
