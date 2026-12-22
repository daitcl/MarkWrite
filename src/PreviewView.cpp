#include "PreviewView.h"

#include "ImageLayout.h"
#include "RemoteImages.h"

#include <QDir>
#include <QResizeEvent>
#include <QTextDocument>
#include <QMouseEvent>
#include <QUrl>
#include <QWheelEvent>

PreviewView::PreviewView(QWidget *parent)
    : QTextBrowser(parent)
{
    setOpenExternalLinks(true);
    setOpenLinks(true);
    setFrameShape(QFrame::NoFrame);
    setVerticalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    document()->setDocumentMargin(28);
    m_theme = Theme::byName(QStringLiteral("github"));
    applyTheme(m_theme);
}

void PreviewView::applyTheme(const Theme &theme)
{
    m_theme = theme;
    QPalette pal = palette();
    pal.setColor(QPalette::Base, QColor(theme.previewBg));
    pal.setColor(QPalette::Text, QColor(theme.previewFg));
    setPalette(pal);
    viewport()->setAutoFillBackground(true);
    viewport()->setBackgroundRole(QPalette::Base);
}

void PreviewView::setBaseDirectory(const QString &directory)
{
    document()->setBaseUrl(QUrl::fromLocalFile(QDir(directory).absolutePath() + QLatin1Char('/')));
    setSearchPaths(QStringList() << directory);
}

void PreviewView::setRenderedHtml(const QString &html)
{
    QTextBrowser::setHtml(html);
    // Qt's text engine has no network layer: pull the remote badges/images
    // (cached after the first load) so README header rows are not blank.
    m_remoteSizes = RemoteImages::attach(document(), html);
    fitImages();
}

void PreviewView::fitImages()
{
    if (m_fittingImages || !document() || document()->isEmpty())
        return;

    const int margin = int(document()->documentMargin());
    const int documentWidth = viewport()->width() - 2 * margin;
    if (documentWidth <= 0)
        return;

    // renderDocument() uses an 86%-width centered column in reading mode.
    // Keep images inside that column instead of letting their native pixel
    // size push the horizontal scrollbar out.
    const int availableWidth = qMax(120, int(documentWidth * 0.86) - 6);
    m_fittingImages = true;
    ImageLayout::fitToWidth(document(), availableWidth, document()->baseUrl(), 0,
                            m_remoteSizes.isEmpty() ? nullptr : &m_remoteSizes);
    m_fittingImages = false;
}

void PreviewView::resizeEvent(QResizeEvent *event)
{
    QTextBrowser::resizeEvent(event);
    fitImages();
}

void PreviewView::mouseDoubleClickEvent(QMouseEvent *event)
{
    emit doubleClicked();
    QTextBrowser::mouseDoubleClickEvent(event);
}

void PreviewView::wheelEvent(QWheelEvent *event)
{
    if (event->modifiers() & Qt::ControlModifier) {
        QFont f = document()->defaultFont();
        int size = f.pointSize();
        size += event->angleDelta().y() > 0 ? 1 : -1;
        size = qBound(7, size, 36);
        f.setPointSize(size);
        document()->setDefaultFont(f);
        event->accept();
        return;
    }
    QTextBrowser::wheelEvent(event);
}
