#ifndef IMAGELAYOUT_H
#define IMAGELAYOUT_H

#include <QHash>
#include <QSize>
#include <QUrl>

class QTextDocument;

namespace ImageLayout {

// Natural pixel size of an image referenced from a QTextDocument. Returns an
// invalid QSize when the image cannot be read (remote URLs, missing files).
QSize naturalImageSize(const QString &name, const QUrl &baseUrl);

// Downscale image fragments in a QTextDocument so they never exceed
// `availableWidth`, preserving aspect ratio. Images smaller than the limit
// keep their natural size. When `availableHeight` is positive, the image is
// also constrained vertically (used by PDF export so a tall image cannot spill
// onto a second page). This is the Qt-rich-text equivalent of CSS
// `img { max-width: 100%; height: auto; }`, which QTextDocument does not support.
// `knownSizes` supplies natural sizes for images the reader cannot inspect
// locally (downloaded remote images); entries win over file probing.
void fitToWidth(QTextDocument *document, int availableWidth, const QUrl &baseUrl,
                int availableHeight = 0,
                const QHash<QString, QSize> *knownSizes = nullptr);

} // namespace ImageLayout

#endif // IMAGELAYOUT_H
