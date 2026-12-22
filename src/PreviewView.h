#ifndef PREVIEWVIEW_H
#define PREVIEWVIEW_H

#include "Theme.h"

#include <QHash>
#include <QSize>
#include <QTextBrowser>

class QResizeEvent;

class PreviewView : public QTextBrowser
{
    Q_OBJECT

public:
    explicit PreviewView(QWidget *parent = nullptr);

    void applyTheme(const Theme &theme);
    void setBaseDirectory(const QString &directory);
    void setRenderedHtml(const QString &html);

signals:
    void doubleClicked();

protected:
    void wheelEvent(QWheelEvent *event) override;
    void mouseDoubleClickEvent(QMouseEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private:
    void fitImages();

    Theme m_theme;
    QHash<QString, QSize> m_remoteSizes;
    bool m_fittingImages = false;
};

#endif // PREVIEWVIEW_H
