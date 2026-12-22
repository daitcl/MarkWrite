#include "FolderSearchDialog.h"

#include <QApplication>
#include <QCheckBox>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QKeyEvent>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QTimer>
#include <QVBoxLayout>

FolderSearchDialog::FolderSearchDialog(const QString &root, QWidget *parent)
    : QDialog(parent)
    , m_root(QFileInfo(root).isDir() ? QFileInfo(root).canonicalFilePath() : QString())
{
    setWindowTitle(QStringLiteral("在文件夹中搜索"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setModal(true);
    resize(780, 560);
    setMinimumSize(560, 360);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 12);
    layout->setSpacing(10);

    QHBoxLayout *searchRow = new QHBoxLayout;
    searchRow->setSpacing(8);
    m_edit = new QLineEdit(this);
    m_edit->setPlaceholderText(QStringLiteral("在当前文件夹中搜索文本…"));
    m_edit->setClearButtonEnabled(true);
    m_edit->setMinimumHeight(34);
    m_edit->installEventFilter(this);
    searchRow->addWidget(m_edit, 1);

    m_case = new QCheckBox(QStringLiteral("区分大小写"), this);
    searchRow->addWidget(m_case);
    layout->addLayout(searchRow);

    m_status = new QLabel(this);
    m_status->setStyleSheet(QStringLiteral("color:#777;font-size:11px;"));
    layout->addWidget(m_status);

    m_list = new QListWidget(this);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    m_list->setWordWrap(false);
    m_list->installEventFilter(this);
    layout->addWidget(m_list, 1);

    QLabel *hint = new QLabel(QStringLiteral("Enter 搜索    ↑↓ 选择    Enter 打开结果    Esc 关闭"), this);
    hint->setStyleSheet(QStringLiteral("color:#999;font-size:11px;"));
    layout->addWidget(hint);

    setStyleSheet(QStringLiteral(
        "QDialog{background:#ffffff;}"
        "QLineEdit{border:1px solid #cfcfcf;border-radius:4px;padding:0 10px;"
        "font-size:13px;background:#ffffff;color:#222;}"
        "QLineEdit:focus{border:1px solid #0b5cad;}"
        "QCheckBox{color:#555;font-size:12px;}"
        "QListWidget{border:none;outline:0;font-size:12px;background:#ffffff;color:#333;}"
        "QListWidget::item{padding:7px 8px;border-radius:3px;}"
        "QListWidget::item:selected{background:#e5e5e5;color:#111;}"
        "QListWidget::item:hover{background:#f0f0f0;}"));

    m_debounce = new QTimer(this);
    m_debounce->setSingleShot(true);
    m_debounce->setInterval(220);
    connect(m_debounce, &QTimer::timeout, this, &FolderSearchDialog::runSearch);
    connect(m_edit, &QLineEdit::textChanged, this, &FolderSearchDialog::scheduleSearch);
    connect(m_case, &QCheckBox::toggled, this, &FolderSearchDialog::scheduleSearch);
    connect(m_list, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *) { activateCurrent(); });
    connect(m_list, &QListWidget::itemActivated, this,
            [this](QListWidgetItem *) { activateCurrent(); });

    m_status->setText(m_root.isEmpty()
                          ? QStringLiteral("请先打开一个文件夹")
                          : QStringLiteral("输入关键词后在 %1 中搜索").arg(QDir::toNativeSeparators(m_root)));
}

FileSearchHit FolderSearchDialog::selectedHit() const
{
    FileSearchHit hit;
    QListWidgetItem *item = m_list->currentItem();
    if (!item)
        return hit;
    hit.path = item->data(Qt::UserRole).toString();
    hit.line = item->data(Qt::UserRole + 1).toInt();
    hit.column = item->data(Qt::UserRole + 2).toInt();
    return hit;
}

void FolderSearchDialog::focusSearch(const QString &initial)
{
    if (!initial.isEmpty()) {
        m_edit->setText(initial);
        m_edit->selectAll();
    }
    m_edit->setFocus();
}

bool FolderSearchDialog::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_edit && event->type() == QEvent::KeyPress) {
        QKeyEvent *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Down || key->key() == Qt::Key_Up) {
            const int count = m_list->count();
            if (count > 0) {
                int row = m_list->currentRow();
                row += (key->key() == Qt::Key_Down) ? 1 : -1;
                row = qBound(0, row, count - 1);
                m_list->setCurrentRow(row);
                m_list->setFocus();
                m_list->scrollToItem(m_list->currentItem());
            }
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            runSearch();
            return true;
        }
    }
    if (watched == m_list && event->type() == QEvent::KeyPress) {
        QKeyEvent *key = static_cast<QKeyEvent *>(event);
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            activateCurrent();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void FolderSearchDialog::scheduleSearch()
{
    if (m_edit->text().trimmed().isEmpty()) {
        m_debounce->stop();
        m_list->clear();
        m_status->setText(m_root.isEmpty()
                              ? QStringLiteral("请先打开一个文件夹")
                              : QStringLiteral("输入关键词后在 %1 中搜索")
                                    .arg(QDir::toNativeSeparators(m_root)));
        return;
    }
    m_debounce->start();
}

void FolderSearchDialog::runSearch()
{
    m_debounce->stop();
    const QString query = m_edit->text().trimmed();
    if (query.isEmpty())
        return;
    if (m_root.isEmpty()) {
        m_status->setText(QStringLiteral("请先打开一个文件夹"));
        return;
    }

    QApplication::setOverrideCursor(Qt::WaitCursor);
    const QVector<FileSearchHit> hits =
        FileIndex::searchText(m_root, query, m_case->isChecked(), 300);
    QApplication::restoreOverrideCursor();

    m_list->clear();
    const QDir rootDir(m_root);
    for (const FileSearchHit &hit : hits) {
        QString rel = rootDir.relativeFilePath(hit.path);
        if (rel.startsWith(QStringLiteral("..")))
            rel = hit.path;
        QListWidgetItem *item =
            new QListWidgetItem(QStringLiteral("%1:%2\n%3").arg(rel).arg(hit.line).arg(hit.preview),
                                m_list);
        item->setData(Qt::UserRole, hit.path);
        item->setData(Qt::UserRole + 1, hit.line);
        item->setData(Qt::UserRole + 2, hit.column);
        item->setToolTip(QStringLiteral("%1\n第 %2 行").arg(hit.path).arg(hit.line));
    }
    if (hits.isEmpty())
        m_status->setText(QStringLiteral("未找到“%1”").arg(query));
    else
        m_status->setText(QStringLiteral("找到 %1 个结果").arg(hits.size()));
    if (m_list->count() > 0)
        m_list->setCurrentRow(0);
}

void FolderSearchDialog::activateCurrent()
{
    if (!selectedHit().path.isEmpty())
        accept();
}
