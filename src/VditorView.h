#ifndef VDITORVIEW_H
#define VDITORVIEW_H

#include "Theme.h"

#include <QEvent>
#include <QFont>
#include <QImage>
#include <QJsonObject>
#include <QObject>
#include <QString>
#include <QWidget>

class QWebChannel;
class QWebEngineView;

// QWebChannel 的 C++ 端。JS 通过 onReady/onInput 把状态送回 Qt，
// Qt 通过 markdownSet/themeChanged 等信号把内容推回页面。
class VditorBridge : public QObject
{
    Q_OBJECT

public:
    explicit VditorBridge(QObject *parent = nullptr);

public slots:
    void onReady();
    void onInput(QString markdown);
    void onFocus();
    void onBlur();
    void onCursorPosition(int line, int column);
    void onImagePasted(const QString &base64);
    void onImageContextMenu(const QString &source);
    void onImagePlaceholderBrowse(int line, int column, const QString &markdown);
    void onImagePlaceholderPath(int line, int column, const QString &markdown,
                                const QString &path);

signals:
    void ready();
    void contentChanged(const QString &markdown);
    void focusChanged(bool focused);
    void cursorPositionChanged(int line, int column);
    void imagePasted(const QImage &image);
    void imageContextMenuRequested(const QString &source);
    void imagePlaceholderBrowseRequested(int line, int column, const QString &markdown);
    void imagePlaceholderPathEntered(int line, int column, const QString &markdown,
                                     const QString &path);

    // C++ -> JS
    void markdownSet(const QString &markdown);
    void markdownSetAt(const QString &markdown, int line, int column);
    void cursorPositionRequested(int line, int column);
    void themeChanged(const QString &themeJson);
    void readOnlyChanged(bool readOnly);
    void focusRequested();
    void insertRequested(const QString &text);
    void baseDirectoryChanged(const QString &directory);
    void reloadImagesRequested();
};

class VditorView : public QWidget
{
    Q_OBJECT

public:
    explicit VditorView(QWidget *parent = nullptr);

    bool isReady() const { return m_ready; }
    QString markdown() const { return m_markdown; }
    QWebEngineView *webView() const { return m_view; }

    void setMarkdown(const QString &markdown);
    // Replace the document and place the caret at 1-based (line, column) in
    // source coordinates once Vditor finishes rendering.
    void setMarkdownAt(const QString &markdown, int line, int column);
    // Restore the caret inside the existing Vditor document without reloading it.
    void restoreCursorPosition(int line, int column);
    void insertMarkdown(const QString &text);
    void setReadOnly(bool readOnly);
    void applyTheme(const Theme &theme);
    void setEditorFont(const QFont &font);
    void setBaseDirectory(const QString &directory);
    void setFocusMode(bool enabled);
    void setTypewriterMode(bool enabled);
    void setSpellCheckEnabled(bool enabled);
    void setZoomPercent(int percent);
    void setCtrlWheelZoom(bool enabled);
    // Wraps the current selection with Markdown markers (Ctrl+B / Ctrl+I ...)
    // without leaving LiveMode.
    void wrapSelection(const QString &left, const QString &right);
    // Turns the block under the caret into a heading (1-6) or plain paragraph (0)
    // inside LiveMode, without leaving the IR editor.
    void setHeadingLevel(int level);
    void focusEditor();
    void scrollToTop();
    void reloadImages();

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

signals:
    void contentChanged(const QString &markdown);
    void readyChanged(bool ready);
    void focusChanged(bool focused);
    void cursorPositionChanged(int line, int column);
    void imagePasted(const QImage &image);
    void imageContextMenuRequested(const QString &source);
    void imagePlaceholderBrowseRequested(int line, int column, const QString &markdown);
    void imagePlaceholderPathEntered(int line, int column, const QString &markdown,
                                     const QString &path);
    void zoomChanged(int percent);

private:
    void sendTheme();
    void applyWritingModes();
    void applyZoom();
    QJsonObject themeJson() const;

    QWebEngineView *m_view = nullptr;
    VditorBridge *m_bridge = nullptr;
    QWebChannel *m_channel = nullptr;

    QString m_markdown;
    QString m_baseDirectory;
    bool m_ready = false;
    bool m_readOnly = false;
    bool m_focusMode = false;
    bool m_typewriterMode = false;
    bool m_spellCheck = true;
    bool m_ctrlWheelZoom = false;
    int m_zoomPercent = 100;
    bool m_syncing = false;
    int m_pendingHeadingKey = -1;
    quint32 m_lastHeadingEventTs = 0;
    qint64 m_lastHeadingCallMs = 0;
    int m_pendingCaretLine = 1;
    int m_pendingCaretColumn = 1;
    bool m_hasPendingCaret = false;
    Theme m_theme;
    QFont m_editorFont;
};

#endif // VDITORVIEW_H
