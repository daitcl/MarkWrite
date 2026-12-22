#ifndef HISTORYMANAGER_H
#define HISTORYMANAGER_H

#include <QDateTime>
#include <QString>
#include <QVector>

struct HistoryEntry
{
    QDateTime timestamp;
    QString path;
    QString documentPath;
    QString versionId;
    QString parentId;
    QString contentSha;
    QString source = QStringLiteral("local");
    QString kind;
    qint64 size = 0;
};

class HistoryManager
{
public:
    // Stores an incremental version of the file content under the app data
    // directory. The first version is a baseline; later versions normally store
    // only a compressed line patch.
    static void snapshot(const QString &filePath, const QString &content);

    // Newest first.
    static QVector<HistoryEntry> entries(const QString &filePath);

    static QString read(const HistoryEntry &entry, bool *ok = nullptr);

    // Used by the cloud sync layer.
    static QString historyDirectory(const QString &filePath);
};

#endif // HISTORYMANAGER_H
