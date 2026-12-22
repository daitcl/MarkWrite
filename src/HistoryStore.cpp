#include "HistoryStore.h"

#include "HistoryDelta.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QMutexLocker>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>

#include <array>
#include <algorithm>
#include <QHash>

namespace {

constexpr int kMaxLocalVersions = 50;
constexpr int kBaseEveryVersions = 20;

QString rootHistoryDir()
{
    QString root = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    if (root.isEmpty())
        root = QDir::homePath() + QStringLiteral("/.markwrite");
    return root + QStringLiteral("/history");
}

QString pathHash(const QString &filePath)
{
    const QString canonical = QFileInfo(filePath).absoluteFilePath();
    return QString::fromLatin1(
        QCryptographicHash::hash(canonical.toUtf8(), QCryptographicHash::Sha1)
            .toHex()
            .left(16));
}

bool writeFileAtomic(const QString &path, const QByteArray &data)
{
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly))
        return false;
    if (file.write(data) != data.size())
        return false;
    return file.commit();
}

QByteArray versionToJson(const HistoryVersion &version)
{
    QJsonObject object;
    object.insert(QStringLiteral("format"), QStringLiteral("markwrite-version-1"));
    object.insert(QStringLiteral("id"), version.id);
    object.insert(QStringLiteral("parent"), version.parentId);
    object.insert(QStringLiteral("base"), version.baseId);
    object.insert(QStringLiteral("kind"), version.kind);
    object.insert(QStringLiteral("created"),
                  version.createdAt.toUTC().toString(Qt::ISODateWithMs));
    object.insert(QStringLiteral("contentSha"), version.contentSha);
    object.insert(QStringLiteral("size"), version.size);
    if (!version.patchSha.isEmpty())
        object.insert(QStringLiteral("patch"), version.patchSha);
    if (!version.chunks.isEmpty()) {
        QJsonArray chunks;
        for (const auto &chunk : version.chunks) {
            QJsonObject item;
            item.insert(QStringLiteral("sha"), chunk.first);
            item.insert(QStringLiteral("size"), chunk.second);
            chunks.append(item);
        }
        object.insert(QStringLiteral("chunks"), chunks);
    }
    return QJsonDocument(object).toJson(QJsonDocument::Compact);
}

HistoryVersion versionFromJson(const QJsonObject &object)
{
    HistoryVersion version;
    version.id = object.value(QStringLiteral("id")).toString();
    version.parentId = object.value(QStringLiteral("parent")).toString();
    version.baseId = object.value(QStringLiteral("base")).toString();
    version.kind = object.value(QStringLiteral("kind")).toString();
    version.createdAt = QDateTime::fromString(
        object.value(QStringLiteral("created")).toString(), Qt::ISODateWithMs);
    version.contentSha = object.value(QStringLiteral("contentSha")).toString();
    version.size = static_cast<qint64>(object.value(QStringLiteral("size")).toDouble());
    version.patchSha = object.value(QStringLiteral("patch")).toString();
    for (const QJsonValue &value : object.value(QStringLiteral("chunks")).toArray()) {
        const QJsonObject item = value.toObject();
        version.chunks.append(
            qMakePair(item.value(QStringLiteral("sha")).toString(),
                      static_cast<qint64>(item.value(QStringLiteral("size")).toDouble())));
    }
    return version;
}

QJsonArray versionsJson(const QJsonObject &index)
{
    return index.value(QStringLiteral("versions")).toArray();
}

QVector<QByteArray> contentDefinedChunks(const QByteArray &data)
{
    // Small gear-hash CDC: average 4 KiB, min 2 KiB, max 8 KiB. The table is
    // deterministic so the same input produces the same chunks on every device.
    static const std::array<quint64, 256> gear = [] {
        std::array<quint64, 256> table{};
        quint64 state = 0x9E3779B97F4A7C15ULL;
        for (int i = 0; i < 256; ++i) {
            state += 0x9E3779B97F4A7C15ULL;
            quint64 z = state;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            table[static_cast<size_t>(i)] = z ^ (z >> 31);
        }
        return table;
    }();

    QVector<QByteArray> chunks;
    if (data.isEmpty())
        return chunks;

    const int minSize = 2048;
    const int maxSize = 8192;
    const quint64 mask = 0xFFF;
    int start = 0;
    quint64 hash = 0;
    for (int i = 0; i < data.size(); ++i) {
        hash = (hash << 1) + gear.at(static_cast<unsigned char>(data.at(i)));
        const int length = i - start + 1;
        if (length >= maxSize || (length >= minSize && (hash & mask) == 0)) {
            chunks.append(data.mid(start, length));
            start = i + 1;
            hash = 0;
        }
    }
    if (start < data.size())
        chunks.append(data.mid(start));
    return chunks;
}

QString newVersionId(const QByteArray &content, const QJsonArray &existing)
{
    const QDateTime now = QDateTime::currentDateTimeUtc();
    const QString base = now.toString(QStringLiteral("yyyyMMdd-HHmmss-mmm"));
    const QString suffix = HistoryDelta::sha256Hex(content).left(8);
    QString id = base + QLatin1Char('-') + suffix;
    int counter = 1;
    QSet<QString> ids;
    for (const QJsonValue &value : existing)
        ids.insert(value.toObject().value(QStringLiteral("id")).toString());
    while (ids.contains(id))
        id = base + QLatin1Char('-') + QString::number(counter++);
    return id;
}

} // namespace

HistoryStore &HistoryStore::instance()
{
    static HistoryStore store;
    return store;
}

QString HistoryStore::documentId(const QString &filePath) const
{
    return pathHash(filePath);
}

QString HistoryStore::directoryFor(const QString &filePath) const
{
    return rootHistoryDir() + QLatin1Char('/') + pathHash(filePath);
}

QString HistoryStore::indexFilePath(const QString &filePath) const
{
    return directoryFor(filePath) + QStringLiteral("/index.json");
}

QString HistoryStore::versionFilePath(const QString &filePath, const QString &versionId) const
{
    return directoryFor(filePath) + QStringLiteral("/versions/") + versionId
           + QStringLiteral(".json");
}

QString HistoryStore::blobFilePath(const QString &filePath, const QString &sha) const
{
    return directoryFor(filePath) + QStringLiteral("/blobs/") + sha;
}

QJsonObject HistoryStore::loadIndexLocked(const QString &dir) const
{
    const QString path = dir + QStringLiteral("/index.json");
    QFile file(path);
    if (file.exists()) {
        if (file.open(QIODevice::ReadOnly)) {
            QJsonParseError error;
            const QJsonDocument document =
                QJsonDocument::fromJson(file.readAll(), &error);
            if (error.error == QJsonParseError::NoError && document.isObject()) {
                const QJsonObject object = document.object();
                if (object.value(QStringLiteral("format")).toString()
                    == QStringLiteral("markwrite-history-1"))
                    return object;
            }
        }
        // Do not silently replace an unreadable index with an empty one: the
        // snapshot caller would then garbage-collect every old blob.
        QJsonObject corrupt;
        corrupt.insert(QStringLiteral("_corrupt"), true);
        return corrupt;
    }

    QJsonObject index;
    index.insert(QStringLiteral("format"), QStringLiteral("markwrite-history-1"));
    index.insert(QStringLiteral("docId"), QFileInfo(dir).fileName());
    index.insert(QStringLiteral("created"),
                 QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    index.insert(QStringLiteral("versions"), QJsonArray());
    return index;
}

bool HistoryStore::saveIndexLocked(const QString &dir, const QJsonObject &index) const
{
    return writeFileAtomic(dir + QStringLiteral("/index.json"),
                           QJsonDocument(index).toJson(QJsonDocument::Compact));
}

QString HistoryStore::writeBlobLocked(const QString &dir, const QByteArray &data) const
{
    const QString sha = HistoryDelta::sha256Hex(data);
    const QString path = dir + QStringLiteral("/blobs/") + sha;
    if (QFileInfo::exists(path)) {
        // A previous crash or external tampering may have left a bad blob.
        // Reuse only when the decompressed bytes still match the name.
        QFile existing(path);
        if (existing.open(QIODevice::ReadOnly)) {
            const QByteArray decoded = qUncompress(existing.readAll());
            existing.close();
            if (HistoryDelta::sha256Hex(decoded) == sha)
                return sha;
        }
        QFile::remove(path);
    }

    const QByteArray compressed = qCompress(data, 9);
    if (!writeFileAtomic(path, compressed))
        return QString();
    return sha;
}

QByteArray HistoryStore::readBlobLocked(const QString &dir, const QString &sha, bool *ok) const
{
    if (ok)
        *ok = false;
    QFile file(dir + QStringLiteral("/blobs/") + sha);
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    const QByteArray compressed = file.readAll();
    const QByteArray data = qUncompress(compressed);
    if (HistoryDelta::sha256Hex(data) != sha)
        return QByteArray();
    if (ok)
        *ok = true;
    return data;
}

void HistoryStore::writeManifestLocked(const QString &dir, const QJsonObject &manifest) const
{
    const QString id = manifest.value(QStringLiteral("id")).toString();
    if (id.isEmpty())
        return;
    writeFileAtomic(dir + QStringLiteral("/versions/") + id + QStringLiteral(".json"),
                    QJsonDocument(manifest).toJson(QJsonDocument::Compact));
}

QJsonObject HistoryStore::writeBaseLocked(const QString &dir, const QString &parentId,
                                          const QString &content,
                                          const QJsonObject &index)
{
    const QByteArray bytes = content.toUtf8();
    HistoryVersion version;
    version.id = newVersionId(bytes, versionsJson(index));
    version.parentId = parentId;
    version.baseId = version.id;
    version.kind = QStringLiteral("base");
    version.createdAt = QDateTime::currentDateTimeUtc();
    version.contentSha = HistoryDelta::sha256Hex(bytes);
    version.size = bytes.size();

    for (const QByteArray &chunk : contentDefinedChunks(bytes)) {
        const QString sha = writeBlobLocked(dir, chunk);
        if (sha.isEmpty())
            return {};
        version.chunks.append(qMakePair(sha, static_cast<qint64>(chunk.size())));
    }

    const QJsonObject manifest =
        QJsonDocument::fromJson(versionToJson(version)).object();
    writeManifestLocked(dir, manifest);
    return manifest;
}

QJsonObject HistoryStore::writePatchLocked(const QString &dir, const QString &parentId,
                                           const QString &parentContent,
                                           const QString &content,
                                           const QJsonObject &index)
{
    const QByteArray patch = HistoryDelta::makePatch(parentContent, content);
    if (patch.isEmpty())
        return {};
    const QString patchSha = writeBlobLocked(dir, patch);
    if (patchSha.isEmpty())
        return {};

    const QByteArray bytes = content.toUtf8();
    HistoryVersion version;
    version.id = newVersionId(bytes, versionsJson(index));
    version.parentId = parentId;
    version.kind = QStringLiteral("patch");
    version.createdAt = QDateTime::currentDateTimeUtc();
    version.contentSha = HistoryDelta::sha256Hex(bytes);
    version.size = bytes.size();
    version.patchSha = patchSha;

    // The base pointer is inherited from the parent; it lets us find the
    // nearest full snapshot without walking the entire chain.
    QJsonArray versions = versionsJson(index);
    for (const QJsonValue &value : versions) {
        const QJsonObject item = value.toObject();
        if (item.value(QStringLiteral("id")).toString() == parentId) {
            const QString parentBase = item.value(QStringLiteral("base")).toString();
            version.baseId = parentBase.isEmpty() ? parentId : parentBase;
            if (item.value(QStringLiteral("kind")).toString() == QStringLiteral("base"))
                version.baseId = parentId;
            break;
        }
    }
    if (version.baseId.isEmpty())
        version.baseId = parentId;

    const QJsonObject manifest =
        QJsonDocument::fromJson(versionToJson(version)).object();
    writeManifestLocked(dir, manifest);
    return manifest;
}

void HistoryStore::pruneLocked(const QString &dir, QJsonObject &index) const
{
    QJsonArray versions = versionsJson(index);
    if (versions.size() <= kMaxLocalVersions)
        return;

    const int cutoff = versions.size() - kMaxLocalVersions;
    // Keep at least kMaxLocalVersions entries. The new oldest version must be
    // a baseline, so pick the newest baseline at or before the cutoff. Choosing
    // one after the cutoff would discard many more versions than necessary.
    int firstBase = -1;
    for (int i = cutoff; i >= 0; --i) {
        if (versions.at(i).toObject().value(QStringLiteral("kind")).toString()
            == QStringLiteral("base")) {
            firstBase = i;
            break;
        }
    }
    if (firstBase <= 0)
        return; // never break a patch chain just to satisfy the count

    QStringList removed;
    for (int i = 0; i < firstBase; ++i)
        removed.append(versions.at(i).toObject().value(QStringLiteral("id")).toString());

    QJsonArray kept;
    for (int i = firstBase; i < versions.size(); ++i)
        kept.append(versions.at(i));
    index.insert(QStringLiteral("versions"), kept);

    for (const QString &id : removed)
        QFile::remove(dir + QStringLiteral("/versions/") + id + QStringLiteral(".json"));
}

void HistoryStore::collectGarbageLocked(const QString &dir, const QJsonObject &index) const
{
    QSet<QString> referenced;
    for (const QJsonValue &value : versionsJson(index)) {
        const QJsonObject item = value.toObject();
        const QString patch = item.value(QStringLiteral("patch")).toString();
        if (!patch.isEmpty())
            referenced.insert(patch);
        for (const QJsonValue &chunk : item.value(QStringLiteral("chunks")).toArray())
            referenced.insert(chunk.toObject().value(QStringLiteral("sha")).toString());
    }

    QDir blobDir(dir + QStringLiteral("/blobs"));
    if (!blobDir.exists())
        return;
    for (const QFileInfo &info : blobDir.entryInfoList(QDir::Files)) {
        if (!referenced.contains(info.fileName()))
            QFile::remove(info.absoluteFilePath());
    }
}

QString HistoryStore::rebuildLocked(const QString &dir, const QJsonObject &index,
                                    const QString &versionId, bool *ok) const
{
    if (ok)
        *ok = false;

    QHash<QString, int> byId;
    const QJsonArray versions = versionsJson(index);
    for (int i = 0; i < versions.size(); ++i)
        byId.insert(versions.at(i).toObject().value(QStringLiteral("id")).toString(), i);

    int target = byId.value(versionId, -1);
    if (target < 0)
        return QString();

    QVector<int> chain;
    int cursor = target;
    for (int guard = 0; guard <= versions.size(); ++guard) {
        chain.append(cursor);
        const QJsonObject item = versions.at(cursor).toObject();
        if (item.value(QStringLiteral("kind")).toString() == QStringLiteral("base"))
            break;
        const QString parent = item.value(QStringLiteral("parent")).toString();
        cursor = byId.value(parent, -1);
        if (cursor < 0)
            return QString();
    }
    if (chain.isEmpty())
        return QString();

    QString content;
    bool haveBase = false;
    for (int i = chain.size() - 1; i >= 0; --i) {
        const QJsonObject item = versions.at(chain.at(i)).toObject();
        if (item.value(QStringLiteral("kind")).toString() == QStringLiteral("base")) {
            QByteArray bytes;
            for (const QJsonValue &chunkValue :
                 item.value(QStringLiteral("chunks")).toArray()) {
                const QString sha =
                    chunkValue.toObject().value(QStringLiteral("sha")).toString();
                bool blobOk = false;
                const QByteArray chunk = readBlobLocked(dir, sha, &blobOk);
                if (!blobOk)
                    return QString();
                bytes.append(chunk);
            }
            if (HistoryDelta::sha256Hex(bytes)
                != item.value(QStringLiteral("contentSha")).toString())
                return QString();
            content = QString::fromUtf8(bytes);
            haveBase = true;
        } else {
            if (!haveBase)
                return QString();
            bool patchOk = false;
            const QByteArray patch = readBlobLocked(
                dir, item.value(QStringLiteral("patch")).toString(), &patchOk);
            if (!patchOk)
                return QString();
            content = HistoryDelta::applyPatch(content, patch, &patchOk);
            if (!patchOk)
                return QString();
        }
    }

    const QJsonObject targetItem = versions.at(target).toObject();
    if (!haveBase
        || HistoryDelta::sha256Hex(content.toUtf8())
               != targetItem.value(QStringLiteral("contentSha")).toString())
        return QString();

    if (ok)
        *ok = true;
    return content;
}

void HistoryStore::snapshot(const QString &filePath, const QString &content)
{
    if (filePath.isEmpty())
        return;

    QMutexLocker locker(&m_mutex);
    const QString dir = directoryFor(filePath);
    if (!QDir().mkpath(dir + QStringLiteral("/blobs"))
        || !QDir().mkpath(dir + QStringLiteral("/versions")))
        return;

    QJsonObject index = loadIndexLocked(dir);
    if (index.value(QStringLiteral("_corrupt")).toBool())
        return;
    index.insert(QStringLiteral("docId"), documentId(filePath));
    index.insert(QStringLiteral("path"), QFileInfo(filePath).absoluteFilePath());
    QJsonArray versions = versionsJson(index);
    const QByteArray bytes = content.toUtf8();
    const QString contentSha = HistoryDelta::sha256Hex(bytes);

    if (!versions.isEmpty()) {
        const QJsonObject last = versions.last().toObject();
        if (last.value(QStringLiteral("contentSha")).toString() == contentSha)
            return; // identical to the newest version
    }

    QJsonObject manifest;
    if (versions.isEmpty()) {
        manifest = writeBaseLocked(dir, QString(), content, index);
    } else {
        const QString parentId =
            versions.last().toObject().value(QStringLiteral("id")).toString();
        bool parentOk = false;
        const QString parentContent = rebuildLocked(dir, index, parentId, &parentOk);
        const int sinceBase = [&]() {
            int count = 0;
            int cursor = versions.size() - 1;
            while (cursor >= 0) {
                const QJsonObject item = versions.at(cursor).toObject();
                if (item.value(QStringLiteral("kind")).toString() == QStringLiteral("base"))
                    break;
                ++count;
                const QString parent = item.value(QStringLiteral("parent")).toString();
                cursor = -1;
                for (int i = versions.size() - 1; i >= 0; --i) {
                    if (versions.at(i).toObject().value(QStringLiteral("id")).toString()
                        == parent) {
                        cursor = i;
                        break;
                    }
                }
            }
            return count;
        }();

        bool useBase = !parentOk || sinceBase >= kBaseEveryVersions;
        if (!useBase) {
            const QByteArray patch = HistoryDelta::makePatch(parentContent, content);
            if (patch.isEmpty()) {
                useBase = true;
            } else {
                const int fullSize = qCompress(bytes, 1).size();
                const int patchSize = qCompress(patch, 9).size();
                if (patchSize > qMax(256, static_cast<int>(fullSize * 0.4)))
                    useBase = true;
            }
        }

        manifest = useBase ? writeBaseLocked(dir, parentId, content, index)
                           : writePatchLocked(dir, parentId, parentContent, content,
                                              index);
    }

    if (manifest.value(QStringLiteral("id")).toString().isEmpty())
        return;

    versions.append(manifest);
    index.insert(QStringLiteral("versions"), versions);
    pruneLocked(dir, index);
    // Persist the new index before deleting unreferenced blobs. If the save
    // fails, the old index remains valid and the extra blobs are harmless.
    if (saveIndexLocked(dir, index))
        collectGarbageLocked(dir, index);
}

QVector<HistoryVersion> HistoryStore::versions(const QString &filePath) const
{
    QMutexLocker locker(&m_mutex);
    const QJsonObject index = loadIndexLocked(directoryFor(filePath));
    QVector<HistoryVersion> result;
    for (const QJsonValue &value : versionsJson(index))
        result.append(versionFromJson(value.toObject()));
    std::sort(result.begin(), result.end(), [](const HistoryVersion &a, const HistoryVersion &b) {
        return a.createdAt > b.createdAt;
    });
    return result;
}

QString HistoryStore::readVersion(const QString &filePath, const QString &versionId,
                                  bool *ok) const
{
    QMutexLocker locker(&m_mutex);
    return rebuildLocked(directoryFor(filePath), loadIndexLocked(directoryFor(filePath)),
                         versionId, ok);
}

QJsonObject HistoryStore::rawIndex(const QString &filePath) const
{
    QMutexLocker locker(&m_mutex);
    return loadIndexLocked(directoryFor(filePath));
}

QJsonObject HistoryStore::rawVersion(const QString &filePath, const QString &versionId) const
{
    QMutexLocker locker(&m_mutex);
    const QString dir = directoryFor(filePath);
    QFile file(dir + QStringLiteral("/versions/") + versionId + QStringLiteral(".json"));
    if (file.open(QIODevice::ReadOnly)) {
        const QJsonDocument document = QJsonDocument::fromJson(file.readAll());
        if (document.isObject())
            return document.object();
    }
    for (const QJsonValue &value : versionsJson(loadIndexLocked(dir))) {
        if (value.toObject().value(QStringLiteral("id")).toString() == versionId)
            return value.toObject();
    }
    return QJsonObject();
}

QByteArray HistoryStore::rawBlob(const QString &filePath, const QString &sha) const
{
    QMutexLocker locker(&m_mutex);
    QFile file(blobFilePath(filePath, sha));
    if (!file.open(QIODevice::ReadOnly))
        return QByteArray();
    const QByteArray compressed = file.readAll();
    // Never hand a corrupted blob to the cloud layer: a bad local block must
    // be repairable from a good remote copy, not silently uploaded.
    if (HistoryDelta::sha256Hex(qUncompress(compressed)) != sha)
        return QByteArray();
    return compressed;
}

bool HistoryStore::importBlob(const QString &filePath, const QString &sha,
                              const QByteArray &compressed, QString *error)
{
    if (error)
        error->clear();
    const QByteArray data = qUncompress(compressed);
    if (HistoryDelta::sha256Hex(data) != sha) {
        if (error)
            *error = QStringLiteral("云端块校验失败");
        return false;
    }

    QMutexLocker locker(&m_mutex);
    const QString dir = directoryFor(filePath);
    QDir().mkpath(dir + QStringLiteral("/blobs"));
    const QString path = blobFilePath(filePath, sha);
    if (QFileInfo::exists(path)) {
        QFile existing(path);
        if (existing.open(QIODevice::ReadOnly)) {
            const QByteArray existingData = qUncompress(existing.readAll());
            existing.close();
            if (HistoryDelta::sha256Hex(existingData) == sha)
                return true;
        }
        QFile::remove(path);
    }
    if (!writeFileAtomic(path, compressed)) {
        if (error)
            *error = QStringLiteral("无法写入本地版本块");
        return false;
    }
    return true;
}

bool HistoryStore::mergeRemoteIndex(const QString &filePath, const QJsonObject &remote,
                                    QString *error)
{
    if (error)
        error->clear();
    if (remote.value(QStringLiteral("format")).toString()
        != QStringLiteral("markwrite-history-1")) {
        if (error)
            *error = QStringLiteral("云端索引格式不兼容");
        return false;
    }

    QMutexLocker locker(&m_mutex);
    const QString dir = directoryFor(filePath);
    QDir().mkpath(dir + QStringLiteral("/versions"));
    QDir().mkpath(dir + QStringLiteral("/blobs"));
    QJsonObject local = loadIndexLocked(dir);
    if (local.value(QStringLiteral("_corrupt")).toBool()) {
        if (error)
            *error = QStringLiteral("本地版本索引损坏，未覆盖本地历史");
        return false;
    }
    QJsonArray localVersions = versionsJson(local);
    QSet<QString> ids;
    for (const QJsonValue &value : localVersions)
        ids.insert(value.toObject().value(QStringLiteral("id")).toString());

    bool changed = false;
    for (const QJsonValue &value : remote.value(QStringLiteral("versions")).toArray()) {
        const QJsonObject item = value.toObject();
        const QString id = item.value(QStringLiteral("id")).toString();
        if (id.isEmpty() || ids.contains(id))
            continue;
        localVersions.append(item);
        ids.insert(id);
        changed = true;
    }

    if (changed) {
        QVector<QJsonValue> sorted;
        sorted.reserve(localVersions.size());
        for (const QJsonValue &value : localVersions)
            sorted.append(value);
        std::sort(sorted.begin(), sorted.end(),
                  [](const QJsonValue &a, const QJsonValue &b) {
            return a.toObject().value(QStringLiteral("created")).toString()
                   < b.toObject().value(QStringLiteral("created")).toString();
        });
        QJsonArray sortedArray;
        for (const QJsonValue &value : sorted)
            sortedArray.append(value);
        local.insert(QStringLiteral("versions"), sortedArray);
        pruneLocked(dir, local);
        if (saveIndexLocked(dir, local))
            collectGarbageLocked(dir, local);
    }
    return changed;
}
