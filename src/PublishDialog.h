#ifndef PUBLISHDIALOG_H
#define PUBLISHDIALOG_H

#include "MdniceFormatter.h"

#include <QDialog>
#include <QList>
#include <QStringList>

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QWebEngineView;

// 多平台发布中心。受平台开放能力限制，这里不伪造“静默发帖”：
// 它把 mdnice 风格 HTML 放进剪贴板，并打开各平台官方编辑器，
// 用户登录后 Ctrl+V 即可发布。微信公众号可先粘贴到图文编辑器。
class PublishDialog : public QDialog
{
    Q_OBJECT

public:
    struct Platform
    {
        QString id;
        QString name;
        QString url;
        QString note;
    };

    static QList<Platform> platforms();

    explicit PublishDialog(const QString &markdown, const QString &baseDir,
                           QWidget *parent = nullptr);

    QString html() const;
    QString themeId() const;
    MdniceOptions options() const;
    QStringList selectedPlatforms() const;
    bool copyOnly() const { return m_copyOnly; }

private:
    void refreshPreview();
    void updateAccentButton();
    void updateCodeColorButtons();
    void chooseAccent();
    void resetAccent();
    void chooseCodeBg();
    void chooseCodeText();
    void resetCodeColors();
    void styleColorButton(QPushButton *button, const QString &color);
    void copyHtml();
    void publish();
    void loadSettings();
    void saveSettings();

    QString m_markdown;
    QString m_baseDir;
    QString m_accent;
    QString m_codeBg;
    QString m_codeText;
    QComboBox *m_theme = nullptr;
    QComboBox *m_font = nullptr;
    QComboBox *m_size = nullptr;
    QComboBox *m_codeTheme = nullptr;
        QCheckBox *m_mobilePreview = nullptr;
    QCheckBox *m_linkRefs = nullptr;
    QPushButton *m_accentButton = nullptr;
    QPushButton *m_accentReset = nullptr;
    QPushButton *m_codeBgButton = nullptr;
    QPushButton *m_codeTextButton = nullptr;
    QPushButton *m_codeColorReset = nullptr;
    QWebEngineView *m_preview = nullptr;
    QLabel *m_tip = nullptr;
    QList<QCheckBox *> m_platformChecks;
    bool m_copyOnly = false;
};

#endif // PUBLISHDIALOG_H
