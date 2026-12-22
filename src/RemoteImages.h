#ifndef REMOTEIMAGES_H
#define REMOTEIMAGES_H

#include <QHash>
#include <QSize>
#include <QString>

class QTextDocument;

// Downloads <img src="http(s)://..."> targets referenced by rendered HTML and
// registers the bitmaps as QTextDocument image resources. Qt's rich-text engine
// (split preview and PDF export) cannot fetch remote images on its own, so
// without this the HTML block of a GitHub README renders its badges as blanks.
// Results are cached per URL for the lifetime of the process, and failed hosts
// are remembered so a re-render never waits twice for the same image.
namespace RemoteImages {

// Registers cached or newly downloaded images in `doc` and returns the natural
// (CSS pixel) sizes, keyed by the `src` string exactly as it appears in HTML.
// `timeoutMs` bounds the total time spent downloading during this call.
QHash<QString, QSize> attach(QTextDocument *doc, const QString &html, int timeoutMs = 12000);

} // namespace RemoteImages

#endif // REMOTEIMAGES_H
