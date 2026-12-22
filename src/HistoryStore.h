#ifndef HISTORYSTORE_H
#define HISTORYSTORE_H

#include <QDateTime>
#include <QJsonObject>
#include <QMutex>
#include <QString>
#include <QStringList>
#include <QVector>

struct HistoryVersion
{
    QString id;
    QString parentId;
    QString baseId;
    QString kind; // "base" or "patch"
    QDateTime createdAt;
    QString contentSha;
    qint64 size = 0;
    QString patchSha;
    QVector<QPair<QString, qint64>> chunks; // sha, original size
};

// Local, append-only version store. A document has one index.json and a set of
// immutable blobs; normal versions store a line patch against their parent and
// every 20 versions (or when a patch gets too large) a full baseline is added.
class HistoryStore
{
public:
    static HistoryStore &instance();

    void snapshot(const QString &filePath, const QString &content);

    // Newest first.
    QVector<HistoryVersion> versions(const QString &filePath) const;
    QString readVersion(const QString &filePath, const QString &versionId,
                        bool *ok = nullptr) const;

    QString directoryFor(const QString &filePath) const;
    QString documentId(const QString &filePath) const;
    QString indexFilePath(const QString &filePath) const;
    QString versionFilePath(const QString &filePath, const QString &versionId) const;
    QString blobFilePath(const QString &filePath, const QString &sha) const;

    QJsonObject rawIndex(const QString &filePath) const;
    QJsonObject rawVersion(const QString &filePath, const QString &versionId) const;
    QByteArray rawBlob(const QString &filePath, const QString &sha) const;
    bool importBlob(const QString &filePath, const QString &sha,
                    const QByteArray &compressed, QString *error = nullptr);

    // Used after downloading a remote index; local versions always win on ID
    // collisions. Returns true when the local index changed.
    bool mergeRemoteIndex(const QString &filePath, const QJsonObject &remote,
                          QString *error = nullptr);

private:
    HistoryStore() = default;

    QJsonObject loadIndexLocked(const QString &dir) const;
    bool saveIndexLocked(const QString &dir, const QJsonObject &index) const;
    QJsonObject writeBaseLocked(const QString &dir, const QString &parentId,
                                const QString &content, const QJsonObject &index);
    QJsonObject writePatchLocked(const QString &dir, const QString &parentId,
                                 const QString &parentContent, const QString &content,
                                 const QJsonObject &index);
    void writeManifestLocked(const QString &dir, const QJsonObject &manifest) const;
    QString writeBlobLocked(const QString &dir, const QByteArray &data) const;
    QByteArray readBlobLocked(const QString &dir, const QString &sha, bool *ok) const;
    void pruneLocked(const QString &dir, QJsonObject &index) const;
    void collectGarbageLocked(const QString &dir, const QJsonObject &index) const;
    QString rebuildLocked(const QString &dir, const QJsonObject &index,
                          const QString &versionId, bool *ok) const;

    mutable QMutex m_mutex;
};

#endif // HISTORYSTORE_H
