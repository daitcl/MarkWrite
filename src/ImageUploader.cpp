#include "ImageUploader.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <memory>

namespace {

QString cleanProcessOutput(const QString &text)
{
    QString clean = text;
    clean.remove(QRegularExpression(QStringLiteral("\\x1B\\[[0-9;]*[A-Za-z]")));
    return clean;
}

QString urlFromPicGoOutput(const QString &text)
{
    const QString clean = cleanProcessOutput(text).trimmed();
    if (clean.isEmpty())
        return QString();

    // PicGo 的部分版本会返回 {"success":true,"result":["..."]}，而
    // picgo-cli 默认输出的是多行日志，最后一行才是 URL。两种都兼容。
    const QJsonDocument json = QJsonDocument::fromJson(clean.toUtf8());
    if (json.isObject()) {
        const QJsonObject obj = json.object();
        if (obj.value(QStringLiteral("success")).toBool()) {
            const QJsonArray result = obj.value(QStringLiteral("result")).toArray();
            for (int i = result.size() - 1; i >= 0; --i) {
                const QString url = result.at(i).toString().trimmed();
                if (url.startsWith(QStringLiteral("http://"))
                    || url.startsWith(QStringLiteral("https://"))) {
                    return url;
                }
            }
        }
    }

    QRegularExpression re(QStringLiteral("https?://[^\\s\"'<>]+"));
    QRegularExpressionMatchIterator it = re.globalMatch(clean);
    QString last;
    while (it.hasNext()) {
        QString candidate = it.next().captured(0);
        candidate.remove(QRegularExpression(QStringLiteral("[\\.,;]+$")));
        if (!candidate.isEmpty())
            last = candidate;
    }
    return last;
}

bool isExecutablePath(const QString &path)
{
    if (path.trimmed().isEmpty())
        return false;
    const QFileInfo info(path);
    return info.exists() && info.isFile();
}

QString firstExecutable(const QStringList &candidates)
{
    for (const QString &candidate : candidates) {
        if (isExecutablePath(candidate))
            return QDir::cleanPath(candidate);
    }
    return QString();
}

QString picgoConfigDirectory()
{
    return QDir::cleanPath(QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                           + QStringLiteral("/.picgo"));
}

} // namespace

ImageUploader::ImageUploader(QObject *parent)
    : QObject(parent)
    , m_network(new QNetworkAccessManager(this))
{
}

void ImageUploader::setSettings(const Settings &settings)
{
    m_settings = settings;
}

QString ImageUploader::detectPicGoCli(const QString &preferredPath)
{
    if (!preferredPath.trimmed().isEmpty()) {
        const QString preferred = preferredPath.trimmed();
        if (isExecutablePath(preferred))
            return QDir::cleanPath(preferred);
        const QString fromPath = QStandardPaths::findExecutable(preferred);
        if (!fromPath.isEmpty())
            return QDir::cleanPath(fromPath);
    }

    QStringList candidates;
    for (const QString &name : {QStringLiteral("picgo.exe"), QStringLiteral("picgo")}) {
        const QString found = QStandardPaths::findExecutable(name);
        if (!found.isEmpty())
            candidates << found;
    }

    // Typora 在 Windows 上自带一份 PicGo-Core；用户此前配置的
    // imageUploader=picgo-cli 指向的就是它。优先沿用同一份配置。
    const QString appData = qEnvironmentVariable("APPDATA");
    if (!appData.isEmpty()) {
        const QString base = appData + QStringLiteral("/Typora/picgo/");
        candidates << base + QStringLiteral("win64/picgo.exe")
                   << base + QStringLiteral("x64/picgo.exe")
                   << base + QStringLiteral("win32/picgo.exe");
    }
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!localAppData.isEmpty())
        candidates << localAppData + QStringLiteral("/Programs/PicGo/PicGo.exe");

    return firstExecutable(candidates);
}

QString ImageUploader::detectPicGoApp()
{
    QStringList candidates;
    const QString localAppData = qEnvironmentVariable("LOCALAPPDATA");
    if (!localAppData.isEmpty()) {
        candidates << localAppData + QStringLiteral("/Programs/PicGo/PicGo.exe")
                   << localAppData + QStringLiteral("/Programs/PicGo/picgo.exe");
    }
    const QString programFiles = qEnvironmentVariable("ProgramFiles");
    if (!programFiles.isEmpty()) {
        candidates << programFiles + QStringLiteral("/PicGo/PicGo.exe")
                   << programFiles + QStringLiteral("/PicGo/picgo.exe");
    }
    const QString programFilesX86 = qEnvironmentVariable("ProgramFiles(x86)");
    if (!programFilesX86.isEmpty())
        candidates << programFilesX86 + QStringLiteral("/PicGo/PicGo.exe");
    return firstExecutable(candidates);
}

bool ImageUploader::hasPicGoCliConfig()
{
    QStringList candidates;
    candidates << picgoConfigDirectory() + QStringLiteral("/config.json");
    const QString appData = qEnvironmentVariable("APPDATA");
    if (!appData.isEmpty()) {
        candidates << appData + QStringLiteral("/picgo/data.json")
                   << appData + QStringLiteral("/picgo/config.json")
                   << appData + QStringLiteral("/PicGo/data.json")
                   << appData + QStringLiteral("/PicGo/config.json");
    }
    for (const QString &candidate : candidates) {
        if (QFileInfo::exists(candidate))
            return true;
    }
    return false;
}

ImageUploader::Backend ImageUploader::resolveBackend() const
{
    const QString mode = m_settings.mode.trimmed().toLower();
    if (mode == QStringLiteral("local"))
        return Backend::Local;
    if (mode == QStringLiteral("picgo-cli"))
        return Backend::PicGoCli;
    if (mode == QStringLiteral("picgo") || mode == QStringLiteral("picgo-app"))
        return Backend::PicGoApp;

    // auto：优先 PicGo-Core。只有当用户显式填了路径，或者确实存在
    // ~/.picgo/config.json 时才认为它“已配置”，否则不贸然上传。
    const QString cli = detectPicGoCli(m_settings.picgoCliPath);
    if (!cli.isEmpty()
        && (!m_settings.picgoCliPath.trimmed().isEmpty() || hasPicGoCliConfig())) {
        return Backend::PicGoCli;
    }

    if (!m_settings.picgoAppPath.trimmed().isEmpty()
        && isExecutablePath(m_settings.picgoAppPath)) {
        return Backend::PicGoApp;
    }
    const QString app = detectPicGoApp();
    if (!app.isEmpty())
        return Backend::PicGoApp;
    return Backend::Local;
}

void ImageUploader::uploadImage(const QImage &image, const QString &documentPath,
                                Callback callback)
{
    if (image.isNull()) {
        Result result;
        result.error = QStringLiteral("剪贴板图片为空。");
        if (callback)
            callback(result);
        return;
    }

    QString tempDir = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (tempDir.isEmpty())
        tempDir = QDir::currentPath();
    tempDir += QStringLiteral("/MarkWrite");
    if (!QDir().mkpath(tempDir)) {
        Result result;
        result.error = QStringLiteral("无法创建临时目录：%1").arg(tempDir);
        if (callback)
            callback(result);
        return;
    }

    const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
    const QString preferredName = QStringLiteral("image-%1.png").arg(stamp);
    const QString tempPath = uniquePath(tempDir, preferredName, QString());
    if (!image.save(tempPath, "PNG")) {
        Result result;
        result.error = QStringLiteral("无法保存剪贴板图片。");
        if (callback)
            callback(result);
        return;
    }

    processFile(tempPath, documentPath, true, preferredName, false, std::move(callback));
}

void ImageUploader::uploadFile(const QString &filePath, const QString &documentPath,
                               Callback callback)
{
    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        Result result;
        result.error = QStringLiteral("图片文件不存在：%1").arg(filePath);
        if (callback)
            callback(result);
        return;
    }
    processFile(info.absoluteFilePath(), documentPath, false, info.fileName(),
                false, std::move(callback));
}

void ImageUploader::saveLocalFile(const QString &filePath, const QString &documentPath,
                                  const QString &folderOverride, Callback callback)
{
    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        Result result;
        result.error = QStringLiteral("图片文件不存在：%1").arg(filePath);
        if (callback)
            callback(result);
        return;
    }
    processFile(info.absoluteFilePath(), documentPath, false, info.fileName(),
                false, std::move(callback), true, folderOverride);
}

QString ImageUploader::markdownTargetForLocalPath(const QString &absolutePath,
                                                  const QString &documentPath) const
{
    if (absolutePath.trimmed().isEmpty())
        return QString();
    return markdownTargetFor(QFileInfo(absolutePath).absoluteFilePath(), documentPath);
}

void ImageUploader::uploadToCloud(const QString &filePath, const QString &documentPath,
                                  Callback callback)
{
    const QFileInfo info(filePath);
    if (!info.exists() || !info.isFile()) {
        Result result;
        result.error = QStringLiteral("图片文件不存在：%1").arg(filePath);
        if (callback)
            callback(result);
        return;
    }
    processFile(info.absoluteFilePath(), documentPath, false, info.fileName(),
                true, std::move(callback));
}

bool ImageUploader::canUploadToCloud() const
{
    return resolveBackend() != Backend::Local;
}

void ImageUploader::processFile(const QString &filePath, const QString &documentPath,
                                bool temporary, const QString &preferredName,
                                bool requireRemote, Callback callback,
                                bool forceLocal, const QString &folderOverride)
{
    const Backend backend = forceLocal ? Backend::Local : resolveBackend();
    if (backend == Backend::PicGoCli) {
        uploadWithCli(filePath, documentPath, temporary, preferredName,
                      requireRemote, std::move(callback));
        return;
    }
    if (backend == Backend::PicGoApp) {
        uploadWithApp(filePath, documentPath, temporary, preferredName,
                      requireRemote, std::move(callback));
        return;
    }
    if (requireRemote) {
        Result result;
        result.error = QStringLiteral(
            "尚未配置可用的图片上传服务，请先在“文件 → 偏好设置 → 图像”中配置 PicGo-Core 或 PicGo 应用。");
        if (temporary)
            QFile::remove(filePath);
        if (callback)
            callback(result);
        return;
    }
    saveLocal(filePath, documentPath, temporary, preferredName, false, QString(),
              std::move(callback), folderOverride);
}

QString ImageUploader::localFolderFor(const QString &documentPath,
                                      const QString &folderOverride) const
{
    const QString baseDir = documentPath.trimmed().isEmpty()
        ? QDir::currentPath()
        : QFileInfo(documentPath).absolutePath();
    QString configured = folderOverride.trimmed();
    if (configured.isEmpty())
        configured = m_settings.localFolder.trimmed();
    if (configured.isEmpty())
        configured = QStringLiteral("assets");
    if (configured == QStringLiteral("~"))
        configured = QStandardPaths::writableLocation(QStandardPaths::HomeLocation);
    else if (configured.startsWith(QStringLiteral("~/")))
        configured = QStandardPaths::writableLocation(QStandardPaths::HomeLocation)
                     + configured.mid(1);

    const QString folder = QDir::isAbsolutePath(configured)
        ? QDir::cleanPath(configured)
        : QDir(baseDir).absoluteFilePath(configured);
    QDir().mkpath(folder);
    return folder;
}

QString ImageUploader::sanitizeFileName(const QString &name)
{
    QString clean = name.trimmed();
    clean.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1F]")),
                  QStringLiteral("-"));
    while (clean.contains(QStringLiteral("--")))
        clean.replace(QStringLiteral("--"), QStringLiteral("-"));
    if (clean.isEmpty())
        clean = QStringLiteral("image.png");
    if (QFileInfo(clean).suffix().isEmpty())
        clean += QStringLiteral(".png");
    return clean;
}

QString ImageUploader::uniquePath(const QString &folder, const QString &name,
                                  const QString &sourcePath)
{
    const QString cleanName = sanitizeFileName(name);
    const QFileInfo info(cleanName);
    const QString suffix = info.suffix();
    const QString base = suffix.isEmpty()
        ? cleanName
        : cleanName.left(cleanName.size() - suffix.size() - 1);

    QString candidate = QDir(folder).filePath(cleanName);
    if (!QFileInfo::exists(candidate)
        || QFileInfo(candidate).absoluteFilePath()
               == QFileInfo(sourcePath).absoluteFilePath()) {
        return candidate;
    }
    for (int i = 1; i < 10000; ++i) {
        const QString numbered = suffix.isEmpty()
            ? QStringLiteral("%1-%2").arg(base).arg(i)
            : QStringLiteral("%1-%2.%3").arg(base).arg(i).arg(suffix);
        candidate = QDir(folder).filePath(numbered);
        if (!QFileInfo::exists(candidate))
            return candidate;
    }
    return candidate;
}

QString ImageUploader::markdownTargetFor(const QString &absolutePath,
                                         const QString &documentPath) const
{
    const QString baseDir = documentPath.trimmed().isEmpty()
        ? QDir::currentPath()
        : QFileInfo(documentPath).absolutePath();
    QString target;
    if (m_settings.preferRelativePath) {
        QString relative = QDir(baseDir).relativeFilePath(absolutePath);
        relative = QDir::fromNativeSeparators(relative);
        if (relative.isEmpty())
            relative = QDir::fromNativeSeparators(absolutePath);
        while (relative.startsWith(QStringLiteral("./")))
            relative.remove(0, 2);
        // 只为文档同目录/子目录的相对路径添加 ./；../ 再拼 ./ 会变成错误路径。
        if (m_settings.addDotSlash && !relative.startsWith(QStringLiteral("..")))
            relative.prepend(QStringLiteral("./"));
        target = relative;
    } else {
        target = QDir::fromNativeSeparators(QFileInfo(absolutePath).absoluteFilePath());
    }

    if (m_settings.escapeImageUrl) {
        // Markdown 链接里的空格、括号和尖括号需要转义；保留 : / . - _ 等路径字符。
        target.replace(QStringLiteral("%"), QStringLiteral("%25"));
        target.replace(QStringLiteral(" "), QStringLiteral("%20"));
        target.replace(QStringLiteral("("), QStringLiteral("%28"));
        target.replace(QStringLiteral(")"), QStringLiteral("%29"));
        target.replace(QStringLiteral("<"), QStringLiteral("%3C"));
        target.replace(QStringLiteral(">"), QStringLiteral("%3E"));
        return target;
    }

    // 未转义时，Markdown 的行内链接遇到空格 / 括号会截断；用尖括号目标包起来，
    // 与 Typora 的本地图片路径写法一致。
    if (target.contains(QRegularExpression(QStringLiteral("[\\s()<>]"))))
        target = QStringLiteral("<%1>").arg(target);
    return target;
}

void ImageUploader::saveLocal(const QString &filePath, const QString &documentPath,
                              bool temporary, const QString &preferredName,
                              bool requireRemote, const QString &warning, Callback callback,
                              const QString &folderOverride)
{
    Result result;
    if (requireRemote) {
        result.error = warning.trimmed().isEmpty()
            ? QStringLiteral("图片上传失败，已保留原链接。")
            : warning;
        if (temporary)
            QFile::remove(filePath);
        if (callback)
            callback(result);
        return;
    }
    const QString folder = localFolderFor(documentPath, folderOverride);
    if (!QDir(folder).exists()) {
        result.error = QStringLiteral("无法创建本地图片文件夹：%1").arg(folder);
        if (temporary)
            QFile::remove(filePath);
        if (callback)
            callback(result);
        return;
    }

    const QString targetPath = uniquePath(folder, preferredName, filePath);
    const bool sameFile = QFileInfo(filePath).absoluteFilePath()
                          == QFileInfo(targetPath).absoluteFilePath();
    if (!sameFile && !QFile::copy(filePath, targetPath)) {
        result.error = QStringLiteral("无法保存图片到：%1").arg(targetPath);
        if (temporary)
            QFile::remove(filePath);
        if (callback)
            callback(result);
        return;
    }

    result.ok = true;
    result.uploaded = false;
    result.localPath = targetPath;
    result.target = markdownTargetFor(targetPath, documentPath);
    result.error = warning;
    if (temporary)
        QFile::remove(filePath);
    if (callback)
        callback(result);
}

void ImageUploader::uploadWithCli(const QString &filePath, const QString &documentPath,
                                  bool temporary, const QString &preferredName,
                                  bool requireRemote, Callback callback)
{
    const QString exe = detectPicGoCli(m_settings.picgoCliPath);
    if (exe.isEmpty()) {
        if (requireRemote) {
            Result result;
            result.error = QStringLiteral("未找到 PicGo-Core（picgo-cli），请检查图像偏好设置中的路径。");
            if (temporary)
                QFile::remove(filePath);
            if (callback)
                callback(result);
            return;
        }
        saveLocal(filePath, documentPath, temporary, preferredName, false,
                  QStringLiteral("未找到 PicGo-Core（picgo-cli），已保存到本地。"),
                  std::move(callback));
        return;
    }

    QProcess *process = new QProcess(this);
    process->setProgram(exe);
    const QString program = exe;
    process->setArguments({QStringLiteral("u"), QDir::toNativeSeparators(filePath)});
    process->setProcessChannelMode(QProcess::MergedChannels);
    process->setWorkingDirectory(QFileInfo(filePath).absolutePath());

    auto settled = std::make_shared<bool>(false);
    QTimer::singleShot(90000, process, [process]() {
        if (process->state() != QProcess::NotRunning)
            process->kill();
    });

    connect(process, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this, [this, process, settled, filePath, documentPath, temporary,
                   preferredName, requireRemote, callback](int exitCode, QProcess::ExitStatus) {
        if (*settled)
            return;
        *settled = true;

        const QString output = QString::fromUtf8(process->readAll());
        process->deleteLater();
        const QString url = urlFromPicGoOutput(output);
        if (!url.isEmpty()) {
            Result result;
            result.ok = true;
            result.uploaded = true;
            result.target = url;
            if (temporary)
                QFile::remove(filePath);
            if (callback)
                callback(result);
            return;
        }

        QString error = cleanProcessOutput(output).trimmed();
        if (error.isEmpty())
            error = QStringLiteral("PicGo-Core 退出码 %1。").arg(exitCode);
        if (error.size() > 240)
            error = error.left(240) + QStringLiteral("…");
        if (requireRemote) {
            Result result;
            result.error = QStringLiteral("PicGo-Core 上传失败：%1").arg(error);
            if (temporary)
                QFile::remove(filePath);
            if (callback)
                callback(result);
            return;
        }
        saveLocal(filePath, documentPath, temporary, preferredName, false,
                  QStringLiteral("PicGo-Core 上传失败，已保存到本地：%1").arg(error),
                  std::move(callback));
    });

    connect(process, &QProcess::errorOccurred, this,
            [this, process, program, settled, filePath, documentPath, temporary,
             preferredName, requireRemote, callback](QProcess::ProcessError error) {
        if (error != QProcess::FailedToStart || *settled)
            return;
        *settled = true;
        process->deleteLater();
        if (requireRemote) {
            Result result;
            result.error = QStringLiteral("PicGo-Core 无法启动：%1").arg(program);
            if (temporary)
                QFile::remove(filePath);
            if (callback)
                callback(result);
            return;
        }
        saveLocal(filePath, documentPath, temporary, preferredName, false,
                  QStringLiteral("PicGo-Core 无法启动（%1），已保存到本地。")
                      .arg(program),
                  std::move(callback));
    });

    process->start();
}

void ImageUploader::uploadWithApp(const QString &filePath, const QString &documentPath,
                                  bool temporary, const QString &preferredName,
                                  bool requireRemote, Callback callback, int attempt)
{
    QNetworkRequest request(QUrl(QStringLiteral("http://127.0.0.1:36677/upload")));
    request.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("application/json"));

    QJsonArray list;
    list.append(QDir::toNativeSeparators(filePath));
    QJsonObject body;
    body.insert(QStringLiteral("list"), list);
    QNetworkReply *reply = m_network->post(
        request, QJsonDocument(body).toJson(QJsonDocument::Compact));

    QTimer::singleShot(60000, reply, [reply]() {
        if (reply->isRunning())
            reply->abort();
    });

    connect(reply, &QNetworkReply::finished, this,
            [this, reply, filePath, documentPath, temporary, preferredName,
             requireRemote, callback, attempt]() {
        const int status = reply->attribute(
            QNetworkRequest::HttpStatusCodeAttribute).toInt();
        const QString bodyText = QString::fromUtf8(reply->readAll());
        const QString networkError = reply->errorString();
        reply->deleteLater();

        if (status == 200) {
            const QString url = urlFromPicGoOutput(bodyText);
            if (!url.isEmpty()) {
                Result result;
                result.ok = true;
                result.uploaded = true;
                result.target = url;
                if (temporary)
                    QFile::remove(filePath);
                if (callback)
                    callback(result);
                return;
            }
        }

        // 与 Typora 相同：PicGo 应用未启动时先拉起，再等 5 秒重试一次。
        if (attempt == 0) {
            QString appPath = m_settings.picgoAppPath.trimmed();
            if (appPath.isEmpty())
                appPath = detectPicGoApp();
            if (!appPath.isEmpty() && isExecutablePath(appPath)) {
                if (QProcess::startDetached(appPath, QStringList())) {
                    QTimer::singleShot(5000, this,
                                       [this, filePath, documentPath, temporary,
                                        preferredName, requireRemote, callback]() {
                        uploadWithApp(filePath, documentPath, temporary,
                                      preferredName, requireRemote, callback, 1);
                    });
                    return;
                }
            }
        }

        QString error = status > 0
            ? QStringLiteral("PicGo 应用返回 HTTP %1。").arg(status)
            : QStringLiteral("无法连接 PicGo 应用：%1").arg(networkError);
        if (bodyText.trimmed().size() > 0 && status != 200)
            error += QStringLiteral(" ") + bodyText.trimmed().left(160);
        if (requireRemote) {
            Result result;
            result.error = error;
            if (temporary)
                QFile::remove(filePath);
            if (callback)
                callback(result);
            return;
        }
        saveLocal(filePath, documentPath, temporary, preferredName, false,
                  QStringLiteral("%1 已保存到本地。").arg(error),
                  std::move(callback));
    });
}
