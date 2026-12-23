#ifndef IMAGEUPLOADER_H
#define IMAGEUPLOADER_H

#include <QImage>
#include <QObject>
#include <QString>

#include <functional>

class QNetworkAccessManager;

// Typora 风格的图片落盘 / 图床上传。
//
// 粘贴或插入图片时，先按设置决定使用 PicGo-Core（picgo-cli）、PicGo 应用
// 的本地 HTTP 服务，还是只保存到本地文件夹。图床上传失败时会回退到本地
// 保存，避免图片丢失；原 Markdown 文本只在成功后插入。
class ImageUploader : public QObject
{
    Q_OBJECT

public:
    struct Settings
    {
        QString mode = QStringLiteral("auto"); // auto / picgo-cli / picgo / local
        QString localFolder;                   // 空 = 文档旁的 assets
        QString picgoCliPath;                  // 空 = 自动探测
        QString picgoAppPath;                  // 空 = 自动探测
        bool preferRelativePath = true;        // 本地图片优先使用相对路径
        bool addDotSlash = false;              // 相对路径前加 ./
        bool escapeImageUrl = false;            // 插入时转义空格、括号等 URL 字符
    };

    struct Result
    {
        bool ok = false;
        bool uploaded = false;
        QString target;    // 可直接写进 Markdown 的 URL 或本地相对路径
        QString localPath; // 本地保存时的绝对路径
        QString error;     // 失败原因；回退本地时作为提示
    };

    using Callback = std::function<void(const Result &)>;

    explicit ImageUploader(QObject *parent = nullptr);

    void setSettings(const Settings &settings);
    const Settings &settings() const { return m_settings; }

    void uploadImage(const QImage &image, const QString &documentPath,
                     Callback callback);
    void uploadFile(const QString &filePath, const QString &documentPath,
                    Callback callback);
    // 仅保存到本地图片文件夹（不走图床），folderOverride 非空时覆盖偏好设置里的目录。
    void saveLocalFile(const QString &filePath, const QString &documentPath,
                       const QString &folderOverride, Callback callback);
    // 仅上传到图床并返回远程 URL，不复制到本地 assets；未配置图床或上传失败时直接返回错误。
    void uploadToCloud(const QString &filePath, const QString &documentPath,
                       Callback callback);
    bool canUploadToCloud() const;
    // 计算某个绝对路径在 Markdown 里应写成的目标（遵守相对路径/./转义设置）。
    QString markdownTargetForLocalPath(const QString &absolutePath,
                                       const QString &documentPath) const;

    // 供设置界面 / 自动探测使用。
    static QString detectPicGoCli(const QString &preferredPath = QString());
    static QString detectPicGoApp();
    static bool hasPicGoCliConfig();

private:
    enum class Backend { Local, PicGoCli, PicGoApp };

    Backend resolveBackend() const;
    void processFile(const QString &filePath, const QString &documentPath,
                     bool temporary, const QString &preferredName,
                     bool requireRemote, Callback callback,
                     bool forceLocal = false, const QString &folderOverride = QString());
    void saveLocal(const QString &filePath, const QString &documentPath,
                   bool temporary, const QString &preferredName,
                   bool requireRemote, const QString &warning, Callback callback,
                   const QString &folderOverride = QString());
    void uploadWithCli(const QString &filePath, const QString &documentPath,
                       bool temporary, const QString &preferredName,
                       bool requireRemote, Callback callback);
    void uploadWithApp(const QString &filePath, const QString &documentPath,
                       bool temporary, const QString &preferredName,
                       bool requireRemote, Callback callback, int attempt = 0);

    QString localFolderFor(const QString &documentPath,
                           const QString &folderOverride = QString()) const;
    QString markdownTargetFor(const QString &absolutePath,
                              const QString &documentPath) const;
    static QString sanitizeFileName(const QString &name);
    static QString uniquePath(const QString &folder, const QString &name,
                              const QString &sourcePath);

    Settings m_settings;
    QNetworkAccessManager *m_network = nullptr;
};

#endif // IMAGEUPLOADER_H
