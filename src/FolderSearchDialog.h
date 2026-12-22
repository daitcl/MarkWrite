#ifndef FOLDERSEARCHDIALOG_H
#define FOLDERSEARCHDIALOG_H

#include "FileIndex.h"

#include <QDialog>

class QCheckBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QTimer;

// Ctrl+Shift+F literal search across the current folder. Results carry enough
// information for the caller to open the file and place the cursor on the hit.
class FolderSearchDialog : public QDialog
{
    Q_OBJECT

public:
    explicit FolderSearchDialog(const QString &root, QWidget *parent = nullptr);

    FileSearchHit selectedHit() const;
    void focusSearch(const QString &initial = QString());

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    void scheduleSearch();
    void runSearch();
    void activateCurrent();

    QString m_root;
    QLineEdit *m_edit = nullptr;
    QCheckBox *m_case = nullptr;
    QLabel *m_status = nullptr;
    QListWidget *m_list = nullptr;
    QTimer *m_debounce = nullptr;
};

#endif // FOLDERSEARCHDIALOG_H
