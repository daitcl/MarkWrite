#ifndef HISTORYDIALOG_H
#define HISTORYDIALOG_H

#include <QDialog>
#include <QString>
#include <QVector>

#include "HistoryManager.h"

class QLabel;
class QListWidget;
class QPushButton;
class QTextBrowser;

class HistoryDialog : public QDialog
{
    Q_OBJECT

public:
    explicit HistoryDialog(const QString &filePath, QWidget *parent = nullptr);

    QString selectedContent() const { return m_content; }

private:
    void populate();
    void loadSelection();

    QString m_filePath;
    QVector<HistoryEntry> m_entries;
    QListWidget *m_list = nullptr;
    QTextBrowser *m_preview = nullptr;
    QPushButton *m_syncButton = nullptr;
    QLabel *m_status = nullptr;
    QString m_content;
};

#endif // HISTORYDIALOG_H
