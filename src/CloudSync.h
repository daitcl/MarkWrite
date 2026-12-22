#ifndef CLOUDSYNC_H
#define CLOUDSYNC_H

#include <QObject>
#include <QString>

// WebDAV-backed backup of the local incremental history. Uploads are queued
// after each save; syncNow() also pulls versions produced by other devices.
class CloudSync : public QObject
{
    Q_OBJECT

public:
    struct Config
    {
        bool enabled = false;
        QString baseUrl;
        QString username;
        QString password;
    };

    static CloudSync *instance();

    static Config loadConfig();
    void applyConfig(const Config &config);
    Config config() const { return m_config; }
    bool enabled() const { return m_config.enabled; }

    void scheduleUpload(const QString &filePath);
    void syncNow(const QString &filePath);

    // Blocking; intended for the "测试连接" button.
    static bool testConnection(const Config &config, QString *error);

signals:
    void syncFinished(const QString &filePath, bool ok, const QString &message);

private:
    explicit CloudSync(QObject *parent = nullptr);
    Config m_config;
};

#endif // CLOUDSYNC_H
