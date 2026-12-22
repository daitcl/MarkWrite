#include "CloudSync.h"

#include "HistoryStore.h"

#include <QDateTime>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QMutex>
#include <QMutexLocker>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSet>
#include <QSettings>
#include <QTimer>
#include <QUrl>
#include <QVector>
#include <QtConcurrent>

#include <algorithm>

#ifdef Q_OS_WIN
#include <windows.h>
#include <wincrypt.h>
#endif

namespace {

const char *kCloudPrefix = "cloud/";

// Serialize WebDAV index updates: two saves finishing out of order must not
// overwrite a newer remote index with an older snapshot.
QMutex s_syncMutex;

QString protectPassword(const QString &plain)
{
#ifdef Q_OS_WIN
    if (plain.isEmpty())
        return QString();
    QByteArray data = plain.toUtf8();
    DATA_BLOB in;
    in.pbData = reinterpret_cast<BYTE *>(data.data());
    in.cbData = static_cast<DWORD>(data.size());
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"MarkWrite cloud password", nullptr, nullptr, nullptr,
                          CRYPTPROTECT_UI_FORBIDDEN, &out))
        return QString();
    const QByteArray encrypted(reinterpret_cast<const char *>(out.pbData),
                               static_cast<int>(out.cbData));
    LocalFree(out.pbData);
    return QStringLiteral("dpapi:") + QString::fromLatin1(encrypted.toBase64());
#else
    Q_UNUSED(plain);
    return QString();
#endif
}

QString unprotectPassword(const QString &stored)
{
#ifdef Q_OS_WIN
    if (!stored.startsWith(QStringLiteral("dpapi:")))
        return stored; // tolerate old plaintext settings
    const QByteArray encrypted =
        QByteArray::fromBase64(stored.mid(6).toLatin1());
    if (encrypted.isEmpty())
        return QString();
    DATA_BLOB in;
    in.pbData = const_cast<BYTE *>(reinterpret_cast<const BYTE *>(encrypted.constData()));
    in.cbData = static_cast<DWORD>(encrypted.size());
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, nullptr, nullptr, nullptr,
                            CRYPTPROTECT_UI_FORBIDDEN, &out))
        return QString();
    const QByteArray plain(reinterpret_cast<const char *>(out.pbData),
                           static_cast<int>(out.cbData));
    LocalFree(out.pbData);
    return QString::fromUtf8(plain);
#else
    return stored;
#endif
}

QString normalizedBase(const QString &url)
{
    QString result = url.trimmed();
    while (result.endsWith(QLatin1Char('/')))
        result.chop(1);
    return result;
}

bool validateBaseUrl(const QString &url, QString *error)
{
    const QUrl parsed(url);
    if (!parsed.isValid() || parsed.scheme().isEmpty() || parsed.host().isEmpty()) {
        if (error)
            *error = QStringLiteral("WebDAV 地址无效");
        return false;
    }
    if (parsed.scheme() != QStringLiteral("https")
        && parsed.host() != QStringLiteral("localhost")
        && parsed.host() != QStringLiteral("127.0.0.1")) {
        if (error)
            *error = QStringLiteral("云同步要求 HTTPS；只有本机测试允许 HTTP");
        return false;
    }
    return true;
}

bool isSafeToken(const QString &token)
{
    if (token.isEmpty() || token.size() > 100)
        return false;
    for (const QChar c : token) {
        if (!c.isLetterOrNumber() && c != QLatin1Char('-') && c != QLatin1Char('_'))
            return false;
    }
    return true;
}

bool isSha256Hex(const QString &value)
{
    if (value.size() != 64)
        return false;
    for (const QChar c : value) {
        if (!((c >= QLatin1Char('0') && c <= QLatin1Char('9'))
              || (c >= QLatin1Char('a') && c <= QLatin1Char('f'))))
            return false;
    }
    return true;
}

bool validateHistoryIndex(const QJsonObject &index, const QString &expectedDocId,
                          QString *error)
{
    if (index.value(QStringLiteral("format")).toString()
        != QStringLiteral("markwrite-history-1")) {
        if (error)
            *error = QStringLiteral("云端版本索引格式不兼容");
        return false;
    }
    const QString docId = index.value(QStringLiteral("docId")).toString();
    if (!isSafeToken(docId)
        || (!expectedDocId.isEmpty() && docId != expectedDocId)) {
        if (error)
            *error = QStringLiteral("云端版本索引的文档标识无效");
        return false;
    }
    const QJsonArray versions = index.value(QStringLiteral("versions")).toArray();
    for (const QJsonValue &value : versions) {
        if (!value.isObject()) {
            if (error)
                *error = QStringLiteral("云端版本索引包含无效条目");
            return false;
        }
        const QJsonObject item = value.toObject();
        if (!isSafeToken(item.value(QStringLiteral("id")).toString())) {
            if (error)
                *error = QStringLiteral("云端版本 ID 无效");
            return false;
        }
        const QString kind = item.value(QStringLiteral("kind")).toString();
        if (kind != QStringLiteral("base") && kind != QStringLiteral("patch")) {
            if (error)
                *error = QStringLiteral("云端版本类型无效");
            return false;
        }
        if (!isSha256Hex(item.value(QStringLiteral("contentSha")).toString())
            || item.value(QStringLiteral("size")).toDouble() < 0) {
            if (error)
                *error = QStringLiteral("云端版本校验字段无效");
            return false;
        }
        const QString parent = item.value(QStringLiteral("parent")).toString();
        const QString base = item.value(QStringLiteral("base")).toString();
        if ((!parent.isEmpty() && !isSafeToken(parent))
            || (!base.isEmpty() && !isSafeToken(base))) {
            if (error)
                *error = QStringLiteral("云端版本链字段无效");
            return false;
        }
        const QString patch = item.value(QStringLiteral("patch")).toString();
        if ((kind == QStringLiteral("patch") && !isSha256Hex(patch))
            || (kind == QStringLiteral("base") && !patch.isEmpty())) {
            if (error)
                *error = QStringLiteral("云端版本 patch 字段无效");
            return false;
        }
        for (const QJsonValue &chunkValue :
             item.value(QStringLiteral("chunks")).toArray()) {
            const QJsonObject chunk = chunkValue.toObject();
            if (!isSha256Hex(chunk.value(QStringLiteral("sha")).toString())
                || chunk.value(QStringLiteral("size")).toDouble() < 0) {
                if (error)
                    *error = QStringLiteral("云端内容块字段无效");
                return false;
            }
        }
    }
    return true;
}

QJsonObject mergeIndexObjects(const QJsonObject &local, const QJsonObject &remote)
{
    QJsonArray versions = local.value(QStringLiteral("versions")).toArray();
    QSet<QString> ids;
    for (const QJsonValue &value : versions)
        ids.insert(value.toObject().value(QStringLiteral("id")).toString());

    for (const QJsonValue &value : remote.value(QStringLiteral("versions")).toArray()) {
        const QJsonObject item = value.toObject();
        const QString id = item.value(QStringLiteral("id")).toString();
        if (id.isEmpty() || ids.contains(id))
            continue;
        versions.append(item);
        ids.insert(id);
    }

    // ISO-8601 UTC strings sort lexicographically. QJsonArray's iterators are
    // proxy references, so sort copies and rebuild the array.
    QVector<QJsonValue> sorted;
    sorted.reserve(versions.size());
    for (const QJsonValue &value : versions)
        sorted.append(value);
    std::sort(sorted.begin(), sorted.end(), [](const QJsonValue &a, const QJsonValue &b) {
        return a.toObject().value(QStringLiteral("created")).toString()
               < b.toObject().value(QStringLiteral("created")).toString();
    });
    QJsonArray sortedArray;
    for (const QJsonValue &value : sorted)
        sortedArray.append(value);

    QJsonObject result = local;
    result.insert(QStringLiteral("versions"), sortedArray);
    result.remove(QStringLiteral("path"));
    return result;
}

class DavClient
{
public:
    explicit DavClient(const CloudSync::Config &config)
        : m_config(config)
        , m_manager(new QNetworkAccessManager)
    {
        m_base = QUrl(normalizedBase(config.baseUrl));
        if (!config.username.isEmpty()) {
            const QByteArray credentials =
                config.username.toUtf8() + QByteArrayLiteral(":") + config.password.toUtf8();
            m_auth = QByteArrayLiteral("Basic ") + credentials.toBase64();
        }
    }

    ~DavClient() { delete m_manager; }

    bool ensureCollection(const QString &relative, QString *error)
    {
        const QStringList segments = relative.split(QLatin1Char('/'), Qt::SkipEmptyParts);
        QString path;
        for (const QString &segment : segments) {
            path += QLatin1Char('/') + segment;
            int status = 0;
            QString requestError;
            if (!request(QByteArrayLiteral("MKCOL"), path, {}, nullptr, &status,
                         &requestError)) {
                // Some servers answer 405 for an existing collection.
                if (status != 405) {
                    if (error)
                        *error = requestError;
                    return false;
                }
            } else if (status != 200 && status != 201 && status != 405 && status != 204) {
                if (error)
                    *error = QStringLiteral("创建云端目录失败（HTTP %1）").arg(status);
                return false;
            }
        }
        return true;
    }

    bool propfind(QString *error)
    {
        int status = 0;
        QString requestError;
        const QByteArray body =
            QByteArrayLiteral("<?xml version=\"1.0\"?><d:propfind xmlns:d=\"DAV:\">"
                              "<d:prop><d:resourcetype/></d:prop></d:propfind>");
        if (!request(QByteArrayLiteral("PROPFIND"), QString(), body, nullptr, &status,
                     &requestError)) {
            if (error)
                *error = requestError;
            return false;
        }
        if (status != 200 && status != 207) {
            if (error)
                *error = QStringLiteral("WebDAV 返回 HTTP %1").arg(status);
            return false;
        }
        return true;
    }

    bool exists(const QString &relative, bool *found, QString *error)
    {
        int status = 0;
        QString requestError;
        if (!request(QByteArrayLiteral("HEAD"), relative, {}, nullptr, &status,
                     &requestError)) {
            if (status == 404) {
                *found = false;
                return true;
            }
            if (error)
                *error = requestError;
            return false;
        }
        if (status == 404 || status == 410) {
            *found = false;
            return true;
        }
        if (status >= 200 && status < 300) {
            *found = true;
            return true;
        }
        if (error)
            *error = QStringLiteral("查询云端文件失败（HTTP %1）").arg(status);
        return false;
    }

    bool put(const QString &relative, const QByteArray &data, QString *error)
    {
        int status = 0;
        QString requestError;
        if (!request(QByteArrayLiteral("PUT"), relative, data, nullptr, &status,
                     &requestError)) {
            if (error)
                *error = requestError;
            return false;
        }
        if (status < 200 || status >= 300) {
            if (error)
                *error = QStringLiteral("上传失败（HTTP %1）").arg(status);
            return false;
        }
        return true;
    }

    bool get(const QString &relative, QByteArray *data, bool *missing, QString *error)
    {
        if (missing)
            *missing = false;
        int status = 0;
        QString requestError;
        if (!request(QByteArrayLiteral("GET"), relative, {}, data, &status,
                     &requestError)) {
            if (status == 404) {
                if (missing)
                    *missing = true;
                return true;
            }
            if (error)
                *error = requestError;
            return false;
        }
        if (status == 404 || status == 410) {
            if (missing)
                *missing = true;
            return true;
        }
        if (status < 200 || status >= 300) {
            if (error)
                *error = QStringLiteral("下载失败（HTTP %1）").arg(status);
            return false;
        }
        return true;
    }

private:
    bool request(const QByteArray &verb, const QString &relative,
                 const QByteArray &body, QByteArray *data, int *status,
                 QString *error, int timeoutMs = 25000)
    {
        if (!m_base.isValid() || m_base.scheme().isEmpty()) {
            if (error)
                *error = QStringLiteral("云端地址无效");
            return false;
        }

        QUrl url = m_base;
        QString path = url.path();
        if (!path.endsWith(QLatin1Char('/')))
            path += QLatin1Char('/');
        url.setPath(path + relative);

        QNetworkRequest request(url);
        request.setTransferTimeout(timeoutMs);
        request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("MarkWrite/0.4"));
        if (!m_auth.isEmpty())
            request.setRawHeader("Authorization", m_auth);
        if (verb == QByteArrayLiteral("PROPFIND")) {
            request.setRawHeader("Depth", "0");
            request.setHeader(QNetworkRequest::ContentTypeHeader,
                              QStringLiteral("application/xml; charset=utf-8"));
        } else if (verb == QByteArrayLiteral("PUT")) {
            request.setHeader(QNetworkRequest::ContentTypeHeader,
                              QStringLiteral("application/octet-stream"));
        }

        QNetworkReply *reply = nullptr;
        if (verb == QByteArrayLiteral("GET"))
            reply = m_manager->get(request);
        else if (verb == QByteArrayLiteral("HEAD"))
            reply = m_manager->head(request);
        else if (verb == QByteArrayLiteral("PUT"))
            reply = m_manager->put(request, body);
        else
            reply = m_manager->sendCustomRequest(request, verb, body);

        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
            reply->abort();
            loop.quit();
        });
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        timer.start(timeoutMs);
        loop.exec();

        const int httpStatus =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status)
            *status = httpStatus;
        if (data)
            *data = reply->readAll();
        const QString replyError = reply->errorString();
        const bool timedOut = !timer.isActive();
        reply->deleteLater();

        if (httpStatus == 0) {
            if (error)
                *error = timedOut ? QStringLiteral("云端请求超时") : replyError;
            return false;
        }
        if (httpStatus == 401 || httpStatus == 403) {
            if (error)
                *error = QStringLiteral("云端认证失败（HTTP %1）").arg(httpStatus);
            return false;
        }
        return true;
    }

    CloudSync::Config m_config;
    QNetworkAccessManager *m_manager = nullptr;
    QUrl m_base;
    QByteArray m_auth;
};

QJsonObject readRemoteIndex(DavClient &client, const QString &docId,
                            bool *found, QString *error)
{
    QByteArray data;
    bool missing = false;
    if (!client.get(docId + QStringLiteral("/index.json"), &data, &missing, error))
        return {};
    if (found)
        *found = !missing;
    if (missing)
        return {};
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
        if (error)
            *error = QStringLiteral("云端版本索引损坏");
        return {};
    }
    return document.object();
}

QJsonObject localIndexForUpload(const QString &filePath)
{
    QJsonObject index = HistoryStore::instance().rawIndex(filePath);
    index.remove(QStringLiteral("path"));
    return index;
}

bool uploadDocument(const CloudSync::Config &config, const QString &filePath,
                    QString *error)
{
    if (error)
        error->clear();
    if (!validateBaseUrl(config.baseUrl, error))
        return false;
    QJsonObject local = localIndexForUpload(filePath);
    if (local.value(QStringLiteral("_corrupt")).toBool()) {
        if (error)
            *error = QStringLiteral("本地版本索引损坏");
        return false;
    }
    const QString docId = HistoryStore::instance().documentId(filePath);
    local.insert(QStringLiteral("docId"), docId); // stable even if the index is old
    if (!validateHistoryIndex(local, docId, error))
        return false;
    if (local.value(QStringLiteral("versions")).toArray().isEmpty())
        return true;

    DavClient client(config);
    if (!client.ensureCollection(docId, error)
        || !client.ensureCollection(docId + QStringLiteral("/blobs"), error)
        || !client.ensureCollection(docId + QStringLiteral("/versions"), error))
        return false;

    bool remoteFound = false;
    QString remoteError;
    QJsonObject remote = readRemoteIndex(client, docId, &remoteFound, &remoteError);
    if (!remoteError.isEmpty())
        return false;
    if (remoteFound && !validateHistoryIndex(remote, docId, error))
        return false;

    QJsonObject merged = mergeIndexObjects(local, remote);

    const HistoryStore &store = HistoryStore::instance();
    for (const QJsonValue &value : local.value(QStringLiteral("versions")).toArray()) {
        const QJsonObject version = value.toObject();
        const QString id = version.value(QStringLiteral("id")).toString();
        QStringList blobs;
        const QString patch = version.value(QStringLiteral("patch")).toString();
        if (!patch.isEmpty())
            blobs.append(patch);
        for (const QJsonValue &chunk : version.value(QStringLiteral("chunks")).toArray())
            blobs.append(chunk.toObject().value(QStringLiteral("sha")).toString());

        for (const QString &sha : blobs) {
            if (sha.isEmpty())
                continue;
            const QString remotePath = docId + QStringLiteral("/blobs/") + sha;
            bool exists = false;
            if (!client.exists(remotePath, &exists, error))
                return false;
            if (exists)
                continue;
            const QByteArray compressed = store.rawBlob(filePath, sha);
            if (compressed.isEmpty()) {
                if (error)
                    *error = QStringLiteral("本地版本块缺失：%1").arg(sha.left(12));
                return false;
            }
            if (!client.put(remotePath, compressed, error))
                return false;
        }

        QJsonObject manifest = store.rawVersion(filePath, id);
        if (manifest.isEmpty())
            manifest = version;
        const QByteArray bytes = QJsonDocument(manifest).toJson(QJsonDocument::Compact);
        if (!client.put(docId + QStringLiteral("/versions/") + id
                            + QStringLiteral(".json"), bytes, error))
            return false;
    }

    if (!client.put(docId + QStringLiteral("/index.json"),
                    QJsonDocument(merged).toJson(QJsonDocument::Compact), error))
        return false;
    return true;
}

bool pullDocument(const CloudSync::Config &config, const QString &filePath,
                  QString *error)
{
    if (error)
        error->clear();
    if (!validateBaseUrl(config.baseUrl, error))
        return false;
    HistoryStore &store = HistoryStore::instance();
    const QString localDocId = store.documentId(filePath);
    DavClient client(config);

    bool found = false;
    QString readError;
    QJsonObject remote = readRemoteIndex(client, localDocId, &found, &readError);
    if (!readError.isEmpty())
        return false;
    if (!found || remote.value(QStringLiteral("versions")).toArray().isEmpty())
        return true;
    if (!validateHistoryIndex(remote, localDocId, error))
        return false;

    QSet<QString> needed;
    for (const QJsonValue &value : remote.value(QStringLiteral("versions")).toArray()) {
        const QJsonObject version = value.toObject();
        const QString patch = version.value(QStringLiteral("patch")).toString();
        if (!patch.isEmpty())
            needed.insert(patch);
        for (const QJsonValue &chunk : version.value(QStringLiteral("chunks")).toArray())
            needed.insert(chunk.toObject().value(QStringLiteral("sha")).toString());
    }

    for (const QString &sha : needed) {
        if (sha.isEmpty())
            continue;
        if (!store.rawBlob(filePath, sha).isEmpty())
            continue;
        QByteArray compressed;
        bool missing = false;
        if (!client.get(localDocId + QStringLiteral("/blobs/") + sha, &compressed,
                        &missing, error))
            return false;
        if (missing || compressed.isEmpty()) {
            if (error)
                *error = QStringLiteral("云端版本块缺失：%1").arg(sha.left(12));
            return false;
        }
        if (!store.importBlob(filePath, sha, compressed, error))
            return false;
    }

    // mergeRemoteIndex returns "changed", not "success". A no-op merge is a
    // successful pull; only a non-empty error means failure.
    const bool merged = store.mergeRemoteIndex(filePath, remote, error);
    Q_UNUSED(merged);
    return !error || error->isEmpty();
}

} // namespace

CloudSync::CloudSync(QObject *parent)
    : QObject(parent)
{
    m_config = loadConfig();
}

CloudSync *CloudSync::instance()
{
    static CloudSync sync;
    return &sync;
}

CloudSync::Config CloudSync::loadConfig()
{
    QSettings settings;
    Config config;
    config.enabled = settings.value(kCloudPrefix + QStringLiteral("enabled"), false).toBool();
    config.baseUrl = settings.value(kCloudPrefix + QStringLiteral("baseUrl")).toString();
    config.username = settings.value(kCloudPrefix + QStringLiteral("username")).toString();
    config.password =
        unprotectPassword(settings.value(kCloudPrefix + QStringLiteral("password")).toString());
    return config;
}

void CloudSync::applyConfig(const Config &config)
{
    m_config = config;
    QSettings settings;
    settings.setValue(kCloudPrefix + QStringLiteral("enabled"), config.enabled);
    settings.setValue(kCloudPrefix + QStringLiteral("baseUrl"), config.baseUrl);
    settings.setValue(kCloudPrefix + QStringLiteral("username"), config.username);
    settings.setValue(kCloudPrefix + QStringLiteral("password"), protectPassword(config.password));
    settings.sync();
}

void CloudSync::scheduleUpload(const QString &filePath)
{
    if (!m_config.enabled || m_config.baseUrl.trimmed().isEmpty())
        return;
    const Config config = m_config;
    auto future = QtConcurrent::run([config, filePath]() {
        QMutexLocker locker(&s_syncMutex);
        QString error;
        const bool ok = uploadDocument(config, filePath, &error);
        QMetaObject::invokeMethod(
            CloudSync::instance(),
            [path = filePath, ok, error]() {
                emit CloudSync::instance()->syncFinished(
                    path, ok, ok ? QStringLiteral("云端版本已更新") : error);
            },
            Qt::QueuedConnection);
    });
    Q_UNUSED(future);
}

void CloudSync::syncNow(const QString &filePath)
{
    if (!m_config.enabled) {
        emit syncFinished(filePath, false, QStringLiteral("尚未启用云同步"));
        return;
    }
    if (m_config.baseUrl.trimmed().isEmpty()) {
        emit syncFinished(filePath, false,
                          QStringLiteral("请先在偏好设置填写 WebDAV 地址"));
        return;
    }
    const Config config = m_config;
    auto future = QtConcurrent::run([config, filePath]() {
        QMutexLocker locker(&s_syncMutex);
        QString error;
        bool ok = pullDocument(config, filePath, &error);
        if (ok)
            ok = uploadDocument(config, filePath, &error);
        QMetaObject::invokeMethod(
            CloudSync::instance(),
            [path = filePath, ok, error]() {
                emit CloudSync::instance()->syncFinished(
                    path, ok, ok ? QStringLiteral("云端同步完成") : error);
            },
            Qt::QueuedConnection);
    });
    Q_UNUSED(future);
}

bool CloudSync::testConnection(const Config &config, QString *error)
{
    if (!validateBaseUrl(config.baseUrl, error))
        return false;
    DavClient client(config);
    return client.propfind(error);
}
