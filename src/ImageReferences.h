#ifndef IMAGEREFERENCES_H
#define IMAGEREFERENCES_H

#include <QString>
#include <QVector>

// A local or remote image target found in Markdown (inline syntax or inline HTML).
// start/end index the replaceable part of the target inside the source string:
// for ![alt](<path with space>) that is the inner path (angle brackets stay),
// and for <img src="path"> that is the inner attribute value (quotes stay).
// fullStart/fullEnd cover the whole image syntax, which lets callers convert
// Markdown <-> HTML, apply zoom styles, or remove the image.
struct ImageReference
{
    int start = 0;
    int end = 0;
    int fullStart = 0;
    int fullEnd = 0;
    QString target;        // raw target as written in the document
    QString alt;           // image alt text (decoded)
    QString localPath;     // resolved absolute path when isLocal is true
    bool isLocal = false;
    bool angleWrapped = false;
    bool htmlAttribute = false;
    bool isHtml = false;
    int zoomPercent = 100;
};

// Finds Markdown images and inline HTML <img> tags in document order, skipping
// fenced code blocks and inline code spans. Remote URLs are returned with
// isLocal=false so callers can decide whether to ignore or display them.
QVector<ImageReference> findImageReferences(const QString &markdown,
                                            const QString &documentPath);

// Finds the references whose rendered src matches "source". The source may be
// the original Markdown target, an absolute path, or a file:// URL.
QVector<ImageReference> findImageReferencesForSource(const QString &markdown,
                                                     const QString &documentPath,
                                                     const QString &source);

bool imageReferenceMatchesSource(const ImageReference &reference,
                                 const QString &documentPath,
                                 const QString &source);
bool sameLocalFilePath(const QString &left, const QString &right);

// Resolves one image target (as written in Markdown or read from an <img> src)
// to an absolute local file path. Returns an empty string for remote/non-file
// targets.
QString resolveLocalImagePath(const QString &target, const QString &documentPath);

// Replaces every reference to absolutePath (matching resolved local path) with
// newTarget, preserving angle brackets, titles, quotes and surrounding syntax.
// Returns the original string when nothing matched.
QString replaceLocalImagePath(const QString &markdown, const QString &documentPath,
                              const QString &absolutePath, const QString &newTarget);

// Returns the image target without Markdown/HTML escaping, suitable for loading
// or downloading the referenced image.
QString decodedImageTarget(const ImageReference &reference);

// Replaces every reference matching source (local or remote) with newTarget,
// preserving alt text, titles, angle brackets, quotes and surrounding syntax.
QString replaceImageTarget(const QString &markdown, const QString &documentPath,
                           const QString &source, const QString &newTarget);

// Converts all references matching source between Markdown and HTML syntax.
// zoomPercent < 0 keeps the current zoom when converting to HTML.
QString convertImageSyntax(const QString &markdown, const QString &documentPath,
                           const QString &source, bool toHtml, int zoomPercent = -1);

// Applies a Typora-style zoom (e.g. 50 -> style="zoom:50%;"). Markdown images are
// converted to HTML when a non-100% zoom is requested; 100% removes the zoom.
QString setImageZoom(const QString &markdown, const QString &documentPath,
                     const QString &source, int percent);

// Removes all references matching source from the document.
QString removeImageReferences(const QString &markdown, const QString &documentPath,
                              const QString &source);

// Replaces an empty ![]() placeholder ending at 1-based (line, column) with
// imageMarkdown. newColumn receives the caret column after the replacement.
// Returns markdown unchanged when no placeholder is found.
QString replaceEmptyImagePlaceholder(const QString &markdown, int line, int column,
                                     const QString &imageMarkdown, int *newColumn = nullptr);

#endif // IMAGEREFERENCES_H