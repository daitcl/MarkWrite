#include "HistoryManager.h"

#include "HistoryStore.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTextStream>

#include <algorithm>

namespace {

QDateTime timestampFromName(const QString &fileName)
{
    static const QRegularExpression re(
        QStringLiteral("snapshot-(\\d{8})-(\\d{6})-(\\d{3})(?:-(\\d+))?\\.md"));
    const QRegularExpressionMatch m = re.match(fileName);
    if (!m.hasMatch())
        return QDateTime();
    QDateTime stamp = QDateTime::fromString(m.captured(1) + m.captured(2),
                                           QStringLiteral("yyyyMMddHHmmss"));
    if (!stamp.isValid())
        return stamp;
    int msecs = m.captured(3).toInt();
    if (!m.captured(4).isEmpty())
        msecs += m.captured(4).toInt();
    return stamp.addMSecs(msecs);
}

} // namespace

void HistoryManager::snapshot(const QString &filePath, const QString &content)
{
    if (filePath.isEmpty())
        return;
    HistoryStore::instance().snapshot(filePath, content);
}

QVector<HistoryEntry> HistoryManager::entries(const QString &filePath)
{
    QVector<HistoryEntry> result;

    // New incremental store first.
    for (const HistoryVersion &version : HistoryStore::instance().versions(filePath)) {
        HistoryEntry entry;
        entry.timestamp = version.createdAt.toLocalTime();
        entry.path = HistoryStore::instance().versionFilePath(filePath, version.id);
        entry.documentPath = QFileInfo(filePath).absoluteFilePath();
        entry.versionId = version.id;
        entry.parentId = version.parentId;
        entry.contentSha = version.contentSha;
        entry.kind = version.kind;
        entry.size = version.size;
        result.append(entry);
    }

    // Keep old plain snapshots visible; they are never deleted automatically.
    const QString dirPath = HistoryStore::instance().directoryFor(filePath);
    QDir dir(dirPath);
    if (dir.exists()) {
        const QStringList files =
            dir.entryList({QStringLiteral("snapshot-*.md")}, QDir::Files,
                          QDir::Name | QDir::Reversed);
        for (const QString &name : files) {
            const QDateTime stamp = timestampFromName(name);
            if (!stamp.isValid())
                continue;
            HistoryEntry entry;
            entry.timestamp = stamp;
            entry.path = dir.absoluteFilePath(name);
            entry.documentPath = QFileInfo(filePath).absoluteFilePath();
            entry.source = QStringLiteral("local-snapshot");
            entry.size = QFileInfo(entry.path).size();
            result.append(entry);
        }
    }

    // 同一时间戳的版本保持存储层给出的顺序（最新在前），避免排序打乱新版本。
    std::stable_sort(result.begin(), result.end(),
                     [](const HistoryEntry &a, const HistoryEntry &b) {
        return a.timestamp > b.timestamp;
    });
    return result;
}

QString HistoryManager::read(const HistoryEntry &entry, bool *ok)
{
    if (ok)
        *ok = false;
    if (!entry.versionId.isEmpty()) {
        const QString documentPath =
            entry.documentPath.isEmpty()
                ? QFileInfo(entry.path).absolutePath() + QStringLiteral("/..")
                : entry.documentPath;
        bool versionOk = false;
        const QString content = HistoryStore::instance().readVersion(
            documentPath, entry.versionId, &versionOk);
        if (ok)
            *ok = versionOk;
        return versionOk ? content : QString();
    }

    QFile file(entry.path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    if (ok)
        *ok = true;
    return QString::fromUtf8(file.readAll());
}

QString HistoryManager::historyDirectory(const QString &filePath)
{
    return HistoryStore::instance().directoryFor(filePath);
}
