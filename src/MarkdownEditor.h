#ifndef MARKDOWNEDITOR_H
#define MARKDOWNEDITOR_H

#include "Theme.h"

#include <QHash>
#include <QImage>
#include <QPlainTextEdit>

class QMimeData;
class MarkdownEditor;

class LineNumberArea : public QWidget
{
public:
    explicit LineNumberArea(MarkdownEditor *editor);

    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    MarkdownEditor *m_editor;
};

class MarkdownEditor : public QPlainTextEdit
{
    Q_OBJECT

public:
    explicit MarkdownEditor(QWidget *parent = nullptr);

    int lineNumberAreaWidth() const;
    void lineNumberAreaPaintEvent(QPaintEvent *event);

    void setTheme(const Theme &theme);
    void setLineNumbersVisible(bool visible);
    void setTypewriterMode(bool enabled);
    void setFocusMode(bool enabled);
    void setEditorFont(const QFont &font);
    void setLiveMode(bool enabled);
    void setLiveTypography(bool enabled);
    void setDocumentBaseDir(const QString &dir);
    void setIndentWidth(int spaces);
    void setAlignIndent(bool enabled);
    void setMatchBrackets(bool enabled);
    bool liveMode() const { return m_liveMode; }
    bool typewriterMode() const { return m_typewriter; }
    bool focusMode() const { return m_focusMode; }
    void centerCursor();
    void centerCursorInViewport();
    void gotoLine(int line, int column = 1, int selectCharacters = 0);

signals:
    void zoomChanged(int pointSize);
    void imagePasted(const QImage &image);

protected:
    void resizeEvent(QResizeEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void insertFromMimeData(const QMimeData *source) override;

private slots:
    void updateLineNumberAreaWidth(int newBlockCount);
    void updateLineNumberArea(const QRect &rect, int dy);
    void updateCurrentLine();

private:
    LineNumberArea *m_lineNumberArea;
    Theme m_theme;
    bool m_typewriter = false;
    bool m_focusMode = false;
    bool m_lineNumbers = false;
    bool m_liveMode = false;
    bool m_liveTypography = false;
    int m_indentWidth = 2;
    bool m_alignIndent = false;
    bool m_matchBrackets = true;
    QString m_documentBaseDir;
    QFont m_editorFont;
    QHash<QString, QImage> m_thumbnailCache;
};

#endif // MARKDOWNEDITOR_H
