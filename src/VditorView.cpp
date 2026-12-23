#include "VditorView.h"

#include <algorithm>
#include <functional>

#include <QApplication>
#include <QColor>
#include <QDateTime>
#include <QImage>
#include <QJsonArray>
#include <QRegularExpression>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtGlobal>
#include <QWebChannel>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineSettings>
#include <QWebEngineView>
#include <QWidget>

namespace {

// QWebEngineView 默认把 Ctrl+滚轮当成 Chromium 页面缩放。
// 写作窗口里这会让正文、表格、代码块突然变大变小，且缩放会保留到
// 下一个标签页；这里吞掉 Ctrl+wheel 与 Ctrl+加/减/0 的缩放快捷键，
// 只保留普通滚动。
class VditorWebView : public QWebEngineView
{
public:
    explicit VditorWebView(QWidget *parent = nullptr)
        : QWebEngineView(parent)
    {
    }

    void setCtrlWheelZoom(bool enabled) { m_ctrlWheelZoom = enabled; }
    void setZoomPercent(int percent)
    {
        m_zoomPercent = percent;
        setZoomFactor(percent / 100.0);
    }
    int zoomPercent() const { return m_zoomPercent; }
    std::function<void(int)> zoomStepHandler;

protected:
    void wheelEvent(QWheelEvent *event) override
    {
        if (event->modifiers() & Qt::ControlModifier) {
            if (m_ctrlWheelZoom && zoomStepHandler) {
                const int delta = event->angleDelta().y();
                if (delta != 0) {
                    zoomStepHandler(delta > 0 ? 1 : -1);
                    event->accept();
                    return;
                }
            }
            event->accept();
            return;
        }
        QWebEngineView::wheelEvent(event);
    }

    void keyPressEvent(QKeyEvent *event) override
    {
        if (event->modifiers() & Qt::ControlModifier) {
            switch (event->key()) {
            case Qt::Key_Plus:
            case Qt::Key_Equal:
            case Qt::Key_Minus:
            case Qt::Key_0:
                event->accept();
                return;
            default:
                break;
            }
        }
        QWebEngineView::keyPressEvent(event);
    }

private:
    bool m_ctrlWheelZoom = false;
    int m_zoomPercent = 100;
};

} // namespace

VditorBridge::VditorBridge(QObject *parent)
    : QObject(parent)
{
}

void VditorBridge::onReady()
{
    emit ready();
}

void VditorBridge::onInput(QString markdown)
{
    emit contentChanged(markdown);
}

void VditorBridge::onFocus()
{
    emit focusChanged(true);
}

void VditorBridge::onBlur()
{
    emit focusChanged(false);
}

void VditorBridge::onCursorPosition(int line, int column)
{
    emit cursorPositionChanged(qMax(1, line), qMax(1, column));
}

void VditorBridge::onImagePasted(const QString &base64)
{
    const QByteArray data = QByteArray::fromBase64(base64.toUtf8());
    QImage image;
    if (!image.loadFromData(data))
        return;
    emit imagePasted(image);
}

void VditorBridge::onImageContextMenu(const QString &source)
{
    emit imageContextMenuRequested(source);
}

void VditorBridge::onImagePlaceholderBrowse(int line, int column, const QString &markdown)
{
    emit imagePlaceholderBrowseRequested(qMax(1, line), qMax(1, column), markdown);
}

void VditorBridge::onImagePlaceholderPath(int line, int column, const QString &markdown,
                                          const QString &path)
{
    emit imagePlaceholderPathEntered(qMax(1, line), qMax(1, column), markdown, path);
}

VditorView::VditorView(QWidget *parent)
    : QWidget(parent)
{
    m_theme = Theme::byName(QStringLiteral("github"));

    m_view = new VditorWebView(this);
    m_view->setObjectName(QStringLiteral("vditorWebView"));
    m_view->setFocusPolicy(Qt::StrongFocus);
    // 原生菜单由页面 contextmenu 监听触发 Qt QMenu 弹出；这里禁止 WebEngine 自带菜单。
    m_view->setContextMenuPolicy(Qt::NoContextMenu);
    static_cast<VditorWebView *>(m_view)->setZoomPercent(m_zoomPercent);
    static_cast<VditorWebView *>(m_view)->zoomStepHandler = [this](int direction) {
        int next = m_zoomPercent + direction * 10;
        next = qBound(80, next, 200);
        setZoomPercent(next);
        emit zoomChanged(next);
    };
    qApp->installEventFilter(this);

    // qrc 页面读取 qrc 资源不需要额外放行；这里只放行本地图片，
    // 不放行远程 URL，避免编辑器里的 Markdown 直接访问外网。
    m_view->settings()->setAttribute(QWebEngineSettings::JavascriptEnabled, true);
    m_view->settings()->setAttribute(QWebEngineSettings::LocalContentCanAccessFileUrls, true);
    m_view->settings()->setAttribute(QWebEngineSettings::LocalContentCanAccessRemoteUrls, false);

    m_bridge = new VditorBridge(this);
    m_channel = new QWebChannel(this);
    m_channel->registerObject(QStringLiteral("bridge"), m_bridge);
    m_view->page()->setWebChannel(m_channel);

    connect(m_bridge, &VditorBridge::ready, this, [this]() {
        const bool firstReady = !m_ready;
        m_ready = true;
        applyZoom();
        emit readyChanged(true);
        sendTheme();
        emit m_bridge->readOnlyChanged(m_readOnly);
        if (!m_baseDirectory.isEmpty())
            emit m_bridge->baseDirectoryChanged(m_baseDirectory);
        // 只在首次 ready 时推文档，避免预览渲染触发 after → onReady 时把旧内容盖回去。
        if (firstReady && !m_markdown.isEmpty()) {
            if (m_hasPendingCaret)
                emit m_bridge->markdownSetAt(m_markdown, m_pendingCaretLine, m_pendingCaretColumn);
            else
                emit m_bridge->markdownSet(m_markdown);
        }
        // 页面重载后把写作模式状态补回去。
        applyWritingModes();
        setSpellCheckEnabled(m_spellCheck);
    });
    connect(m_bridge, &VditorBridge::contentChanged, this, [this](const QString &markdown) {
        if (m_syncing)
            return;
        m_markdown = markdown;
        emit contentChanged(markdown);
    });
    connect(m_bridge, &VditorBridge::focusChanged, this, &VditorView::focusChanged);
    connect(m_bridge, &VditorBridge::cursorPositionChanged,
            this, &VditorView::cursorPositionChanged);
    connect(m_bridge, &VditorBridge::imagePasted, this, &VditorView::imagePasted);
    connect(m_bridge, &VditorBridge::imageContextMenuRequested,
            this, &VditorView::imageContextMenuRequested);
    connect(m_bridge, &VditorBridge::imagePlaceholderBrowseRequested,
            this, &VditorView::imagePlaceholderBrowseRequested);
    connect(m_bridge, &VditorBridge::imagePlaceholderPathEntered,
            this, &VditorView::imagePlaceholderPathEntered);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_view);

    connect(m_view->page(), &QWebEnginePage::loadStarted, this, [this]() { m_ready = false; });
    m_view->setUrl(QUrl(QStringLiteral("qrc:/vditor/editor.html")));
}

void VditorView::setMarkdown(const QString &markdown)
{
    m_markdown = markdown;
    m_hasPendingCaret = false;
    if (!m_ready)
        return;

    m_syncing = true;
    emit m_bridge->markdownSet(markdown);
    QTimer::singleShot(0, this, [this]() { m_syncing = false; });
}

void VditorView::setMarkdownAt(const QString &markdown, int line, int column)
{
    m_markdown = markdown;
    m_pendingCaretLine = qMax(1, line);
    m_pendingCaretColumn = qMax(1, column);
    m_hasPendingCaret = true;
    if (!m_ready)
        return;

    m_syncing = true;
    emit m_bridge->markdownSetAt(markdown, m_pendingCaretLine, m_pendingCaretColumn);
    QTimer::singleShot(0, this, [this]() { m_syncing = false; });
}

void VditorView::restoreCursorPosition(int line, int column)
{
    m_pendingCaretLine = qMax(1, line);
    m_pendingCaretColumn = qMax(1, column);
    m_hasPendingCaret = true;
    if (!m_ready)
        return;
    emit m_bridge->cursorPositionRequested(m_pendingCaretLine, m_pendingCaretColumn);
}

bool VditorView::eventFilter(QObject *watched, QEvent *event)
{
    // Ctrl+1…6 在 override 阶段认领后，还要把随后的 KeyPress 一并吞掉，
    // 否则 Chromium 会把数字当普通文本插到正文里。
    if (event->type() == QEvent::KeyPress && m_pendingHeadingKey >= 0) {
        QKeyEvent *k = static_cast<QKeyEvent *>(event);
        if (k->key() == m_pendingHeadingKey) {
            m_pendingHeadingKey = -1;
            return true;
        }
    }
    if (m_view && watched) {
        QWidget *widget = qobject_cast<QWidget *>(watched);
        const bool insideView = widget
                                && (widget == m_view || m_view->isAncestorOf(widget));

        // WebEngine 会把 Ctrl+1…6 当成浏览器快捷键接受掉 ShortcutOverride，
        // QAction 永远收不到。这里在 override 阶段直接处理掉（Chromium 认领
        // 之前），Ctrl+0 变回正文。重复投递用时间戳去重，避免插两次 "# "。
        if (event->type() == QEvent::ShortcutOverride && m_view->isVisible()) {
            QKeyEvent *k = static_cast<QKeyEvent *>(event);
            QWidget *focus = QApplication::focusWidget();
            const bool webFocused = focus
                                    && (focus == m_view || m_view->isAncestorOf(focus));
            if (webFocused && k->modifiers() == Qt::ControlModifier) {
                const int key = k->key();
                int level = -1;
                if (key >= Qt::Key_1 && key <= Qt::Key_6)
                    level = key - Qt::Key_1 + 1;
                else if (key == Qt::Key_0)
                    level = 0;
                if (level >= 0) {
                    // 同一个按键事件可能被投递多次，用系统时间戳去重；
                    // 连按两次 Ctrl+1（切换回正文）是两个不同事件，不受影响。
                    if (k->timestamp() != m_lastHeadingEventTs) {
                        m_lastHeadingEventTs = k->timestamp();
                        m_pendingHeadingKey = key;
                        setHeadingLevel(level);
                    }
                    return true;
                }
            }
        }

        if (insideView && event->type() == QEvent::Wheel) {
            QWheelEvent *wheel = static_cast<QWheelEvent *>(event);
            if (wheel->modifiers() & Qt::ControlModifier) {
                wheel->accept();
                return true;
            }
        }

        if (insideView && event->type() == QEvent::KeyPress) {
            QKeyEvent *key = static_cast<QKeyEvent *>(event);
            if (key->modifiers() & Qt::ControlModifier) {
                switch (key->key()) {
                case Qt::Key_Plus:
                case Qt::Key_Equal:
                case Qt::Key_Minus:
                    key->accept();
                    return true;
                default:
                    break;
                }
            }
        }
    }

    return QWidget::eventFilter(watched, event);
}

void VditorView::insertMarkdown(const QString &text)
{
    if (m_ready)
        emit m_bridge->insertRequested(text);
}

void VditorView::setReadOnly(bool readOnly)
{
    m_readOnly = readOnly;
    if (m_ready)
        emit m_bridge->readOnlyChanged(readOnly);
}

void VditorView::applyTheme(const Theme &theme)
{
    m_theme = theme;
    if (m_ready)
        sendTheme();

    const QColor bg(theme.previewBg);
    if (bg.isValid())
        m_view->page()->setBackgroundColor(bg);
}

void VditorView::setEditorFont(const QFont &font)
{
    m_editorFont = font;
    if (m_ready)
        sendTheme();
}

void VditorView::setZoomPercent(int percent)
{
    m_zoomPercent = qBound(80, percent, 200);
    applyZoom();
}

void VditorView::setCtrlWheelZoom(bool enabled)
{
    m_ctrlWheelZoom = enabled;
    if (m_view)
        static_cast<VditorWebView *>(m_view)->setCtrlWheelZoom(enabled);
}

void VditorView::applyZoom()
{
    if (m_view)
        static_cast<VditorWebView *>(m_view)->setZoomPercent(m_zoomPercent);
}

void VditorView::setBaseDirectory(const QString &directory)
{
    m_baseDirectory = directory;
    if (m_ready)
        emit m_bridge->baseDirectoryChanged(directory);
}

void VditorView::setFocusMode(bool enabled)
{
    m_focusMode = enabled;
    if (m_ready)
        applyWritingModes();
}

void VditorView::setTypewriterMode(bool enabled)
{
    m_typewriterMode = enabled;
    if (m_ready)
        applyWritingModes();
}

void VditorView::setSpellCheckEnabled(bool enabled)
{
    m_spellCheck = enabled;
    if (!m_view || !m_view->page())
        return;
    if (QWebEngineProfile *profile = m_view->page()->profile()) {
        profile->setSpellCheckEnabled(enabled);
        if (enabled)
            profile->setSpellCheckLanguages(QStringList() << QStringLiteral("en-US"));
    }
    if (!m_ready)
        return;
    m_view->page()->runJavaScript(
        QStringLiteral("document.body.spellcheck=%1;"
                       "var r=document.querySelector('.vditor-ir .vditor-reset');"
                       "if(r){r.setAttribute('spellcheck','%2');}"
                       "if(window.mwSetSpellCheck){window.mwSetSpellCheck(%1);}")
            .arg(enabled ? QStringLiteral("true") : QStringLiteral("false"),
                 enabled ? QStringLiteral("true") : QStringLiteral("false")));
}

void VditorView::applyWritingModes()
{
    if (!m_ready)
        return;
    m_view->page()->runJavaScript(
        QStringLiteral("window.mwSetFocusMode && window.mwSetFocusMode(%1);"
                       "window.mwSetTypewriterMode && window.mwSetTypewriterMode(%2);")
            .arg(m_focusMode ? QStringLiteral("true") : QStringLiteral("false"),
                 m_typewriterMode ? QStringLiteral("true") : QStringLiteral("false")));
}

void VditorView::wrapSelection(const QString &left, const QString &right)
{
    if (!m_ready)
        return;
    auto jsString = [](const QString &value) {
        return QString::fromUtf8(QJsonDocument(QJsonArray{value}).toJson(QJsonDocument::Compact))
            .mid(1)
            .chopped(1);
    };
    m_view->page()->runJavaScript(
        QStringLiteral("window.mwWrapSelection && window.mwWrapSelection(%1, %2);")
            .arg(jsString(left), jsString(right)));
}

void VditorView::setHeadingLevel(int level)
{
    if (!m_ready)
        return;
    // 同一次按键可能既走 ShortcutOverride 又触发 QAction，这里按时间戳去重，
    // 否则第二次会把刚设好的标题又切回正文。
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (now - m_lastHeadingCallMs < 150)
        return;
    m_lastHeadingCallMs = now;

    // 页面只负责告诉 Qt 当前块的级别和纯文本；Markdown 由 Qt 改，
    // 再走 setMarkdown 整篇重渲染。这样不会和 Vditor 自己的渲染流程打架。
    m_view->page()->runJavaScript(
        QStringLiteral("window.mwHeadingInfo ? window.mwHeadingInfo() : ''"),
        [this, level](const QVariant &v) {
            const QString info = v.toString();
            const int sep = info.indexOf(QLatin1Char('|'));
            if (sep <= 0)
                return;
            const int currentLevel = info.left(sep).toInt();
            const QString text = info.mid(sep + 1).trimmed();
            if (text.isEmpty())
                return;

            // 把 Markdown 里的一行压成“纯文本”，便于和 DOM 里的 textContent 对齐。
            auto plain = [](QString line) {
                line.remove(QRegularExpression(QStringLiteral("^#{1,6}\\s*")));
                line.remove(QRegularExpression(QStringLiteral("\\[([^\\]]*)\\]\\([^)]*\\)")));
                line.remove(QLatin1Char('*'));
                line.remove(QLatin1Char('`'));
                line.remove(QLatin1Char('~'));
                return line.trimmed();
            };

            QStringList lines = m_markdown.split(QLatin1Char('\n'));
            QVector<int> hits;
            for (int i = 0; i < lines.size(); ++i) {
                if (plain(lines.at(i)) == text)
                    hits.append(i);
            }
            if (hits.size() != 1)
                return;

            const int index = hits.first();
            QString line = lines.at(index);
            int marks = 0;
            while (marks < line.size() && line.at(marks) == QLatin1Char('#') && marks < 6)
                ++marks;
            QString body = line.mid(marks);
            if (body.startsWith(QLatin1Char(' ')))
                body.remove(0, 1);
            const QString prefix = level > 0 ? QString(level, QLatin1Char('#')) + QLatin1Char(' ') : QString();
            // Ctrl+0，或对已经是这一级的标题再按一次：去掉标记回到正文。
            lines[index] = (level == 0 || currentLevel == level) ? body : prefix + body;
            const QString updated = lines.join(QLatin1Char('\n'));
            if (updated == m_markdown)
                return;

            const QString jsText = QString::fromUtf8(
                QJsonDocument(QJsonArray{text}).toJson(QJsonDocument::Compact)).mid(1).chopped(1);
            m_view->page()->runJavaScript(
                QStringLiteral("window.__mwCaretText = %1;").arg(jsText));
            setMarkdown(updated);
            emit contentChanged(updated);
        });
}

void VditorView::focusEditor()
{
    m_view->setFocus(Qt::OtherFocusReason);
    if (m_ready)
        emit m_bridge->focusRequested();
}

void VditorView::scrollToTop()
{
    if (m_ready)
        m_view->page()->runJavaScript(QStringLiteral("window.scrollToTop();"));
}

void VditorView::reloadImages()
{
    if (m_ready)
        emit m_bridge->reloadImagesRequested();
}

void VditorView::sendTheme()
{
    const QJsonDocument doc(themeJson());
    emit m_bridge->themeChanged(doc.toJson(QJsonDocument::Compact));
}

QJsonObject VditorView::themeJson() const
{
    QJsonObject obj;
    obj.insert(QStringLiteral("bg"), m_theme.previewBg);
    obj.insert(QStringLiteral("fg"), m_theme.previewFg);
    obj.insert(QStringLiteral("muted"), m_theme.muted);
    obj.insert(QStringLiteral("accent"), m_theme.accent);
    obj.insert(QStringLiteral("link"), m_theme.link);
    obj.insert(QStringLiteral("codeBg"), m_theme.codeBg);
    obj.insert(QStringLiteral("codeFg"), m_theme.codeFg);
    obj.insert(QStringLiteral("border"), m_theme.border);
    obj.insert(QStringLiteral("quoteBar"), m_theme.quoteBar);
    obj.insert(QStringLiteral("dark"), m_theme.dark);

    QString bodyFont = m_theme.bodyFont;
    QString monoFont = m_theme.monoFont;
    if (!m_editorFont.family().isEmpty()) {
        // 编辑器字体只用于代码/源码等等宽场景；正文继续使用主题的正文字体，
        // 否则默认的 Consolas 会把整个 Markdown 正文变成等宽字体。
        monoFont = QStringLiteral("'%1'").arg(m_editorFont.family());
        if (m_editorFont.pointSize() > 0) {
            // QFont 的单位是 point，不是 CSS 的 px。12pt ≈ 16px；
            // 若直接写成 12px，正文和代码块都会比 Typora 小一圈。
            obj.insert(QStringLiteral("fontSize"),
                       QStringLiteral("%1pt").arg(m_editorFont.pointSize()));
        }
    }
    obj.insert(QStringLiteral("bodyFont"), bodyFont);
    obj.insert(QStringLiteral("monoFont"), monoFont);
    return obj;
}
