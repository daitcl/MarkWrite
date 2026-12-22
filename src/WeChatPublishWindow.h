#ifndef WECHATPUBLISHWINDOW_H
#define WECHATPUBLISHWINDOW_H

#include <QDialog>
#include <QString>

class QLabel;
class QPushButton;
class QTimer;
class QWebEngineView;

// 公众号发布助手：在应用内完成登录，登录成功后从首页 URL / 页面链接中
// 读取公众号 token，再进入图文编辑器。公众号没有稳定的公开“新建图文”
// 深链，token 必须来自当前登录会话，因此不能简单地写死一个 URL。
class WeChatPublishWindow : public QDialog
{
    Q_OBJECT

public:
    explicit WeChatPublishWindow(const QString &html, QWidget *parent = nullptr);

private:
    void pollForToken();
    void openEditor(const QString &token);
    void copyAgain();

    QString m_html;
    QString m_token;
    bool m_enteredEditor = false;
    QWebEngineView *m_view = nullptr;
    QLabel *m_status = nullptr;
    QPushButton *m_editorButton = nullptr;
    QTimer *m_timer = nullptr;
};

#endif // WECHATPUBLISHWINDOW_H
