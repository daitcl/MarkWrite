#ifndef QUICKOPEN_H
#define QUICKOPEN_H

#include <QDialog>
#include <QStringList>

class QLineEdit;
class QListWidget;
class QLabel;

// Ctrl+P file switcher. It is deliberately a small dialog: the list is
// filtered locally, Enter opens, Esc closes, and the mouse is optional.
class QuickOpenDialog : public QDialog
{
    Q_OBJECT

public:
    explicit QuickOpenDialog(const QStringList &paths, const QString &root,
                             QWidget *parent = nullptr);

    QString selectedPath() const;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void showEvent(QShowEvent *event) override;

private:
    void applyFilter(const QString &query);
    void activateCurrent();

    QString m_root;
    QStringList m_paths;
    QLineEdit *m_edit = nullptr;
    QListWidget *m_list = nullptr;
    QLabel *m_count = nullptr;
};

#endif // QUICKOPEN_H
