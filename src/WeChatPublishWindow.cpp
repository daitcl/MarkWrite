#include "WeChatPublishWindow.h"

#include "RichClipboard.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QWebEnginePage>
#include <QWebEngineProfile>
#include <QWebEngineView>

WeChatPublishWindow::WeChatPublishWindow(const QString &html, QWidget *parent)
    : QDialog(parent)
    , m_html(html)
{
    setWindowTitle(QStringLiteral("公众号发布助手 — 登录后进入图文编辑器"));
    setModal(false);
    resize(1120, 800);
    setMinimumSize(820, 600);

    QWebEngineProfile *profile = QWebEngineProfile::defaultProfile();
    profile->setPersistentCookiesPolicy(QWebEngineProfile::ForcePersistentCookies);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(12, 10, 12, 10);
    layout->setSpacing(8);

    m_status = new QLabel(
        QStringLiteral("正在打开公众号后台。请用微信扫码登录；登录成功后会自动进入“图文消息”编辑器。"),
        this);
    m_status->setWordWrap(true);
    m_status->setStyleSheet(QStringLiteral("color:#555;padding:2px 4px;"));
    layout->addWidget(m_status);

    m_view = new QWebEngineView(this);
    m_view->setUrl(QUrl(QStringLiteral("https://mp.weixin.qq.com/")));
    layout->addWidget(m_view, 1);

    QHBoxLayout *actions = new QHBoxLayout;
    QPushButton *copyButton = new QPushButton(QStringLiteral("重新复制排版"), this);
    m_editorButton = new QPushButton(QStringLiteral("打开图文编辑器"), this);
    m_editorButton->setEnabled(false);
    QPushButton *closeButton = new QPushButton(QStringLiteral("关闭"), this);
    actions->addWidget(copyButton);
    actions->addWidget(m_editorButton);
    actions->addStretch(1);
    actions->addWidget(closeButton);
    layout->addLayout(actions);

    connect(copyButton, &QPushButton::clicked, this, &WeChatPublishWindow::copyAgain);
    connect(m_editorButton, &QPushButton::clicked, this, [this]() {
        if (m_token.isEmpty()) {
            m_status->setText(QStringLiteral("还没有读到登录 token，请先在页面里完成公众号登录。"));
            return;
        }
        openEditor(m_token);
    });
    connect(closeButton, &QPushButton::clicked, this, &QDialog::close);

    m_timer = new QTimer(this);
    m_timer->setInterval(1800);
    connect(m_timer, &QTimer::timeout, this, &WeChatPublishWindow::pollForToken);
    m_timer->start();

    connect(m_view, &QWebEngineView::loadFinished, this, [this](bool ok) {
        if (!ok) {
            m_status->setText(QStringLiteral("公众号后台加载失败，请检查网络后重试。"));
            return;
        }
        const QString url = m_view->url().toString();
        if (url.contains(QStringLiteral("appmsg_edit"))) {
            m_enteredEditor = true;
            m_timer->stop();
            m_status->setText(
                QStringLiteral("已进入图文编辑器。切换到正文区域，按 Ctrl+V 粘贴刚才复制的排版，"
                               "再补标题和封面即可。"));
            return;
        }
        pollForToken();
    });
}

void WeChatPublishWindow::pollForToken()
{
    if (m_enteredEditor || !m_view)
        return;

    const QUrl url = m_view->url();
    const QUrlQuery query(url);
    const QString tokenFromUrl = query.queryItemValue(QStringLiteral("token"));
    if (!tokenFromUrl.isEmpty() && tokenFromUrl.size() >= 6) {
        openEditor(tokenFromUrl);
        return;
    }

    const QPointer<WeChatPublishWindow> self(this);
    m_view->page()->runJavaScript(
        QStringLiteral(
            "(function(){"
            "var links=Array.from(document.querySelectorAll('a[href*=\"token=\"]'));"
            "for (var i=0;i<links.length;i++){"
            "  var m=links[i].href.match(/[?&]token=([0-9]{6,})/);"
            "  if(m) return m[1];"
            "}"
            "var m=document.documentElement.innerHTML.match(/token=([0-9]{6,})/);"
            "return m?m[1]:'';"
            "})()"),
        [self](const QVariant &value) {
            if (!self || self->m_enteredEditor)
                return;
            const QString token = value.toString();
            if (!token.isEmpty() && token.size() >= 6)
                self->openEditor(token);
        });
}

void WeChatPublishWindow::openEditor(const QString &token)
{
    if (m_enteredEditor)
        return;
    m_enteredEditor = true;
    m_token = token;
    m_editorButton->setEnabled(true);
    m_timer->stop();
    m_status->setText(QStringLiteral("登录成功，正在进入图文消息编辑器…"));
    const QString editorUrl =
        QStringLiteral("https://mp.weixin.qq.com/cgi-bin/appmsg?t=media/appmsg_edit_v2"
                       "&action=edit&isNew=1&type=77&createType=0&token=%1&lang=zh_CN")
            .arg(token);
    m_view->setUrl(QUrl(editorUrl));
}

void WeChatPublishWindow::copyAgain()
{
    RichClipboard::copyHtml(m_html);
    m_status->setText(QStringLiteral("已重新复制公众号排版，回到编辑器正文按 Ctrl+V 粘贴。"));
}
