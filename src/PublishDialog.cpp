#include "PublishDialog.h"

#include "MdniceFormatter.h"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSettings>
#include <QUrl>
#include <QVBoxLayout>
#include <QWebEngineView>

PublishDialog::PublishDialog(const QString &markdown, const QString &baseDir, QWidget *parent)
    : QDialog(parent)
    , m_markdown(markdown)
    , m_baseDir(baseDir)
{
    setWindowTitle(QStringLiteral("发布中心 — mdnice 排版"));
    setModal(true);
    resize(980, 760);
    setMinimumSize(760, 560);

    QVBoxLayout *layout = new QVBoxLayout(this);
    layout->setContentsMargins(20, 18, 20, 16);
    layout->setSpacing(10);

    QLabel *title = new QLabel(QStringLiteral("一键排版 · 复制到内容平台"), this);
    title->setStyleSheet(QStringLiteral("font-size:18px;font-weight:600;color:#222;"));
    layout->addWidget(title);

    QHBoxLayout *themeRow = new QHBoxLayout;
    themeRow->setSpacing(10);
    QLabel *themeLabel = new QLabel(QStringLiteral("排版主题"), this);
    themeLabel->setStyleSheet(QStringLiteral("color:#666;"));
    m_theme = new QComboBox(this);
    for (const MdniceTheme &theme : MdniceFormatter::themes()) {
        m_theme->addItem(theme.name, theme.id);
        m_theme->setItemData(m_theme->count() - 1, theme.description, Qt::ToolTipRole);
    }
    m_theme->setMinimumWidth(220);
    themeRow->addWidget(themeLabel);
    themeRow->addWidget(m_theme);
    themeRow->addSpacing(10);

    QLabel *accentLabel = new QLabel(QStringLiteral("主题色"), this);
    accentLabel->setStyleSheet(QStringLiteral("color:#666;"));
    m_accentButton = new QPushButton(this);
    m_accentButton->setFixedSize(92, 28);
    m_accentButton->setToolTip(QStringLiteral("点击选择自定义主题色"));
    m_accentReset = new QPushButton(QStringLiteral("跟随主题"), this);
    themeRow->addWidget(accentLabel);
    themeRow->addWidget(m_accentButton);
    themeRow->addWidget(m_accentReset);
    themeRow->addStretch(1);
    layout->addLayout(themeRow);

    QHBoxLayout *styleRow = new QHBoxLayout;
    styleRow->setSpacing(10);
    QLabel *fontLabel = new QLabel(QStringLiteral("字体"), this);
    fontLabel->setStyleSheet(QStringLiteral("color:#666;"));
    m_font = new QComboBox(this);
    m_font->addItem(QStringLiteral("无衬线"), QStringLiteral("sans"));
    m_font->addItem(QStringLiteral("衬线"), QStringLiteral("serif"));
    m_font->addItem(QStringLiteral("等宽"), QStringLiteral("mono"));
    styleRow->addWidget(fontLabel);
    styleRow->addWidget(m_font);

    QLabel *sizeLabel = new QLabel(QStringLiteral("字号"), this);
    sizeLabel->setStyleSheet(QStringLiteral("color:#666;"));
    m_size = new QComboBox(this);
    m_size->addItem(QStringLiteral("更小"), 0);
    m_size->addItem(QStringLiteral("小"), 1);
    m_size->addItem(QStringLiteral("标准"), 2);
    m_size->addItem(QStringLiteral("大"), 3);
    m_size->addItem(QStringLiteral("特大"), 4);
    styleRow->addWidget(sizeLabel);
    styleRow->addWidget(m_size);

    QLabel *codeLabel = new QLabel(QStringLiteral("代码块"), this);
    codeLabel->setStyleSheet(QStringLiteral("color:#666;"));
    m_codeTheme = new QComboBox(this);
    m_codeTheme->addItem(QStringLiteral("深色 · GitHub Dark"), QStringLiteral("dark"));
    m_codeTheme->addItem(QStringLiteral("浅色 · GitHub Light"), QStringLiteral("light"));
    styleRow->addWidget(codeLabel);
    styleRow->addWidget(m_codeTheme);
    styleRow->addSpacing(8);

    m_mobilePreview = new QCheckBox(QStringLiteral("手机预览"), this);
    m_linkRefs = new QCheckBox(QStringLiteral("微信外链转文末引用"), this);
    styleRow->addWidget(m_mobilePreview);
    styleRow->addWidget(m_linkRefs);
    styleRow->addStretch(1);
    layout->addLayout(styleRow);

    QHBoxLayout *codeColorRow = new QHBoxLayout;
    codeColorRow->setSpacing(10);
    QLabel *codeColorLabel = new QLabel(QStringLiteral("代码块配色"), this);
    codeColorLabel->setStyleSheet(QStringLiteral("color:#666;"));
    QLabel *codeBgLabel = new QLabel(QStringLiteral("背景"), this);
    codeBgLabel->setStyleSheet(QStringLiteral("color:#666;"));
    m_codeBgButton = new QPushButton(this);
    m_codeBgButton->setFixedSize(92, 28);
    m_codeBgButton->setToolTip(QStringLiteral("点击选择代码块背景色"));
    QLabel *codeTextLabel = new QLabel(QStringLiteral("文字"), this);
    codeTextLabel->setStyleSheet(QStringLiteral("color:#666;"));
    m_codeTextButton = new QPushButton(this);
    m_codeTextButton->setFixedSize(92, 28);
    m_codeTextButton->setToolTip(QStringLiteral("点击选择代码块文字颜色"));
    m_codeColorReset = new QPushButton(QStringLiteral("跟随代码主题"), this);
    codeColorRow->addWidget(codeColorLabel);
    codeColorRow->addWidget(codeBgLabel);
    codeColorRow->addWidget(m_codeBgButton);
    codeColorRow->addWidget(codeTextLabel);
    codeColorRow->addWidget(m_codeTextButton);
    codeColorRow->addWidget(m_codeColorReset);
    codeColorRow->addStretch(1);
    layout->addLayout(codeColorRow);

    QLabel *platformLabel = new QLabel(QStringLiteral("目标平台（可多选）"), this);
    platformLabel->setStyleSheet(QStringLiteral("color:#666;"));
    layout->addWidget(platformLabel);

    QGridLayout *platformGrid = new QGridLayout;
    platformGrid->setHorizontalSpacing(28);
    platformGrid->setVerticalSpacing(8);
    const QList<Platform> allPlatforms = platforms();
    int index = 0;
    for (const Platform &platform : allPlatforms) {
        QCheckBox *box = new QCheckBox(platform.name, this);
        box->setToolTip(platform.note);
        box->setProperty("platformId", platform.id);
        m_platformChecks.append(box);
        platformGrid->addWidget(box, index / 2, index % 2);
        ++index;
    }
    layout->addLayout(platformGrid);

    m_tip = new QLabel(
        QStringLiteral("会复制排版好的 HTML。微信公众号使用内置发布助手，扫码登录后自动进入图文编辑器；"
                       "其他平台会打开官方编辑页。登录后按 Ctrl+V 粘贴即可，程序不会代替你点击“发布”。"),
        this);
    m_tip->setWordWrap(true);
    m_tip->setStyleSheet(QStringLiteral("color:#777;font-size:12px;line-height:1.6;"));
    layout->addWidget(m_tip);

    // 预览改用 Qt WebEngine，完整渲染圆角、阴影、色彩等 CSS 效果（QTextBrowser 不支持）。
    m_preview = new QWebEngineView(this);
    m_preview->setStyleSheet(
        QStringLiteral("QWebEngineView{border:1px solid #e3e3e3;border-radius:6px;"
                       "background:#fff;}"));
    layout->addWidget(m_preview, 1);

    QHBoxLayout *actions = new QHBoxLayout;
    actions->setSpacing(10);
    QLabel *hint = new QLabel(QStringLiteral("建议先保存文档，再发布当前内容"), this);
    hint->setStyleSheet(QStringLiteral("color:#999;font-size:12px;"));
    actions->addWidget(hint);
    actions->addStretch(1);

    QPushButton *copyButton = new QPushButton(QStringLiteral("仅复制 HTML"), this);
    QPushButton *publishButton = new QPushButton(QStringLiteral("一键发布（复制并打开）"), this);
    publishButton->setDefault(true);
    publishButton->setStyleSheet(
        QStringLiteral("QPushButton{background:#0f4c81;color:#fff;border:none;border-radius:4px;"
                       "padding:8px 16px;font-weight:600;}"
                       "QPushButton:hover{background:#0b3d6b;}"));
    QPushButton *cancelButton = new QPushButton(QStringLiteral("取消"), this);
    actions->addWidget(copyButton);
    actions->addWidget(cancelButton);
    actions->addWidget(publishButton);
    layout->addLayout(actions);

    loadSettings();

    connect(m_theme, &QComboBox::currentIndexChanged, this, [this](int) {
        updateAccentButton();
        refreshPreview();
    });
    connect(m_font, &QComboBox::currentIndexChanged, this, [this](int) { refreshPreview(); });
    connect(m_size, &QComboBox::currentIndexChanged, this, [this](int) { refreshPreview(); });
    connect(m_codeTheme, &QComboBox::currentIndexChanged, this, [this](int) {
        updateCodeColorButtons();
        refreshPreview();
    });
    connect(m_mobilePreview, &QCheckBox::toggled, this, [this](bool enabled) {
        m_preview->setMaximumWidth(enabled ? 430 : 16777215);
        refreshPreview();
    });
    connect(m_linkRefs, &QCheckBox::toggled, this, [this](bool) { refreshPreview(); });
    connect(m_accentButton, &QPushButton::clicked, this, &PublishDialog::chooseAccent);
    connect(m_accentReset, &QPushButton::clicked, this, &PublishDialog::resetAccent);
    connect(m_codeBgButton, &QPushButton::clicked, this, &PublishDialog::chooseCodeBg);
    connect(m_codeTextButton, &QPushButton::clicked, this, &PublishDialog::chooseCodeText);
    connect(m_codeColorReset, &QPushButton::clicked, this, &PublishDialog::resetCodeColors);
    connect(copyButton, &QPushButton::clicked, this, &PublishDialog::copyHtml);
    connect(publishButton, &QPushButton::clicked, this, &PublishDialog::publish);
    connect(cancelButton, &QPushButton::clicked, this, &QDialog::reject);

    updateAccentButton();
    updateCodeColorButtons();
    refreshPreview();
}

QList<PublishDialog::Platform> PublishDialog::platforms()
{
    return {
        {QStringLiteral("wechat"), QStringLiteral("微信公众号"),
         QStringLiteral("https://mp.weixin.qq.com/"),
         QStringLiteral("在应用内打开公众号后台，扫码登录后自动进入图文编辑器。")},
        {QStringLiteral("zhihu"), QStringLiteral("知乎"),
         QStringLiteral("https://zhuanlan.zhihu.com/write"),
         QStringLiteral("打开知乎专栏编辑器，粘贴后继续编辑。")},
        {QStringLiteral("juejin"), QStringLiteral("掘金"),
         QStringLiteral("https://juejin.cn/editor/drafts/new"),
         QStringLiteral("打开掘金文章编辑器。")},
        {QStringLiteral("csdn"), QStringLiteral("CSDN"),
         QStringLiteral("https://mp.csdn.net/mp_blog/creation/editor"),
         QStringLiteral("打开 CSDN 创作中心编辑器。")},
        {QStringLiteral("jianshu"), QStringLiteral("简书"),
         QStringLiteral("https://www.jianshu.com/writer"),
         QStringLiteral("打开简书编辑器。")},
        {QStringLiteral("xiaohongshu"), QStringLiteral("小红书"),
         QStringLiteral("https://creator.xiaohongshu.com/publish/publish"),
         QStringLiteral("打开小红书创作服务平台；小红书对 HTML 支持有限，建议用纯文本再配图。")}
    };
}

QString PublishDialog::themeId() const
{
    return m_theme ? m_theme->currentData().toString() : MdniceFormatter::defaultThemeId();
}

MdniceOptions PublishDialog::options() const
{
    MdniceOptions options;
    options.themeId = themeId();
    options.accent = m_accent;
    options.fontFamily = m_font ? m_font->currentData().toString() : QStringLiteral("sans");
    options.fontScale = m_size ? m_size->currentData().toInt() : 2;
    options.codeTheme =
        m_codeTheme ? m_codeTheme->currentData().toString() : QStringLiteral("dark");
    options.codeBg = m_codeBg;
    options.codeText = m_codeText;
    options.convertExternalLinks = m_linkRefs && m_linkRefs->isChecked();
    options.embedLocalImages = true;
    return options;
}

QString PublishDialog::html() const
{
    return MdniceFormatter::render(m_markdown, options(), m_baseDir,
                                   MdniceFormatter::WeChat);
}

QStringList PublishDialog::selectedPlatforms() const
{
    QStringList ids;
    for (QCheckBox *box : m_platformChecks) {
        if (box->isChecked())
            ids << box->property("platformId").toString();
    }
    return ids;
}

void PublishDialog::loadSettings()
{
    QSettings settings;
    const QString savedTheme =
        settings.value(QStringLiteral("publish/theme"), MdniceFormatter::defaultThemeId()).toString();
    const int themeIndex = m_theme->findData(savedTheme);
    m_theme->setCurrentIndex(themeIndex >= 0 ? themeIndex : 0);

    const int fontIndex =
        m_font->findData(settings.value(QStringLiteral("publish/font"), QStringLiteral("sans")).toString());
    m_font->setCurrentIndex(fontIndex >= 0 ? fontIndex : 0);
    const int sizeIndex =
        m_size->findData(settings.value(QStringLiteral("publish/fontScale"), 2).toInt());
    m_size->setCurrentIndex(sizeIndex >= 0 ? sizeIndex : 2);
    const int codeIndex = m_codeTheme->findData(
        settings.value(QStringLiteral("publish/codeTheme"), QStringLiteral("dark")).toString());
    m_codeTheme->setCurrentIndex(codeIndex >= 0 ? codeIndex : 0);

    m_linkRefs->setChecked(settings.value(QStringLiteral("publish/linkRefs"), true).toBool());
    m_mobilePreview->setChecked(settings.value(QStringLiteral("publish/mobilePreview"), false).toBool());
    m_preview->setMaximumWidth(m_mobilePreview->isChecked() ? 430 : 16777215);

    m_accent = settings.value(QStringLiteral("publish/accent")).toString();
    m_codeBg = settings.value(QStringLiteral("publish/codeBg")).toString();
    m_codeText = settings.value(QStringLiteral("publish/codeText")).toString();

    const QStringList savedPlatforms =
        settings.value(QStringLiteral("publish/platforms")).toStringList();
    for (QCheckBox *box : m_platformChecks) {
        const QString id = box->property("platformId").toString();
        box->setChecked(savedPlatforms.isEmpty()
                            ? (id == QStringLiteral("wechat") || id == QStringLiteral("zhihu"))
                            : savedPlatforms.contains(id));
    }
}

void PublishDialog::saveSettings()
{
    QSettings settings;
    settings.setValue(QStringLiteral("publish/theme"), themeId());
    settings.setValue(QStringLiteral("publish/font"), m_font->currentData().toString());
    settings.setValue(QStringLiteral("publish/fontScale"), m_size->currentData().toInt());
    settings.setValue(QStringLiteral("publish/codeTheme"), m_codeTheme->currentData().toString());
    settings.remove(QStringLiteral("publish/codeLineNumbers"));
    settings.setValue(QStringLiteral("publish/linkRefs"), m_linkRefs->isChecked());
    settings.setValue(QStringLiteral("publish/mobilePreview"), m_mobilePreview->isChecked());
    settings.setValue(QStringLiteral("publish/accent"), m_accent);
    settings.setValue(QStringLiteral("publish/codeBg"), m_codeBg);
    settings.setValue(QStringLiteral("publish/codeText"), m_codeText);
    const QStringList selected = selectedPlatforms();
    if (!selected.isEmpty())
        settings.setValue(QStringLiteral("publish/platforms"), selected);
}

void PublishDialog::styleColorButton(QPushButton *button, const QString &color)
{
    if (!button)
        return;
    const QColor parsed(color);
    const QString foreground = parsed.lightness() > 160 ? QStringLiteral("#111111")
                                                        : QStringLiteral("#ffffff");
    button->setText(parsed.isValid() ? parsed.name() : color);
    button->setStyleSheet(
        QStringLiteral("QPushButton{background:%1;color:%2;border:1px solid %1;"
                       "border-radius:4px;font-size:11px;font-weight:600;}")
            .arg(color, foreground));
}

void PublishDialog::updateAccentButton()
{
    if (!m_accentButton)
        return;
    const QString effective = m_accent.isEmpty()
                                  ? MdniceFormatter::themeById(themeId()).accent
                                  : m_accent;
    styleColorButton(m_accentButton, effective);
}

void PublishDialog::updateCodeColorButtons()
{
    const MdniceCodeColors colors = MdniceFormatter::codeColors(options());
    styleColorButton(m_codeBgButton, colors.background);
    styleColorButton(m_codeTextButton, colors.text);
}

void PublishDialog::chooseAccent()
{
    const QString current = m_accent.isEmpty()
                                ? MdniceFormatter::themeById(themeId()).accent
                                : m_accent;
    const QColor color = QColorDialog::getColor(QColor(current), this,
                                                QStringLiteral("选择主题色"));
    if (!color.isValid())
        return;
    m_accent = color.name();
    updateAccentButton();
    refreshPreview();
}

void PublishDialog::resetAccent()
{
    m_accent.clear();
    updateAccentButton();
    refreshPreview();
}

void PublishDialog::chooseCodeBg()
{
    const MdniceCodeColors current = MdniceFormatter::codeColors(options());
    const QColor color = QColorDialog::getColor(QColor(current.background), this,
                                                QStringLiteral("选择代码块背景色"));
    if (!color.isValid())
        return;
    m_codeBg = color.name();
    m_codeText.clear(); // 背景变了，文字色交回自动对比，避免新背景下看不清
    updateCodeColorButtons();
    refreshPreview();
}

void PublishDialog::chooseCodeText()
{
    const MdniceCodeColors current = MdniceFormatter::codeColors(options());
    const QColor color = QColorDialog::getColor(QColor(current.text), this,
                                                QStringLiteral("选择代码块文字颜色"));
    if (!color.isValid())
        return;
    m_codeText = color.name();
    updateCodeColorButtons();
    refreshPreview();
}

void PublishDialog::resetCodeColors()
{
    m_codeBg.clear();
    m_codeText.clear();
    updateCodeColorButtons();
    refreshPreview();
}

void PublishDialog::refreshPreview()
{
    if (!m_preview)
        return;
    const QString html = MdniceFormatter::render(m_markdown, options(), m_baseDir,
                                                 MdniceFormatter::WeChat);
    const QString page = QStringLiteral(
        "<!doctype html><html><head><meta charset=\"utf-8\"><style>"
        "html,body{margin:0;padding:16px 18px;background:#ffffff;}"
        "body{font-family:'Microsoft YaHei','PingFang SC',sans-serif;}"
        "img{max-width:100%;height:auto;}"
        "</style></head><body>%1</body></html>").arg(html);
    QString basePath = m_baseDir;
    if (!basePath.isEmpty() && !basePath.endsWith(QLatin1Char('/'))
        && !basePath.endsWith(QLatin1Char('\\')))
        basePath += QLatin1Char('/');
    const QUrl baseUrl = basePath.isEmpty() ? QUrl() : QUrl::fromLocalFile(basePath);
    m_preview->setHtml(page, baseUrl);
}

void PublishDialog::copyHtml()
{
    m_copyOnly = true;
    saveSettings();
    accept();
}

void PublishDialog::publish()
{
    if (selectedPlatforms().isEmpty()) {
        m_tip->setText(QStringLiteral("请至少选择一个目标平台。"));
        m_tip->setStyleSheet(QStringLiteral("color:#b42318;font-size:12px;"));
        return;
    }
    m_copyOnly = false;
    saveSettings();
    accept();
}
