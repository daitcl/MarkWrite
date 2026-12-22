#ifndef FILEINDEX_H
#define FILEINDEX_H

#include <QString>
#include <QStringList>
#include <QVector>

struct FileSearchHit
{
    QString path;
    int line = 0;   // 1-based
    int column = 0; // 1-based, byte/character index on the line
    QString preview;
};

// Small, UI-free helpers shared by Quick Open and the folder search dialog.
// Keeping them independent makes the matching/scanning rules testable from
// the command line without starting a WebEngine window.
class FileIndex
{
public:
    // Recursively collect Markdown/text files under root. Build folders,
    // dot folders and dependency folders are skipped by name.
    static QStringList collectMarkdownFiles(const QString &root, int maxFiles = 4000);

    // 0 means no query; higher is a better match; -1 means no match.
    static int fuzzyScore(const QString &query, const QString &path);

    // Sort paths by fuzzy score. Empty query preserves the input order, which
    // lets the caller put recently opened files on top.
    static QStringList filterPaths(const QStringList &paths, const QString &query,
                                   int limit = 300);

    // Literal, line-oriented text search. Case-insensitive by default.
    static QVector<FileSearchHit> searchText(const QString &root, const QString &query,
                                             bool caseSensitive = false,
                                             int maxHits = 300);
};

#endif // FILEINDEX_H
