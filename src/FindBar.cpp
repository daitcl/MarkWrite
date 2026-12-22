#include "FindBar.h"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

FindBar::FindBar(QWidget *parent)
    : QWidget(parent)
{
    setAutoFillBackground(true);

    m_findEdit = new QLineEdit(this);
    m_findEdit->setPlaceholderText(QStringLiteral("查找"));
    m_findEdit->setClearButtonEnabled(true);

    m_replaceEdit = new QLineEdit(this);
    m_replaceEdit->setPlaceholderText(QStringLiteral("替换为"));
    m_replaceEdit->setClearButtonEnabled(true);

    m_caseBox = new QCheckBox(QStringLiteral("区分大小写"), this);

    QPushButton *prev = new QPushButton(QStringLiteral("上一个"), this);
    QPushButton *next = new QPushButton(QStringLiteral("下一个"), this);
    QPushButton *replaceOne = new QPushButton(QStringLiteral("替换"), this);
    QPushButton *replaceAll = new QPushButton(QStringLiteral("全部替换"), this);
    QPushButton *close = new QPushButton(QStringLiteral("关闭"), this);

    QHBoxLayout *findRow = new QHBoxLayout;
    findRow->setContentsMargins(0, 0, 0, 0);
    findRow->addWidget(new QLabel(QStringLiteral("查找"), this));
    findRow->addWidget(m_findEdit, 1);
    findRow->addWidget(m_caseBox);
    findRow->addWidget(prev);
    findRow->addWidget(next);
    findRow->addWidget(replaceOne);
    findRow->addWidget(replaceAll);
    findRow->addWidget(close);

    m_replaceWidget = new QWidget(this);
    QHBoxLayout *replaceRow = new QHBoxLayout(m_replaceWidget);
    replaceRow->setContentsMargins(0, 0, 0, 0);
    replaceRow->addWidget(new QLabel(QStringLiteral("替换"), this));
    replaceRow->addWidget(m_replaceEdit, 1);
    m_replaceWidget->setVisible(false);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(10, 6, 10, 6);
    layout->setSpacing(6);
    layout->addLayout(findRow);
    layout->addWidget(m_replaceWidget);

    connect(next, &QPushButton::clicked, this, [this]() {
        emit findNextRequested(m_findEdit->text(), false, m_caseBox->isChecked());
    });
    connect(prev, &QPushButton::clicked, this, [this]() {
        emit findNextRequested(m_findEdit->text(), true, m_caseBox->isChecked());
    });
    connect(m_findEdit, &QLineEdit::returnPressed, this, [this]() {
        emit findNextRequested(m_findEdit->text(), false, m_caseBox->isChecked());
    });
    connect(replaceOne, &QPushButton::clicked, this, [this]() {
        emit replaceOneRequested(m_findEdit->text(), m_replaceEdit->text(), m_caseBox->isChecked());
    });
    connect(replaceAll, &QPushButton::clicked, this, [this]() {
        emit replaceAllRequested(m_findEdit->text(), m_replaceEdit->text(), m_caseBox->isChecked());
    });
    connect(close, &QPushButton::clicked, this, [this]() {
        hide();
        emit closed();
    });
}

void FindBar::setReplaceVisible(bool visible)
{
    m_replaceWidget->setVisible(visible);
    if (visible)
        m_replaceEdit->setFocus();
    else
        focusFind();
}

void FindBar::focusFind()
{
    m_findEdit->setFocus();
    m_findEdit->selectAll();
}

QString FindBar::findText() const
{
    return m_findEdit->text();
}

QString FindBar::replaceText() const
{
    return m_replaceEdit->text();
}

bool FindBar::caseSensitive() const
{
    return m_caseBox->isChecked();
}

void FindBar::keyPressEvent(QKeyEvent *event)
{
    if (event->key() == Qt::Key_Escape) {
        hide();
        emit closed();
        return;
    }
    QWidget::keyPressEvent(event);
}
