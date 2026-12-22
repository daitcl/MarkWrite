#ifndef FINDBAR_H
#define FINDBAR_H

#include <QWidget>

class QLineEdit;
class QCheckBox;

class FindBar : public QWidget
{
    Q_OBJECT

public:
    explicit FindBar(QWidget *parent = nullptr);

    void setReplaceVisible(bool visible);
    void focusFind();
    QString findText() const;
    QString replaceText() const;
    bool caseSensitive() const;

signals:
    void findNextRequested(const QString &text, bool backward, bool caseSensitive);
    void replaceOneRequested(const QString &text, const QString &replacement, bool caseSensitive);
    void replaceAllRequested(const QString &text, const QString &replacement, bool caseSensitive);
    void closed();

protected:
    void keyPressEvent(QKeyEvent *event) override;

private:
    QLineEdit *m_findEdit = nullptr;
    QLineEdit *m_replaceEdit = nullptr;
    QCheckBox *m_caseBox = nullptr;
    QWidget *m_replaceWidget = nullptr;
};

#endif // FINDBAR_H
