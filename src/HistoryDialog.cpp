#include "HistoryDialog.h"

#include "CloudSync.h"

#include <QDialogButtonBox>
#include <QFileInfo>
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSplitter>
#include <QTextBrowser>
#include <QVBoxLayout>

namespace {

QString sizeText(qint64 bytes)
{
    if (bytes < 1024)
        return QStringLiteral("%1 B").arg(bytes);
    if (bytes < 1024 * 1024)
        return QStringLiteral("%1 KB").arg(QString::number(bytes / 1024.0, 'f', 1));
    return QStringLiteral("%1 MB").arg(QString::number(bytes / (1024.0 * 1024.0), 'f', 1));
}

} // namespace

HistoryDialog::HistoryDialog(const QString &filePath, QWidget *parent)
    : QDialog(parent)
    , m_filePath(QFileInfo(filePath).absoluteFilePath())
{
    setWindowTitle(QStringLiteral("版本历史 — %1")
                       .arg(QFileInfo(filePath).fileName()));
    resize(880, 620);

    QVBoxLayout *root = new QVBoxLayout(this);
    const bool cloudEnabled = CloudSync::instance()->enabled();
    QLabel *hint = new QLabel(
        cloudEnabled
            ? QStringLiteral("版本按增量保存在本机；保存时会自动上传缺失的 patch、基线和内容块到云端。")
            : QStringLiteral("版本按增量保存在本机（patch + 每 20 版基线）；可在偏好设置开启 WebDAV 云同步。"),
        this);
    hint->setWordWrap(true);
    hint->setStyleSheet(QStringLiteral("color:#666;"));
    root->addWidget(hint);

    QSplitter *splitter = new QSplitter(Qt::Horizontal, this);
    m_list = new QListWidget(splitter);
    m_preview = new QTextBrowser(splitter);
    QFont mono = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    mono.setPointSize(10);
    m_preview->setFont(mono);
    splitter->addWidget(m_list);
    splitter->addWidget(m_preview);
    splitter->setSizes(QList<int>() << 300 << 580);
    root->addWidget(splitter, 1);

    m_status = new QLabel(this);
    m_status->setStyleSheet(QStringLiteral("color:#888;"));
    m_status->setWordWrap(true);
    root->addWidget(m_status);

    QDialogButtonBox *buttons = new QDialogButtonBox(this);
    buttons->addButton(QStringLiteral("恢复此版本"), QDialogButtonBox::AcceptRole);
    m_syncButton = buttons->addButton(QStringLiteral("从云端同步"),
                                      QDialogButtonBox::ActionRole);
    buttons->addButton(QStringLiteral("取消"), QDialogButtonBox::RejectRole);
    m_syncButton->setEnabled(cloudEnabled);
    if (!cloudEnabled)
        m_syncButton->setToolTip(QStringLiteral("请先在偏好设置中启用云同步"));
    connect(buttons, &QDialogButtonBox::accepted, this, [this]() {
        if (!m_list->currentItem())
            return;
        const int index = m_list->currentItem()->data(Qt::UserRole).toInt();
        if (index < 0 || index >= m_entries.size())
            return;
        bool ok = false;
        const QString content = HistoryManager::read(m_entries.at(index), &ok);
        if (!ok) {
            m_status->setStyleSheet(QStringLiteral("color:#c0392b;"));
            m_status->setText(QStringLiteral("此版本无法恢复：本地或云端内容块缺失。"));
            return;
        }
        m_content = content;
        accept();
    });
    connect(buttons, &QDialogButtonBox::rejected, this, &HistoryDialog::reject);
    connect(m_syncButton, &QPushButton::clicked, this, [this]() {
        m_syncButton->setEnabled(false);
        m_status->setStyleSheet(QStringLiteral("color:#888;"));
        m_status->setText(QStringLiteral("正在从云端同步版本…"));
        CloudSync::instance()->syncNow(m_filePath);
    });
    connect(CloudSync::instance(), &CloudSync::syncFinished, this,
            [this](const QString &path, bool ok, const QString &message) {
        if (QFileInfo(path).absoluteFilePath() != m_filePath)
            return;
        m_syncButton->setEnabled(CloudSync::instance()->enabled());
        m_status->setStyleSheet(ok ? QStringLiteral("color:#1a7f37;")
                                   : QStringLiteral("color:#c0392b;"));
        if (ok) {
            populate();
            m_status->setStyleSheet(QStringLiteral("color:#1a7f37;"));
            m_status->setText(QStringLiteral("云端同步完成，已刷新版本列表"));
        } else {
            m_status->setText(QStringLiteral("云端同步失败：%1").arg(message));
        }
    });
    root->addWidget(buttons);

    connect(m_list, &QListWidget::currentRowChanged, this, &HistoryDialog::loadSelection);
    populate();
}

void HistoryDialog::populate()
{
    m_entries = HistoryManager::entries(m_filePath);
    m_list->clear();
    for (int i = 0; i < m_entries.size(); ++i) {
        const HistoryEntry &entry = m_entries.at(i);
        QString kind;
        if (entry.source == QStringLiteral("local-snapshot"))
            kind = QStringLiteral("旧快照");
        else if (entry.kind == QStringLiteral("base"))
            kind = QStringLiteral("基线");
        else
            kind = QStringLiteral("增量");
        const QString text =
            QStringLiteral("%1    %2 · %3")
                .arg(entry.timestamp.toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")),
                     kind, sizeText(entry.size));
        QListWidgetItem *item = new QListWidgetItem(text, m_list);
        item->setData(Qt::UserRole, i);
        item->setToolTip(QStringLiteral("版本 %1\nSHA-256 %2")
                             .arg(entry.versionId, entry.contentSha.left(16)));
    }
    if (!m_entries.isEmpty()) {
        m_list->setCurrentRow(0);
        m_status->setStyleSheet(QStringLiteral("color:#888;"));
        m_status->setText(QStringLiteral("本地共 %1 个版本（保留约 50–70 个，旧快照另计）")
                              .arg(m_entries.size()));
    } else {
        m_preview->clear();
        m_status->setText(QStringLiteral("还没有版本记录。保存文档后会自动生成。"));
    }
}

void HistoryDialog::loadSelection()
{
    if (!m_list->currentItem()) {
        m_preview->clear();
        return;
    }
    const int index = m_list->currentItem()->data(Qt::UserRole).toInt();
    if (index < 0 || index >= m_entries.size()) {
        m_preview->clear();
        return;
    }
    bool ok = false;
    const QString content = HistoryManager::read(m_entries.at(index), &ok);
    if (!ok) {
        m_preview->setPlainText(QStringLiteral("⚠ 此版本内容块缺失，无法预览。"));
        return;
    }
    m_preview->setPlainText(content);
}
