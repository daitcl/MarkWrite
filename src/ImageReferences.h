#ifndef IMAGEREFERENCES_H
#define IMAGEREFERENCES_H

#include <QString>
#include <QVector>

// A local or remote image target found in Markdown (inline syntax or inline HTML).
// start/end index the replaceable part of the target inside the source string:
// for ![alt](<path with space>) that is the inner path (angle brackets stay),
// and for <img src="path"> that is the inner attribute value (quotes stay).
struct ImageReference
{
    int start = 0;
    int end = 0;
    QString target;        // raw target as written in the document
    QString localPath;     // resolved absolute path when isLocal is true
    bool isLocal = false;
    bool angleWrapped = false;
    bool htmlAttribute = false;
};

// Finds Markdown images and inline HTML <img> tags in document order, skipping
// fenced code blocks and inline code spans. Remote URLs are returned with
// isLocal=false so callers can decide whether to ignore or display them.
QVector<ImageReference> findImageReferences(const QString &markdown,
                                            const QString &documentPath);

// Resolves one image target (as written in Markdown or read from an <img> src)
// to an absolute local file path. Returns an empty string for remote/non-file
// targets.
QString resolveLocalImagePath(const QString &target, const QString &documentPath);

// Replaces every reference to absolutePath (matching resolved local path) with
// newTarget, preserving angle brackets, titles, quotes and surrounding syntax.
// Returns the original string when nothing matched.
QString replaceLocalImagePath(const QString &markdown, const QString &documentPath,
                              const QString &absolutePath, const QString &newTarget);

#endif // IMAGEREFERENCES_H