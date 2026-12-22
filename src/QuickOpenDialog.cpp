#include "QuickOpenDialog.h"

#include "FileIndex.h"

#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QVBoxLayout>
#include <QShowEvent>

QuickOpenDialog::QuickOpenDialog(const QStringList &paths, const QString &root, QWidget *parent)
    : QDialog(parent)
    , m_root(QFileInfo(root).isDir() ? QFileInfo(root).canonicalFilePath() : QString())
{
    setWindowTitle(QStringLiteral("快速打开"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setModal(true);
    resize(720, 470);
    setMinimumSize(520, 320);

    m_paths.clear();
    for (const QString &path : paths) {
        if (path.isEmpty() || !QFileInfo::exists(path))
            continue;
        const QString canonical = QFileInfo(path).canonicalFilePath();
        if (!canonical.isEmpty() && !m_paths.contains(canonical))
            m_paths.append(canonical);
    }

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(16, 16, 16, 12);
    layout->setSpacing(10);

    m_edit = new QLineEdit(this);
    m_edit->setPlaceholderText(QStringLiteral("输入文件名或路径…"));
    m_edit->setClearButtonEnabled(true);
    m_edit->setMinimumHeight(34);
    m_edit->installEventFilter(this);
    layout->addWidget(m_edit);

    m_list = new QListWidget(this);
    m_list->setFrameShape(QFrame::NoFrame);
    m_list->setUniformItemSizes(true);
    m_list->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    m_list->setSelectionMode(QAbstractItemView::SingleSelection);
    layout->addWidget(m_list, 1);

    m_count = new QLabel(this);
    m_count->setStyleSheet(QStringLiteral("color:#888;font-size:11px;"));
    layout->addWidget(m_count);

    QLabel *hint = new QLabel(QStringLiteral("↑↓ 选择    Enter 打开    Esc 关闭"), this);
    hint->setStyleSheet(QStringLiteral("color:#999;font-size:11px;"));
    layout->addWidget(hint);

    setStyleSheet(QStringLiteral(
        "QDialog{background:#ffffff;}"
        "QLineEdit{border:1px solid #cfcfcf;border-radius:4px;padding:0 10px;"
        "font-size:13px;background:#ffffff;color:#222;}"
        "QLineEdit:focus{border:1px solid #0b5cad;}"
        "QListWidget{border:none;outline:0;font-size:12px;background:#ffffff;color:#333;}"
        "QListWidget::item{padding:8px 10px;border-radius:3px;}"
        "QListWidget::item:selected{background:#e5e5e5;color:#111;}"
        "QListWidget::item:hover{background:#f0f0f0;}"));

    connect(m_edit, &QLineEdit::textChanged, this, &QuickOpenDialog::applyFilter);
    connect(m_list, &QListWidget::itemDoubleClicked, this,
            [this](QListWidgetItem *) { activateCurrent(); });
    connect(m_list, &QListWidget::itemActivated, this,
            [this](QListWidgetItem *) { activateCurrent(); });

    applyFilter(QString());
}

QString QuickOpenDialog::selectedPath() const
{
    QListWidgetItem *item = m_list->currentItem();
    return item ? item->data(Qt::UserRole).toString() : QString();
}

void QuickOpenDialog::showEvent(QShowEvent *event)
{
    QDialog::showEvent(event);
    m_edit->setFocus();
    if (m_list->count() > 0)
        m_list->setCurrentRow(0);
}

bool QuickOpenDialog::eventFilter(QObject *watched, QEvent *event)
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
                m_list->scrollToItem(m_list->currentItem());
            }
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter) {
            activateCurrent();
            return true;
        }
    }
    return QDialog::eventFilter(watched, event);
}

void QuickOpenDialog::applyFilter(const QString &query)
{
    m_list->clear();
    const QStringList filtered = FileIndex::filterPaths(m_paths, query, 300);
    for (const QString &path : filtered) {
        QString label = path;
        if (!m_root.isEmpty()) {
            const QString relative = QDir(m_root).relativeFilePath(path);
            if (!relative.startsWith(QStringLiteral("..")))
                label = relative;
        }
        QListWidgetItem *item = new QListWidgetItem(label, m_list);
        item->setData(Qt::UserRole, path);
        item->setToolTip(path);
    }
    m_count->setText(filtered.isEmpty() ? QStringLiteral("没有匹配的文件")
                                        : QStringLiteral("%1 个文件").arg(filtered.size()));
    if (m_list->count() > 0)
        m_list->setCurrentRow(0);
}

void QuickOpenDialog::activateCurrent()
{
    if (!selectedPath().isEmpty())
        accept();
}
