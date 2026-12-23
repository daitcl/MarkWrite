#ifndef DOCUMENTTAB_H
#define DOCUMENTTAB_H

#include "MarkdownEditor.h"
#include "MarkdownHighlighter.h"
#include "MarkdownRenderer.h"
#include "PreviewView.h"
#include "Theme.h"
#include "VditorView.h"

#include <QSizeF>
#include <QTimer>
#include <QVector>
#include <QWidget>

class QPrinter;
class QSplitter;
class QTextDocument;
class QFileSystemWatcher;
class QFrame;
class QLabel;
class QPushButton;

class DocumentTab : public QWidget
{
    Q_OBJECT

public:
    // The numeric values are persisted in session.json, so keep 0/1/2 stable.
    enum Mode { ReadMode = 0, SourceMode = 1, SplitMode = 2, LiveMode = 3 };

    explicit DocumentTab(QWidget *parent = nullptr);

    bool loadFile(const QString &path, QString *error = nullptr);
    bool saveFile(const QString &path, QString *error = nullptr);

    QString filePath() const { return m_path; }
    QString displayName() const;
    bool isModified() const { return m_modified; }
    void setModified(bool modified);
    bool hasExternalConflict() const { return m_externalConflict; }
    QString diskMarkdown() const { return m_diskMarkdown; }
    // 外部文件已变化且本地有未保存修改时，由提示条上的两个动作解决冲突。
    void reloadExternalVersion();
    void keepLocalVersion();

    MarkdownEditor *editor() const { return m_editor; }
    PreviewView *preview() const { return m_preview; }
    VditorView *vditor() const { return m_vditor; }

    QString markdown() const;
    void setMarkdown(const QString &text, const QString &path = QString());
    // 程序化替换正文（例如批量上传图片后改写链接）：保留当前模式、光标行列与滚动位置，
    // 但把文档标记为已修改，等待用户保存。显式传入 caretLine/caretColumn 时使用指定位置。
    void replaceMarkdown(const QString &text, int caretLine = -1, int caretColumn = -1);
    int cursorLine() const;
    int cursorColumn() const;

    // 切换标签时刷新状态栏统计，避免显示上一个文档的字数。
    void refreshMetrics();

    void setTheme(const Theme &theme);
    void setTypewriterMode(bool enabled);
    void setFocusMode(bool enabled);
    void setEditorFont(const QFont &font);
    void setNewlineStyle(const QString &style);
    QString newlineStyle() const { return m_newlineStyle; }
    void setLineNumbersVisible(bool visible);
    void setMode(Mode mode);
    Mode mode() const { return m_mode; }
    void setPreviewVisible(bool visible);

    void exportHtml(const QString &path, QString *error = nullptr);
    void exportPdf(const QString &path, QString *error = nullptr);
    // Printer preview and real printing share the PDF layout.
    void printToPrinter(QPrinter *printer);

    // (block number, heading text) pairs, in document order.
    QVector<QPair<int, QString>> outline() const;

signals:
    void modificationChanged(bool modified);
    void outlineChanged();
    void statisticsChanged(int characters, int words, int lines);
    void cursorPositionChanged(int line, int column);
    void modeChanged(int mode);
    // 无本地修改时已自动载入外部内容，或用户手动载入了外部版本。
    void externalChangeReloaded();
    // 外部内容与本地未保存修改冲突，界面已显示非模态提示条。
    void externalConflictDetected();
    // Live/Read 中右键点击了图片，source 为图片的 src 属性。
    void imageContextMenuRequested(const QString &source);

private slots:
    void renderPreview();
    void emitDocumentMetrics();
    void syncFromEditor();
    void syncFromPreview();
    void reportCursor();
    void onVditorContentChanged(const QString &markdown);
    void onVditorReadyChanged(bool ready);
    void checkExternalChange();

private:
    void scheduleRender();
    RenderTheme renderTheme() const;
    void pushEditorToVditor();
    void installWatcher(const QString &path);
    void refreshDiskMetadata(const QString &path);
    void applyExternalReload(const QString &text);
    void showExternalConflict();
    void clearExternalNotice();
    void updateExternalNoticeStyle();
    // Shared PDF / print layout: theme, base directory, remote images,
    // width fitting and heading page-break policy.
    void buildPrintDocument(QTextDocument &doc, const QSizeF &pageSize) const;

    MarkdownEditor *m_editor = nullptr;
    PreviewView *m_preview = nullptr;
    VditorView *m_vditor = nullptr;
    QSplitter *m_splitter = nullptr;
    MarkdownHighlighter *m_highlighter = nullptr;
    QTimer *m_renderTimer = nullptr;
    QTimer *m_statsTimer = nullptr;
    QFileSystemWatcher *m_watcher = nullptr;
    QTimer *m_watchTimer = nullptr;
    QFrame *m_externalNotice = nullptr;
    QLabel *m_externalNoticeLabel = nullptr;
    QPushButton *m_reloadExternalButton = nullptr;
    QPushButton *m_keepLocalButton = nullptr;

    QString m_path;
    QString m_newlineStyle = QStringLiteral("CRLF");
    QString m_liveMarkdown;
    QString m_lastEditorText;
    QString m_diskMarkdown;
    QString m_externalConflictMarkdown;
    qint64 m_diskSize = -1;
    qint64 m_diskMtime = 0;
    bool m_modified = false;
    bool m_syncing = false;
    bool m_externalConflict = false;
    bool m_diskMissing = false;
    Mode m_mode = LiveMode;
    int m_vditorCursorLine = 1;
    int m_vditorCursorColumn = 1;
    Theme m_theme;
    bool m_lineNumbersPreference = false;
};

#endif // DOCUMENTTAB_H
