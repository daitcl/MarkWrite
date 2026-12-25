#include "PreferencesPage.h"

#include "CloudSync.h"
#include "ImageUploader.h"
#include "Theme.h"

#include <QApplication>
#include <QAbstractButton>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDesktopServices>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontComboBox>
#include <QFontDatabase>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollArea>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QTcpSocket>
#include <QToolButton>
#include <QUrl>
#include <QVBoxLayout>

namespace {

QLabel *pageTitle(const QString &text, QWidget *parent)
{
    QLabel *label = new QLabel(text, parent);
    label->setObjectName(QStringLiteral("prefsPageTitle"));
    return label;
}

QLabel *pageNote(const QString &text, QWidget *parent)
{
    QLabel *label = new QLabel(text, parent);
    label->setWordWrap(true);
    label->setStyleSheet(QStringLiteral("color:#888; font-size:12px; padding-top:2px;"));
    return label;
}

void configureForm(QGridLayout *form)
{
    form->setColumnMinimumWidth(0, 150);
    form->setColumnStretch(1, 1);
    form->setHorizontalSpacing(24);
    form->setVerticalSpacing(12);
    form->setContentsMargins(0, 8, 0, 0);
}

} // namespace

PreferencesPage::PreferencesPage(QWidget *parent)
    : QWidget(parent)
{
    setObjectName(QStringLiteral("preferencesPage"));
    setAutoFillBackground(true);
    setFocusPolicy(Qt::StrongFocus);
    setStyleSheet(QStringLiteral(
        "QWidget#preferencesPage { background: #ffffff; }"
        "QWidget#prefsTopBar { background: #ffffff; border-bottom: 1px solid #e7e7e7; }"
        "QLabel#prefsTopTitle { color: #222; font-size: 15px; font-weight: 600; }"
        "QWidget#prefsSidebar { background: #f7f7f7; border-right: 1px solid #e7e7e7; }"
        "QLineEdit#prefsSearch { background: #fff; border: 1px solid #cfcfcf; border-radius: 3px;"
        " padding: 5px 8px; color: #333; }"
        "QPushButton#prefsNav { text-align: left; border: none; background: transparent;"
        " color: #444; font-size: 13px; padding: 7px 14px; }"
        "QPushButton#prefsNav:checked { background: #dedede; color: #111; font-weight: 600; }"
        "QPushButton#prefsNav:hover:!checked { background: #ededed; }"
        "QToolButton#prefsClose { border: none; background: transparent; color: #666; font-size: 18px; }"
        "QToolButton#prefsClose:hover { background: #efefef; color: #111; }"
        "QLabel#prefsPageTitle { color: #222; font-size: 20px; font-weight: 600; }"
        "QWidget#prefsContentPage { background: #ffffff; }"
        "QScrollArea#prefsScroll { background: #ffffff; border: none; }"
        "QFrame#prefsLine { color: #e5e5e5; }"));

    QVBoxLayout *root = new QVBoxLayout(this);
    root->setContentsMargins(0, 0, 0, 0);
    root->setSpacing(0);

    // Typora-style title bar inside the page, not a separate window.
    QWidget *topBar = new QWidget(this);
    topBar->setObjectName(QStringLiteral("prefsTopBar"));
    topBar->setFixedHeight(46);
    QHBoxLayout *topLayout = new QHBoxLayout(topBar);
    topLayout->setContentsMargins(20, 0, 10, 0);
    topLayout->setSpacing(8);
    QLabel *topTitle = new QLabel(QStringLiteral("偏好设置"), topBar);
    topTitle->setObjectName(QStringLiteral("prefsTopTitle"));
    topLayout->addWidget(topTitle);
    topLayout->addStretch(1);
    QToolButton *closeButton = new QToolButton(topBar);
    closeButton->setObjectName(QStringLiteral("prefsClose"));
    closeButton->setText(QStringLiteral("✕"));
    closeButton->setToolTip(QStringLiteral("关闭偏好设置"));
    closeButton->setFixedSize(34, 32);
    closeButton->setFocusPolicy(Qt::NoFocus);
    topLayout->addWidget(closeButton);
    root->addWidget(topBar);

    QWidget *body = new QWidget(this);
    QHBoxLayout *bodyLayout = new QHBoxLayout(body);
    bodyLayout->setContentsMargins(0, 0, 0, 0);
    bodyLayout->setSpacing(0);

    QWidget *sidebar = new QWidget(body);
    sidebar->setObjectName(QStringLiteral("prefsSidebar"));
    sidebar->setFixedWidth(240);
    QVBoxLayout *sidebarLayout = new QVBoxLayout(sidebar);
    sidebarLayout->setContentsMargins(20, 18, 20, 16);
    sidebarLayout->setSpacing(14);

    m_search = new QLineEdit(sidebar);
    m_search->setObjectName(QStringLiteral("prefsSearch"));
    m_search->setPlaceholderText(QStringLiteral("查找…"));
    m_search->setClearButtonEnabled(true);
    m_search->setFixedHeight(30);
    sidebarLayout->addWidget(m_search);

    m_navGroup = new QButtonGroup(this);
    m_navGroup->setExclusive(true);
    m_navLayout = new QVBoxLayout;
    m_navLayout->setContentsMargins(0, 0, 0, 0);
    m_navLayout->setSpacing(2);
    sidebarLayout->addLayout(m_navLayout);
    sidebarLayout->addStretch(1);

    m_pages = new QStackedWidget(body);
    bodyLayout->addWidget(sidebar);
    bodyLayout->addWidget(m_pages, 1);
    root->addWidget(body, 1);

    addNavigationPage(buildFilePage(), QStringLiteral("文件"));
    addNavigationPage(buildEditorPage(), QStringLiteral("编辑器"));
    addNavigationPage(buildImagePage(), QStringLiteral("图像"));
    addNavigationPage(buildMarkdownPage(), QStringLiteral("Markdown"));
    addNavigationPage(buildExportPage(), QStringLiteral("导出"));
    addNavigationPage(buildAppearancePage(), QStringLiteral("外观"));
    addNavigationPage(buildGeneralPage(), QStringLiteral("通用"));
    addNavigationPage(buildCloudPage(), QStringLiteral("云端版本历史"));

    m_navButtons.first()->setChecked(true);
    m_pages->setCurrentIndex(0);

    connect(m_navGroup, &QButtonGroup::idClicked, m_pages, &QStackedWidget::setCurrentIndex);
    connect(m_search, &QLineEdit::textChanged, this,
            [this](const QString &text) { filterNavigation(text); });
    connect(closeButton, &QToolButton::clicked, this, &PreferencesPage::closeRequested);

    QShortcut *escape = new QShortcut(QKeySequence(Qt::Key_Escape), this);
    escape->setContext(Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, &PreferencesPage::closeRequested);

    connect(m_autosaveEnabled, &QCheckBox::toggled, this, [this](bool enabled) {
        m_autosave->setEnabled(enabled);
        emitChanged();
    });
    connect(m_font, &QFontComboBox::currentFontChanged, this,
            [this](const QFont &) { emitChanged(); });
    connect(m_size, &QSpinBox::valueChanged, this, [this](int) { emitChanged(); });
    connect(m_lineNumbers, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_indent, &QComboBox::currentIndexChanged, this, [this](int) { emitChanged(); });
    connect(m_alignIndent, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_matchBrackets, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_spellLanguage, &QComboBox::currentIndexChanged, this, [this](int) { emitChanged(); });
    if (m_newlineGroup)
        connect(m_newlineGroup, &QButtonGroup::idClicked, this, [this](int) { emitChanged(); });
    connect(m_zoom, &QComboBox::currentIndexChanged, this, [this](int) { emitChanged(); });
    connect(m_ctrlWheelZoom, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_readingSpeed, &QSpinBox::valueChanged, this, [this](int) { emitChanged(); });
    connect(m_typewriter, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_focusMode, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_showStatusBar, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_autosave, &QSpinBox::valueChanged, this, [this](int) { emitChanged(); });
    connect(m_restore, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_rememberRecent, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_imagePreferRelative, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_imageAddDotSlash, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_imageEscapeUrl, &QCheckBox::toggled, this, [this](bool) { emitChanged(); });
    connect(m_imageLocalFolder, &QLineEdit::textChanged, this,
            [this](const QString &) { emitChanged(); });
    connect(m_imageCliPath, &QLineEdit::textChanged, this,
            [this](const QString &) { emitChanged(); });
    connect(m_imageAppPath, &QLineEdit::textChanged, this,
            [this](const QString &) { emitChanged(); });

    m_loading = false;
}

void PreferencesPage::addNavigationPage(QWidget *page, const QString &label)
{
    QPushButton *button = new QPushButton(label, this);
    button->setObjectName(QStringLiteral("prefsNav"));
    button->setCheckable(true);
    button->setFocusPolicy(Qt::NoFocus);
    button->setCursor(Qt::PointingHandCursor);
    button->setFixedHeight(36);
    button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_navGroup->addButton(button, m_pages->count());
    m_navLayout->addWidget(button);
    m_navButtons.append(button);
    m_pages->addWidget(wrapPage(page));
}

QScrollArea *PreferencesPage::wrapPage(QWidget *page)
{
    QScrollArea *scroll = new QScrollArea(this);
    scroll->setObjectName(QStringLiteral("prefsScroll"));
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(page);
    return scroll;
}

QWidget *PreferencesPage::makePage(const QString &title, QGridLayout **formOut,
                                  QVBoxLayout **layoutOut)
{
    QWidget *page = new QWidget(this);
    page->setObjectName(QStringLiteral("prefsContentPage"));
    page->setAutoFillBackground(true);
    QPalette palette = page->palette();
    palette.setColor(QPalette::Window, QColor(QStringLiteral("#ffffff")));
    page->setPalette(palette);

    QVBoxLayout *layout = new QVBoxLayout(page);
    layout->setContentsMargins(48, 34, 48, 32);
    layout->setSpacing(12);
    layout->addWidget(pageTitle(title, page));

    QGridLayout *form = new QGridLayout;
    configureForm(form);
    layout->addLayout(form);

    if (formOut)
        *formOut = form;
    if (layoutOut)
        *layoutOut = layout;
    return page;
}

void PreferencesPage::addRow(QGridLayout *form, int &row, const QString &labelText,
                             QWidget *field, const QString &note)
{
    if (labelText.isEmpty()) {
        form->addWidget(field, row, 1);
        ++row;
        return;
    }

    QLabel *label = new QLabel(labelText, field->parentWidget());
    label->setStyleSheet(QStringLiteral("font-weight:600; color:#333;"));
    form->addWidget(label, row, 0, Qt::AlignLeft | Qt::AlignVCenter);

    if (note.isEmpty()) {
        form->addWidget(field, row, 1);
    } else {
        QWidget *box = new QWidget(field->parentWidget());
        QVBoxLayout *boxLayout = new QVBoxLayout(box);
        boxLayout->setContentsMargins(0, 0, 0, 0);
        boxLayout->setSpacing(4);
        boxLayout->addWidget(field);
        boxLayout->addWidget(pageNote(note, box));
        form->addWidget(box, row, 1);
    }
    ++row;
}

QLabel *PreferencesPage::makeSectionTitle(const QString &text, QWidget *parent)
{
    QLabel *label = new QLabel(text, parent);
    label->setStyleSheet(QStringLiteral("font-weight:600; color:#333; padding-top:8px;"));
    return label;
}

QFrame *PreferencesPage::makeSectionLine(QWidget *parent)
{
    QFrame *line = new QFrame(parent);
    line->setObjectName(QStringLiteral("prefsLine"));
    line->setFrameShape(QFrame::HLine);
    line->setFrameShadow(QFrame::Plain);
    return line;
}

QWidget *PreferencesPage::buildFilePage()
{
    QGridLayout *form = nullptr;
    QVBoxLayout *layout = nullptr;
    QWidget *page = makePage(QStringLiteral("文件"), &form, &layout);
    layout->insertWidget(1, pageNote(QStringLiteral("部分选项在下次启动 MarkWrite 后生效。"), page));

    int row = 0;
    form->addWidget(makeSectionTitle(QStringLiteral("保存 & 恢复"), page), row, 0, 1, 2);
    ++row;

    m_autosaveEnabled = new QCheckBox(QStringLiteral("启用自动保存"), page);
    m_autosave = new QSpinBox(page);
    m_autosave->setRange(1, 120);
    m_autosave->setSuffix(QStringLiteral(" 分钟"));
    m_autosave->setValue(5);
    m_autosave->setEnabled(false);
    m_autosave->setMaximumWidth(130);
    QWidget *autosaveRow = new QWidget(page);
    QHBoxLayout *autosaveLayout = new QHBoxLayout(autosaveRow);
    autosaveLayout->setContentsMargins(0, 0, 0, 0);
    autosaveLayout->setSpacing(10);
    autosaveLayout->addWidget(m_autosaveEnabled);
    autosaveLayout->addWidget(m_autosave);
    autosaveLayout->addStretch(1);
    addRow(form, row, QStringLiteral("自动保存"), autosaveRow,
           QStringLiteral("未保存的修改会按间隔写入磁盘，关闭程序时仍会提示保存。"));

    m_restore = new QCheckBox(QStringLiteral("启动时恢复上次打开的文档和未保存内容"), page);
    addRow(form, row, QStringLiteral("启动"), m_restore);

    form->addWidget(makeSectionLine(page), row, 0, 1, 2);
    ++row;
    form->addWidget(makeSectionTitle(QStringLiteral("最近使用的文件"), page), row, 0, 1, 2);
    ++row;

    m_rememberRecent = new QCheckBox(QStringLiteral("记录最近打开的文件（最多 8 个）"), page);
    QPushButton *clearRecent = new QPushButton(QStringLiteral("清空最近记录"), page);
    QWidget *recentRow = new QWidget(page);
    QHBoxLayout *recentLayout = new QHBoxLayout(recentRow);
    recentLayout->setContentsMargins(0, 0, 0, 0);
    recentLayout->setSpacing(10);
    recentLayout->addWidget(m_rememberRecent);
    recentLayout->addWidget(clearRecent);
    recentLayout->addStretch(1);
    connect(clearRecent, &QPushButton::clicked, this,
            [this]() { emit clearRecentRequested(); });
    addRow(form, row, QStringLiteral("最近打开"), recentRow,
           QStringLiteral("关闭记录不会删除任何文件；清空只移除菜单里的历史项。"));

    layout->addStretch(1);
    return page;
}

QWidget *PreferencesPage::buildEditorPage()
{
    QGridLayout *form = nullptr;
    QVBoxLayout *layout = nullptr;
    QWidget *page = makePage(QStringLiteral("编辑器"), &form, &layout);
    layout->insertWidget(1, pageNote(QStringLiteral("字体、字号和显示选项会立即应用到所有标签页；缩进和换行符只影响之后写入的文本。"), page));

    int row = 0;
    m_font = new QFontComboBox(page);
    m_font->setEditable(false);
    m_font->setMaximumWidth(430);
    addRow(form, row, QStringLiteral("字体"), m_font);

    m_size = new QSpinBox(page);
    m_size->setRange(8, 36);
    m_size->setSuffix(QStringLiteral(" pt"));
    m_size->setValue(12);
    m_size->setMaximumWidth(120);
    addRow(form, row, QStringLiteral("字号"), m_size);

    m_lineNumbers = new QCheckBox(QStringLiteral("在源码模式显示行号"), page);
    addRow(form, row, QStringLiteral("行号"), m_lineNumbers);

    form->addWidget(makeSectionLine(page), row, 0, 1, 2);
    ++row;
    form->addWidget(makeSectionTitle(QStringLiteral("缩进与符号"), page), row, 0, 1, 2);
    ++row;

    m_indent = new QComboBox(page);
    m_indent->addItem(QStringLiteral("2 个空格"), 2);
    m_indent->addItem(QStringLiteral("4 个空格"), 4);
    m_indent->setMaximumWidth(180);
    m_alignIndent = new QCheckBox(QStringLiteral("对齐缩进"), page);
    QWidget *indentRow = new QWidget(page);
    QHBoxLayout *indentLayout = new QHBoxLayout(indentRow);
    indentLayout->setContentsMargins(0, 0, 0, 0);
    indentLayout->setSpacing(16);
    indentLayout->addWidget(m_indent);
    indentLayout->addWidget(m_alignIndent);
    indentLayout->addStretch(1);
    addRow(form, row, QStringLiteral("默认缩进"), indentRow,
           QStringLiteral("源码模式按 Tab 插入空格；列表和引用缩进使用同一宽度。"));

    m_matchBrackets = new QCheckBox(QStringLiteral("匹配括号、引号和反引号"), page);
    addRow(form, row, QStringLiteral("成对符号"), m_matchBrackets,
           QStringLiteral("输入左括号时自动补右括号；再输入右括号或退格时成对处理。"));

    form->addWidget(makeSectionLine(page), row, 0, 1, 2);
    ++row;
    form->addWidget(makeSectionTitle(QStringLiteral("输入与保存"), page), row, 0, 1, 2);
    ++row;

    QWidget *newlineRow = new QWidget(page);
    QHBoxLayout *newlineLayout = new QHBoxLayout(newlineRow);
    newlineLayout->setContentsMargins(0, 0, 0, 0);
    newlineLayout->setSpacing(22);
    QRadioButton *lf = new QRadioButton(QStringLiteral("LF (Unix Style)"), newlineRow);
    QRadioButton *crlf = new QRadioButton(QStringLiteral("CRLF (Windows Style)"), newlineRow);
    lf->setProperty("newline", QStringLiteral("LF"));
    crlf->setProperty("newline", QStringLiteral("CRLF"));
    crlf->setChecked(true);
    m_newlineGroup = new QButtonGroup(this);
    m_newlineGroup->addButton(lf, 0);
    m_newlineGroup->addButton(crlf, 1);
    newlineLayout->addWidget(lf);
    newlineLayout->addWidget(crlf);
    newlineLayout->addStretch(1);
    addRow(form, row, QStringLiteral("默认换行符"), newlineRow,
           QStringLiteral("只影响 MarkWrite 写文件；读入时统一转成 LF，编辑内容不变。"));

    m_spellLanguage = new QComboBox(page);
    m_spellLanguage->addItem(QStringLiteral("自动检测语言"), QStringLiteral("auto"));
    m_spellLanguage->addItem(QStringLiteral("不使用拼写检查"), QStringLiteral("off"));
    m_spellLanguage->addItem(QStringLiteral("English (US)"), QStringLiteral("en_US"));
    m_spellLanguage->setMaximumWidth(320);
    addRow(form, row, QStringLiteral("拼写检查"), m_spellLanguage,
           QStringLiteral("随包附带的 Hunspell 词典是 en_US；其他语言需要额外词典文件。"));

    form->addWidget(makeSectionLine(page), row, 0, 1, 2);
    ++row;
    form->addWidget(makeSectionTitle(QStringLiteral("书写模式"), page), row, 0, 1, 2);
    ++row;

    m_typewriter = new QCheckBox(QStringLiteral("在打字机模式下，始终保证光标在屏幕中间"), page);
    addRow(form, row, QStringLiteral("打字机模式"), m_typewriter,
           QStringLiteral("适合长时间连续写作，滚动时视线更稳定。"));

    m_focusMode = new QCheckBox(QStringLiteral("专注模式：高亮当前段落，弱化其他内容"), page);
    addRow(form, row, QStringLiteral("专注模式"), m_focusMode);

    QPushButton *disableModes = new QPushButton(QStringLiteral("关闭打字机模式 / 专注模式"), page);
    addRow(form, row, QString(), disableModes);
    connect(disableModes, &QPushButton::clicked, this, [this]() {
        m_typewriter->setChecked(false);
        m_focusMode->setChecked(false);
    });

    layout->addStretch(1);
    return page;
}

QWidget *PreferencesPage::buildImagePage()
{
    QGridLayout *form = nullptr;
    QVBoxLayout *layout = nullptr;
    QWidget *page = makePage(QStringLiteral("图像"), &form, &layout);
    layout->insertWidget(1, pageNote(QStringLiteral("粘贴或插入图片时，先按下列规则处理路径，再决定是否上传图床。"), page));

    int row = 0;
    m_imageMode = new QComboBox(page);
    m_imageMode->addItem(QStringLiteral("自动（检测 PicGo-Core / PicGo 应用）"),
                         QStringLiteral("auto"));
    m_imageMode->addItem(QStringLiteral("上传到图床：PicGo-Core / picgo-cli"),
                         QStringLiteral("picgo-cli"));
    m_imageMode->addItem(QStringLiteral("上传到图床：PicGo 应用（本机 36677 端口）"),
                         QStringLiteral("picgo"));
    m_imageMode->addItem(QStringLiteral("仅保存到本地文件夹"),
                         QStringLiteral("local"));
    m_imageMode->setMaximumWidth(620);
    addRow(form, row, QStringLiteral("插入图片时…"), m_imageMode,
           QStringLiteral("自动模式会在检测到 PicGo 时上传图床；上传失败会自动回退到本地保存。"));

    form->addWidget(makeSectionLine(page), row, 0, 1, 2);
    ++row;
    form->addWidget(makeSectionTitle(QStringLiteral("图片语法偏好"), page), row, 0, 1, 2);
    ++row;

    m_imagePreferRelative = new QCheckBox(QStringLiteral("优先使用相对路径"), page);
    m_imagePreferRelative->setChecked(true);
    addRow(form, row, QString(), m_imagePreferRelative);
    m_imageAddDotSlash = new QCheckBox(QStringLiteral("为相对路径添加 ./"), page);
    addRow(form, row, QString(), m_imageAddDotSlash);
    m_imageEscapeUrl = new QCheckBox(QStringLiteral("插入时自动转义图片 URL"), page);
    addRow(form, row, QString(), m_imageEscapeUrl);

    form->addWidget(makeSectionLine(page), row, 0, 1, 2);
    ++row;
    form->addWidget(makeSectionTitle(QStringLiteral("上传服务设定"), page), row, 0, 1, 2);
    ++row;

    QGridLayout *serviceForm = new QGridLayout;
    configureForm(serviceForm);
    layout->addLayout(serviceForm);
    int serviceRow = 0;
    m_imageService = new QComboBox(page);
    m_imageService->addItem(QStringLiteral("自动检测"), QStringLiteral("auto"));
    m_imageService->addItem(QStringLiteral("PicGo-Core (command line)"),
                            QStringLiteral("picgo-cli"));
    m_imageService->addItem(QStringLiteral("PicGo 应用（本机 36677 端口）"),
                            QStringLiteral("picgo"));
    m_imageService->setMaximumWidth(620);
    addRow(serviceForm, serviceRow, QStringLiteral("上传服务"), m_imageService);

    m_imageCliPath = new QLineEdit(page);
    m_imageCliPath->setPlaceholderText(QStringLiteral("留空自动检测；例如 Typora 自带的 picgo.exe"));
    m_imageAppPath = new QLineEdit(page);
    m_imageAppPath->setPlaceholderText(QStringLiteral("留空自动检测（例如 PicGo.exe）"));
    m_imageLocalFolder = new QLineEdit(page);
    m_imageLocalFolder->setPlaceholderText(
        QStringLiteral("留空保存到文档旁的 assets；可填绝对路径或相对路径"));

    auto makePathRow = [this](QLineEdit *edit, bool chooseDirectory,
                              const QString &caption) -> QWidget * {
        QWidget *rowWidget = new QWidget(this);
        QHBoxLayout *rowLayout = new QHBoxLayout(rowWidget);
        rowLayout->setContentsMargins(0, 0, 0, 0);
        rowLayout->setSpacing(6);
        rowLayout->addWidget(edit, 1);
        QPushButton *browse = new QPushButton(QStringLiteral("浏览…"), rowWidget);
        rowLayout->addWidget(browse);
        connect(browse, &QPushButton::clicked, this,
                [this, edit, chooseDirectory, caption]() {
            const QString path = chooseDirectory
                ? QFileDialog::getExistingDirectory(this, caption, edit->text())
                : QFileDialog::getOpenFileName(this, caption, edit->text(),
                                               QStringLiteral("可执行文件 (*.exe);;所有文件 (*)"));
            if (!path.isEmpty())
                edit->setText(QDir::toNativeSeparators(path));
        });
        return rowWidget;
    };

    addRow(serviceForm, serviceRow, QStringLiteral("PicGo-Core 路径"),
           makePathRow(m_imageCliPath, false, QStringLiteral("选择 picgo.exe")));
    addRow(serviceForm, serviceRow, QStringLiteral("PicGo 应用路径"),
           makePathRow(m_imageAppPath, false, QStringLiteral("选择 PicGo.exe")));
    addRow(serviceForm, serviceRow, QStringLiteral("本地图片文件夹"),
           makePathRow(m_imageLocalFolder, true, QStringLiteral("选择本地图片文件夹")));

    QHBoxLayout *actionRow = new QHBoxLayout;
    actionRow->setContentsMargins(0, 6, 0, 0);
    actionRow->setSpacing(8);
    m_imageValidate = new QPushButton(QStringLiteral("验证图片上传选项"), page);
    QPushButton *downloadButton = new QPushButton(QStringLiteral("下载或更新"), page);
    QPushButton *helpButton = new QPushButton(QStringLiteral("说明"), page);
    QPushButton *configButton = new QPushButton(QStringLiteral("打开配置文件"), page);
    actionRow->addWidget(m_imageValidate);
    actionRow->addWidget(downloadButton);
    actionRow->addWidget(helpButton);
    actionRow->addWidget(configButton);
    actionRow->addStretch(1);
    layout->addLayout(actionRow);

    m_imageStatus = new QLabel(page);
    m_imageStatus->setWordWrap(true);
    m_imageStatus->setStyleSheet(QStringLiteral("color:#888; padding:2px 0;"));
    layout->addWidget(m_imageStatus);

    layout->addWidget(pageNote(
        QStringLiteral("PicGo-Core 使用 ~/.picgo/config.json 配置图床；PicGo 应用通过本机 36677 "
                       "端口通信。验证按钮只检查可执行文件、配置文件和端口，不会上传测试图片。"),
        page));

    connect(m_imageMode, &QComboBox::currentIndexChanged, this,
            [this](int) {
                syncImageControls();
                fillDetectedImagePaths();
                emitChanged();
            });
    connect(m_imageService, &QComboBox::currentIndexChanged, this,
            [this](int) {
                if (m_loading)
                    return;
                if (m_imageMode->currentData().toString() == QStringLiteral("local"))
                    return;
                const QString service = m_imageService->currentData().toString();
                const int index = m_imageMode->findData(service);
                if (index >= 0)
                    m_imageMode->setCurrentIndex(index);
            });
    connect(m_imageValidate, &QPushButton::clicked, this,
            [this]() { validateImageUpload(); });
    connect(downloadButton, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://github.com/Molunerfinn/PicGo/releases")));
    });
    connect(helpButton, &QPushButton::clicked, this,
            [this]() { showImageUploadHelp(); });
    connect(configButton, &QPushButton::clicked, this,
            [this]() { openPicgoConfig(); });

    layout->addStretch(1);
    syncImageControls();
    return page;
}

QWidget *PreferencesPage::buildMarkdownPage()
{
    QGridLayout *form = nullptr;
    QVBoxLayout *layout = nullptr;
    QWidget *page = makePage(QStringLiteral("Markdown"), &form, &layout);
    layout->insertWidget(1, pageNote(
        QStringLiteral("这些扩展已内置在 MarkWrite 中并始终启用，不需要单独安装插件。"), page));

    int row = 0;
    form->addWidget(makeSectionTitle(QStringLiteral("扩展语法"), page), row, 0, 1, 2);
    ++row;

    const QStringList features = {
        QStringLiteral("数学公式：$...$ 与 $$...$$（MathJax）"),
        QStringLiteral("Mermaid 图表：```mermaid 代码块"),
        QStringLiteral("脚注、任务列表、目录与上下标"),
        QStringLiteral("代码块语法高亮（highlight.js）"),
        QStringLiteral("原始 HTML 片段与行内图片")
    };
    for (const QString &feature : features) {
        QCheckBox *box = new QCheckBox(feature, page);
        box->setChecked(true);
        box->setEnabled(false);
        form->addWidget(box, row, 1);
        ++row;
    }

    form->addWidget(makeSectionLine(page), row, 0, 1, 2);
    ++row;
    form->addWidget(makeSectionTitle(QStringLiteral("语法参考"), page), row, 0, 1, 2);
    ++row;

    QPushButton *guide = new QPushButton(QStringLiteral("打开 Markdown 语法参考"), page);
    connect(guide, &QPushButton::clicked, this, []() {
        QDesktopServices::openUrl(QUrl(QStringLiteral("https://www.markdownguide.org/basic-syntax/")));
    });
    form->addWidget(guide, row, 1);
    ++row;

    layout->addStretch(1);
    return page;
}

QWidget *PreferencesPage::buildExportPage()
{
    QGridLayout *form = nullptr;
    QVBoxLayout *layout = nullptr;
    QWidget *page = makePage(QStringLiteral("导出"), &form, &layout);
    layout->insertWidget(1, pageNote(
        QStringLiteral("导出会使用当前主题、已渲染的公式/图表和文档内图片。"), page));

    int row = 0;
    form->addWidget(makeSectionTitle(QStringLiteral("导出当前文档"), page), row, 0, 1, 2);
    ++row;

    QPushButton *htmlButton = new QPushButton(QStringLiteral("导出 HTML…"), page);
    addRow(form, row, QStringLiteral("HTML"), htmlButton,
           QStringLiteral("生成单文件 HTML，保留当前主题样式与资源。"));

    QPushButton *pdfButton = new QPushButton(QStringLiteral("导出 PDF…"), page);
    addRow(form, row, QStringLiteral("PDF"), pdfButton,
           QStringLiteral("使用 A4 页面、自动分页，适合打印或分享。"));

    connect(htmlButton, &QPushButton::clicked, this,
            [this]() { emit exportHtmlRequested(); });
    connect(pdfButton, &QPushButton::clicked, this,
            [this]() { emit exportPdfRequested(); });

    form->addWidget(makeSectionLine(page), row, 0, 1, 2);
    ++row;
    form->addWidget(makeSectionTitle(QStringLiteral("说明"), page), row, 0, 1, 2);
    ++row;

    QLabel *detail = pageNote(
        QStringLiteral("HTML 导出会嵌入本地图片；外链图片在 PDF 中会先尝试下载并缓存。"
                       "如果导出失败，请先保存文档，或在编辑器中重新渲染一次。"),
        page);
    form->addWidget(detail, row, 1);
    ++row;

    layout->addStretch(1);
    return page;
}

QWidget *PreferencesPage::buildAppearancePage()
{
    QGridLayout *form = nullptr;
    QVBoxLayout *layout = nullptr;
    QWidget *page = makePage(QStringLiteral("外观"), &form, &layout);
    layout->insertWidget(1, pageNote(QStringLiteral("主题、缩放和状态栏会立即生效，不需要重启。"), page));

    int row = 0;
    form->addWidget(makeSectionTitle(QStringLiteral("界面"), page), row, 0, 1, 2);
    ++row;

    m_theme = new QComboBox(page);
    for (const Theme &theme : Theme::all())
        m_theme->addItem(theme.label, theme.name);
    m_theme->setMaximumWidth(360);
    addRow(form, row, QStringLiteral("主题"), m_theme,
           QStringLiteral("Github、Night、Pixyll、Whitey、Newsprint 五种主题。"));
    connect(m_theme, &QComboBox::currentIndexChanged, this,
            [this](int) { emitChanged(); });

    m_showStatusBar = new QCheckBox(QStringLiteral("显示底部状态栏"), page);
    addRow(form, row, QStringLiteral("状态栏"), m_showStatusBar);

    form->addWidget(makeSectionLine(page), row, 0, 1, 2);
    ++row;
    form->addWidget(makeSectionTitle(QStringLiteral("缩放与阅读"), page), row, 0, 1, 2);
    ++row;

    m_zoom = new QComboBox(page);
    for (int zoom : {80, 90, 100, 110, 125, 150, 175, 200})
        m_zoom->addItem(QStringLiteral("%1%").arg(zoom), zoom);
    m_zoom->setCurrentIndex(m_zoom->findData(100));
    m_zoom->setMaximumWidth(180);
    QPushButton *resetZoom = new QPushButton(QStringLiteral("重置"), page);
    QWidget *zoomRow = new QWidget(page);
    QHBoxLayout *zoomLayout = new QHBoxLayout(zoomRow);
    zoomLayout->setContentsMargins(0, 0, 0, 0);
    zoomLayout->setSpacing(8);
    zoomLayout->addWidget(m_zoom);
    zoomLayout->addWidget(resetZoom);
    zoomLayout->addStretch(1);
    addRow(form, row, QStringLiteral("Zoom"), zoomRow,
           QStringLiteral("实时渲染 / 阅读模式的页面缩放；源码模式不受影响。"));
    connect(resetZoom, &QPushButton::clicked, this, [this]() {
        const int index = m_zoom->findData(100);
        if (index >= 0)
            m_zoom->setCurrentIndex(index);
    });

    m_ctrlWheelZoom = new QCheckBox(QStringLiteral("按住 Ctrl 时使用鼠标滚轮缩放"), page);
    addRow(form, row, QString(), m_ctrlWheelZoom);

    m_readingSpeed = new QSpinBox(page);
    m_readingSpeed->setRange(100, 1000);
    m_readingSpeed->setSingleStep(10);
    m_readingSpeed->setValue(382);
    m_readingSpeed->setSuffix(QStringLiteral(" 词/分钟"));
    m_readingSpeed->setMaximumWidth(180);
    QPushButton *resetSpeed = new QPushButton(QStringLiteral("重置"), page);
    QWidget *speedRow = new QWidget(page);
    QHBoxLayout *speedLayout = new QHBoxLayout(speedRow);
    speedLayout->setContentsMargins(0, 0, 0, 0);
    speedLayout->setSpacing(8);
    speedLayout->addWidget(m_readingSpeed);
    speedLayout->addWidget(resetSpeed);
    speedLayout->addStretch(1);
    addRow(form, row, QStringLiteral("阅读速度"), speedRow,
           QStringLiteral("状态栏“阅读时间”按这个速度估算。"));
    connect(resetSpeed, &QPushButton::clicked, this, [this]() {
        m_readingSpeed->setValue(382);
    });

    layout->addStretch(1);
    return page;
}

QWidget *PreferencesPage::buildGeneralPage()
{
    QGridLayout *form = nullptr;
    QVBoxLayout *layout = nullptr;
    QWidget *page = makePage(QStringLiteral("通用"), &form, &layout);
    layout->insertWidget(1, pageNote(QStringLiteral("应用版本、配置目录和重置选项。"), page));

    int row = 0;
    QComboBox *language = new QComboBox(page);
    language->addItem(QStringLiteral("简体中文（系统）"));
    language->setEnabled(false);
    addRow(form, row, QStringLiteral("语言"), language,
           QStringLiteral("当前版本只提供简体中文界面。"));

    m_versionLabel = new QLabel(QStringLiteral("MarkWrite 0.4.0 · Qt 6 + WebEngine"), page);
    addRow(form, row, QStringLiteral("版本"), m_versionLabel);

    QWidget *updateRow = new QWidget(page);
    QHBoxLayout *updateLayout = new QHBoxLayout(updateRow);
    updateLayout->setContentsMargins(0, 0, 0, 0);
    updateLayout->setSpacing(8);
    QPushButton *checkUpdates = new QPushButton(QStringLiteral("检查更新"), updateRow);
    QPushButton *shortcuts = new QPushButton(QStringLiteral("查看快捷键"), updateRow);
    updateLayout->addWidget(checkUpdates);
    updateLayout->addWidget(shortcuts);
    updateLayout->addStretch(1);
    connect(checkUpdates, &QPushButton::clicked, this,
            [this]() { emit checkUpdatesRequested(); });
    connect(shortcuts, &QPushButton::clicked, this,
            [this]() { emit shortcutsRequested(); });
    addRow(form, row, QStringLiteral("更新与帮助"), updateRow);

    QWidget *configRow = new QWidget(page);
    QHBoxLayout *configLayout = new QHBoxLayout(configRow);
    configLayout->setContentsMargins(0, 0, 0, 0);
    configLayout->setSpacing(8);
    QPushButton *openConfig = new QPushButton(QStringLiteral("打开配置目录"), configRow);
    QPushButton *about = new QPushButton(QStringLiteral("关于 MarkWrite"), configRow);
    configLayout->addWidget(openConfig);
    configLayout->addWidget(about);
    configLayout->addStretch(1);
    connect(openConfig, &QPushButton::clicked, this, [this]() {
        const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppConfigLocation);
        QDir().mkpath(dir);
        QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
    connect(about, &QPushButton::clicked, this,
            [this]() { emit showAboutRequested(); });
    addRow(form, row, QStringLiteral("应用"), configRow);

    form->addWidget(makeSectionLine(page), row, 0, 1, 2);
    ++row;
    form->addWidget(makeSectionTitle(QStringLiteral("高级"), page), row, 0, 1, 2);
    ++row;

    QPushButton *reset = new QPushButton(QStringLiteral("恢复默认偏好"), page);
    addRow(form, row, QStringLiteral("重置"), reset,
           QStringLiteral("只重置界面、编辑器和图片相关选项；云端 WebDAV 配置会保留。"));
    connect(reset, &QPushButton::clicked, this, [this]() { resetToDefaults(); });

    QLabel *dataNote = pageNote(
        QStringLiteral("版本历史、会话和设置保存在本机应用数据目录；卸载程序不会自动删除这些文件。"),
        page);
    form->addWidget(dataNote, row, 1);
    ++row;

    layout->addStretch(1);
    return page;
}

QWidget *PreferencesPage::buildCloudPage()
{
    QGridLayout *form = nullptr;
    QVBoxLayout *layout = nullptr;
    QWidget *page = makePage(QStringLiteral("云端版本历史（WebDAV）"), &form, &layout);
    layout->insertWidget(1, pageNote(
        QStringLiteral("保存时把增量版本同步到自己的 WebDAV 目录；不会上传明文路径。"), page));

    int row = 0;
    m_cloudEnabled = new QCheckBox(
        QStringLiteral("保存时自动上传增量版本（只传 patch 和缺失的内容块）"), page);
    form->addWidget(m_cloudEnabled, row, 0, 1, 2);
    ++row;

    m_cloudUrl = new QLineEdit(page);
    m_cloudUrl->setPlaceholderText(
        QStringLiteral("https://dav.example.com/remote.php/dav/files/me/MarkWrite"));
    addRow(form, row, QStringLiteral("云端目录"), m_cloudUrl);

    m_cloudUsername = new QLineEdit(page);
    m_cloudUsername->setPlaceholderText(QStringLiteral("WebDAV 用户名"));
    addRow(form, row, QStringLiteral("用户名"), m_cloudUsername);

    m_cloudPassword = new QLineEdit(page);
    m_cloudPassword->setEchoMode(QLineEdit::Password);
    m_cloudPassword->setPlaceholderText(QStringLiteral("应用密码 / 授权码"));
    addRow(form, row, QStringLiteral("密码"), m_cloudPassword);

    QWidget *testRow = new QWidget(page);
    QHBoxLayout *testLayout = new QHBoxLayout(testRow);
    testLayout->setContentsMargins(0, 0, 0, 0);
    testLayout->setSpacing(8);
    m_cloudTest = new QPushButton(QStringLiteral("测试连接"), testRow);
    m_cloudStatus = new QLabel(testRow);
    m_cloudStatus->setWordWrap(true);
    m_cloudStatus->setStyleSheet(QStringLiteral("color:#888;"));
    testLayout->addWidget(m_cloudTest);
    testLayout->addWidget(m_cloudStatus, 1);
    form->addWidget(testRow, row, 1);
    ++row;

    layout->addWidget(pageNote(
        QStringLiteral("密码使用 Windows DPAPI 加密后保存在本机；云端只看到文档哈希、"
                       "版本 manifest 和压缩块。注意：qCompress 只是压缩，不是加密，"
                       "服务端仍可解压内容；当前只有 HTTPS 传输加密，尚未做端到端加密。"),
        page));

    auto syncCloudFields = [this]() {
        const bool enabled = m_cloudEnabled->isChecked();
        m_cloudUrl->setEnabled(enabled);
        m_cloudUsername->setEnabled(enabled);
        m_cloudPassword->setEnabled(enabled);
        m_cloudTest->setEnabled(enabled);
        m_cloudStatus->setEnabled(enabled);
    };
    connect(m_cloudEnabled, &QCheckBox::toggled, this,
            [syncCloudFields](bool) { syncCloudFields(); });
    connect(m_cloudTest, &QPushButton::clicked, this, [this]() {
        CloudSync::Config config;
        config.enabled = true;
        config.baseUrl = m_cloudUrl->text().trimmed();
        config.username = m_cloudUsername->text();
        config.password = m_cloudPassword->text();
        m_cloudStatus->setStyleSheet(QStringLiteral("color:#888;"));
        m_cloudStatus->setText(QStringLiteral("测试中…"));
        QApplication::setOverrideCursor(Qt::WaitCursor);
        QApplication::processEvents();
        QString error;
        const bool ok = CloudSync::testConnection(config, &error);
        QApplication::restoreOverrideCursor();
        m_cloudStatus->setStyleSheet(ok ? QStringLiteral("color:#1a7f37;")
                                      : QStringLiteral("color:#c0392b;"));
        m_cloudStatus->setText(ok ? QStringLiteral("连接成功")
                                  : QStringLiteral("连接失败：%1").arg(error));
    });
    syncCloudFields();

    layout->addStretch(1);
    return page;
}

void PreferencesPage::filterNavigation(const QString &query)
{
    const QString needle = query.trimmed();
    QPushButton *firstVisible = nullptr;
    for (QPushButton *button : m_navButtons) {
        const bool visible = needle.isEmpty()
            || button->text().contains(needle, Qt::CaseInsensitive);
        button->setVisible(visible);
        if (visible && !firstVisible)
            firstVisible = button;
    }
    if (!firstVisible)
        return;
    QPushButton *current = qobject_cast<QPushButton *>(m_navGroup->checkedButton());
    if (!current || !current->isVisible())
        firstVisible->click();
}

void PreferencesPage::emitChanged()
{
    if (m_loading)
        return;
    emit settingsChanged();
}

void PreferencesPage::setFontFamily(const QString &family)
{
    const bool old = m_loading;
    m_loading = true;
    m_font->setCurrentFont(QFont(family));
    m_loading = old;
}

void PreferencesPage::setFontSize(int size)
{
    const bool old = m_loading;
    m_loading = true;
    m_size->setValue(size);
    m_loading = old;
}

void PreferencesPage::setLineNumbers(bool enabled)
{
    const bool old = m_loading;
    m_loading = true;
    m_lineNumbers->setChecked(enabled);
    m_loading = old;
}

void PreferencesPage::setAutosaveMinutes(int minutes)
{
    const bool old = m_loading;
    m_loading = true;
    m_autosaveEnabled->setChecked(minutes > 0);
    m_autosave->setValue(minutes > 0 ? minutes : 5);
    m_autosave->setEnabled(minutes > 0);
    m_loading = old;
}

void PreferencesPage::setRestoreSession(bool enabled)
{
    const bool old = m_loading;
    m_loading = true;
    m_restore->setChecked(enabled);
    m_loading = old;
}

void PreferencesPage::setRememberRecent(bool enabled)
{
    const bool old = m_loading;
    m_loading = true;
    m_rememberRecent->setChecked(enabled);
    m_loading = old;
}

void PreferencesPage::setShowStatusBar(bool enabled)
{
    const bool old = m_loading;
    m_loading = true;
    m_showStatusBar->setChecked(enabled);
    m_loading = old;
}

void PreferencesPage::setSpellCheck(bool enabled)
{
    setSpellLanguage(enabled ? QStringLiteral("auto") : QStringLiteral("off"));
}

void PreferencesPage::setSpellLanguage(const QString &language)
{
    const bool old = m_loading;
    m_loading = true;
    int index = m_spellLanguage->findData(language);
    if (index < 0)
        index = m_spellLanguage->findData(QStringLiteral("auto"));
    m_spellLanguage->setCurrentIndex(index >= 0 ? index : 0);
    m_loading = old;
}

void PreferencesPage::setIndentWidth(int spaces)
{
    const bool old = m_loading;
    m_loading = true;
    const int index = m_indent->findData(spaces);
    m_indent->setCurrentIndex(index >= 0 ? index : m_indent->findData(2));
    m_loading = old;
}

void PreferencesPage::setAlignIndent(bool enabled)
{
    const bool old = m_loading;
    m_loading = true;
    m_alignIndent->setChecked(enabled);
    m_loading = old;
}

void PreferencesPage::setMatchBrackets(bool enabled)
{
    const bool old = m_loading;
    m_loading = true;
    m_matchBrackets->setChecked(enabled);
    m_loading = old;
}

void PreferencesPage::setNewlineStyle(const QString &style)
{
    const bool old = m_loading;
    m_loading = true;
    if (m_newlineGroup) {
        const int id = style.compare(QStringLiteral("LF"), Qt::CaseInsensitive) == 0 ? 0 : 1;
        if (QAbstractButton *button = m_newlineGroup->button(id))
            button->setChecked(true);
    }
    m_loading = old;
}

void PreferencesPage::setZoomPercent(int percent)
{
    const bool old = m_loading;
    m_loading = true;
    const int index = m_zoom->findData(percent);
    m_zoom->setCurrentIndex(index >= 0 ? index : m_zoom->findData(100));
    m_loading = old;
}

void PreferencesPage::setCtrlWheelZoom(bool enabled)
{
    const bool old = m_loading;
    m_loading = true;
    m_ctrlWheelZoom->setChecked(enabled);
    m_loading = old;
}

void PreferencesPage::setReadingSpeed(int wordsPerMinute)
{
    const bool old = m_loading;
    m_loading = true;
    m_readingSpeed->setValue(qBound(100, wordsPerMinute, 1000));
    m_loading = old;
}

void PreferencesPage::setWritingModes(bool typewriter, bool focusMode)
{
    const bool old = m_loading;
    m_loading = true;
    m_typewriter->setChecked(typewriter);
    m_focusMode->setChecked(focusMode);
    m_loading = old;
}

void PreferencesPage::setThemeName(const QString &name)
{
    const bool old = m_loading;
    m_loading = true;
    const int index = m_theme->findData(name);
    m_theme->setCurrentIndex(index >= 0 ? index : 0);
    m_loading = old;
}

void PreferencesPage::setImageSettings(const QString &mode, const QString &localFolder,
                                       const QString &cliPath, const QString &appPath)
{
    const bool old = m_loading;
    m_loading = true;
    const int index = m_imageMode->findData(mode);
    m_imageMode->setCurrentIndex(index >= 0 ? index : 0);
    m_imageLocalFolder->setText(localFolder);
    m_imageCliPath->setText(cliPath);
    m_imageAppPath->setText(appPath);
    syncImageControls();
    fillDetectedImagePaths();
    m_loading = old;
}

void PreferencesPage::selectImagePage()
{
    if (m_search && !m_search->text().isEmpty())
        m_search->clear();
    const int index = 2; // 文件、编辑器、图像…
    if (index < m_navButtons.size()) {
        m_navButtons.at(index)->setChecked(true);
        m_pages->setCurrentIndex(index);
    }
}

void PreferencesPage::setImageSyntaxSettings(bool preferRelative, bool addDotSlash,
                                             bool escapeUrl)
{
    const bool old = m_loading;
    m_loading = true;
    m_imagePreferRelative->setChecked(preferRelative);
    m_imageAddDotSlash->setChecked(addDotSlash);
    m_imageEscapeUrl->setChecked(escapeUrl);
    m_loading = old;
}

void PreferencesPage::setCloudSettings(bool enabled, const QString &url,
                                       const QString &username, const QString &password)
{
    const bool old = m_loading;
    m_loading = true;
    m_cloudEnabled->setChecked(enabled);
    m_cloudUrl->setText(url);
    m_cloudUsername->setText(username);
    m_cloudPassword->setText(password);
    m_cloudUrl->setEnabled(enabled);
    m_cloudUsername->setEnabled(enabled);
    m_cloudPassword->setEnabled(enabled);
    m_cloudTest->setEnabled(enabled);
    m_cloudStatus->setEnabled(enabled);
    m_loading = old;
}

void PreferencesPage::fillDetectedImagePaths()
{
    const QString mode = m_imageMode->currentData().toString();
    if (mode == QStringLiteral("picgo-cli") || mode == QStringLiteral("auto")) {
        if (m_imageCliPath->text().trimmed().isEmpty()) {
            const QString detected = ImageUploader::detectPicGoCli();
            if (!detected.isEmpty())
                m_imageCliPath->setText(QDir::toNativeSeparators(detected));
        }
    }
    if (mode == QStringLiteral("picgo") || mode == QStringLiteral("auto")) {
        if (m_imageAppPath->text().trimmed().isEmpty()) {
            const QString detected = ImageUploader::detectPicGoApp();
            if (!detected.isEmpty())
                m_imageAppPath->setText(QDir::toNativeSeparators(detected));
        }
    }
}

void PreferencesPage::syncImageControls()
{
    const QString mode = m_imageMode->currentData().toString();
    const bool cli = (mode == QStringLiteral("auto") || mode == QStringLiteral("picgo-cli"));
    const bool app = (mode == QStringLiteral("auto") || mode == QStringLiteral("picgo"));
    m_imageCliPath->setEnabled(cli);
    m_imageAppPath->setEnabled(app);
    m_imageService->setEnabled(mode != QStringLiteral("local"));

    QSignalBlocker blocker(m_imageService);
    if (mode == QStringLiteral("picgo-cli"))
        m_imageService->setCurrentIndex(m_imageService->findData(QStringLiteral("picgo-cli")));
    else if (mode == QStringLiteral("picgo"))
        m_imageService->setCurrentIndex(m_imageService->findData(QStringLiteral("picgo")));
    else
        m_imageService->setCurrentIndex(m_imageService->findData(QStringLiteral("auto")));
}

void PreferencesPage::validateImageUpload()
{
    QStringList details;
    bool usable = false;
    const QString mode = m_imageMode->currentData().toString();

    const auto appendCli = [&]() {
        const QString path = ImageUploader::detectPicGoCli(m_imageCliPath->text());
        if (path.isEmpty()) {
            details << QStringLiteral("PicGo-Core：未找到 picgo.exe");
            return;
        }
        details << QStringLiteral("PicGo-Core：%1").arg(QDir::toNativeSeparators(path));
        if (ImageUploader::hasPicGoCliConfig()) {
            details << QStringLiteral("配置文件：已找到");
            usable = true;
        } else {
            details << QStringLiteral("配置文件：未找到 ~/.picgo/config.json");
        }
    };

    const auto appendApp = [&]() {
        const QString path = ImageUploader::detectPicGoApp();
        if (path.isEmpty()) {
            details << QStringLiteral("PicGo 应用：未找到 PicGo.exe");
            return;
        }
        details << QStringLiteral("PicGo 应用：%1").arg(QDir::toNativeSeparators(path));
        QTcpSocket socket;
        socket.connectToHost(QStringLiteral("127.0.0.1"), 36677);
        if (socket.waitForConnected(300))
            details << QStringLiteral("36677 端口：正在运行");
        else
            details << QStringLiteral("36677 端口：未运行（上传时会尝试启动）");
        usable = true;
    };

    if (mode == QStringLiteral("auto")) {
        appendCli();
        appendApp();
    } else if (mode == QStringLiteral("picgo-cli")) {
        appendCli();
    } else if (mode == QStringLiteral("picgo")) {
        appendApp();
    } else {
        details << QStringLiteral("当前为仅保存到本地文件夹，不上传图床。");
        usable = true;
    }

    m_imageStatus->setStyleSheet(usable ? QStringLiteral("color:#1a7f37;")
                                        : QStringLiteral("color:#c0392b;"));
    m_imageStatus->setText(details.join(QStringLiteral("\n")));
}

void PreferencesPage::openPicgoConfig()
{
    const QString configPath = QDir::homePath() + QStringLiteral("/.picgo/config.json");
    if (QFileInfo::exists(configPath)) {
        QDesktopServices::openUrl(QUrl::fromLocalFile(configPath));
        return;
    }
    const QString folder = QDir::homePath() + QStringLiteral("/.picgo");
    QDir().mkpath(folder);
    QDesktopServices::openUrl(QUrl::fromLocalFile(folder));
}

void PreferencesPage::showImageUploadHelp()
{
    QMessageBox::information(
        this, QStringLiteral("图片上传说明"),
        QStringLiteral(
            "PicGo-Core：安装后在 ~/.picgo/config.json 配置图床，MarkWrite 会调用 picgo.exe 上传。\n\n"
            "PicGo 应用：保持 PicGo 运行，或允许 MarkWrite 启动它；本机 HTTP 服务端口为 36677。\n\n"
            "验证图片上传选项只检查可执行文件、配置文件与本地端口，不会上传测试图片。\n"
            "上传失败时会自动回退到本地 assets，不会丢图。"));
}

void PreferencesPage::resetToDefaults()
{
    const QMessageBox::StandardButton answer = QMessageBox::question(
        this, QStringLiteral("恢复默认偏好"),
        QStringLiteral("将重置界面、编辑器和图片相关选项。云端 WebDAV 配置不会改变，是否继续？"),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;

    const bool old = m_loading;
    m_loading = true;
    m_font->setCurrentFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_size->setValue(12);
    m_lineNumbers->setChecked(false);
    setSpellLanguage(QStringLiteral("auto"));
    m_indent->setCurrentIndex(qMax(0, m_indent->findData(2)));
    m_alignIndent->setChecked(false);
    m_matchBrackets->setChecked(true);
    if (m_newlineGroup && m_newlineGroup->button(1))
        m_newlineGroup->button(1)->setChecked(true);
    m_zoom->setCurrentIndex(qMax(0, m_zoom->findData(100)));
    m_ctrlWheelZoom->setChecked(false);
    m_readingSpeed->setValue(382);
    m_typewriter->setChecked(false);
    m_focusMode->setChecked(false);
    m_theme->setCurrentIndex(qMax(0, m_theme->findData(QStringLiteral("github"))));
    m_showStatusBar->setChecked(true);
    m_autosaveEnabled->setChecked(true);
    m_autosave->setValue(5);
    m_autosave->setEnabled(true);
    m_restore->setChecked(true);
    m_rememberRecent->setChecked(true);
    m_imageMode->setCurrentIndex(qMax(0, m_imageMode->findData(QStringLiteral("auto"))));
    m_imageLocalFolder->clear();
    m_imageCliPath->clear();
    m_imageAppPath->clear();
    m_imagePreferRelative->setChecked(true);
    m_imageAddDotSlash->setChecked(false);
    m_imageEscapeUrl->setChecked(false);
    syncImageControls();
    m_loading = old;
    emitChanged();
}

QString PreferencesPage::fontFamily() const
{
    return m_font->currentFont().family();
}

int PreferencesPage::fontSize() const
{
    return m_size->value();
}

bool PreferencesPage::lineNumbers() const
{
    return m_lineNumbers->isChecked();
}

int PreferencesPage::autosaveMinutes() const
{
    return m_autosaveEnabled->isChecked() ? m_autosave->value() : 0;
}

bool PreferencesPage::restoreSession() const
{
    return m_restore->isChecked();
}

bool PreferencesPage::rememberRecent() const
{
    return m_rememberRecent->isChecked();
}

bool PreferencesPage::showStatusBar() const
{
    return m_showStatusBar->isChecked();
}

bool PreferencesPage::spellCheck() const
{
    return m_spellLanguage->currentData().toString() != QStringLiteral("off");
}

QString PreferencesPage::spellLanguage() const
{
    return m_spellLanguage->currentData().toString();
}

bool PreferencesPage::typewriterMode() const
{
    return m_typewriter->isChecked();
}

bool PreferencesPage::focusMode() const
{
    return m_focusMode->isChecked();
}

int PreferencesPage::indentWidth() const
{
    return m_indent->currentData().toInt();
}

bool PreferencesPage::alignIndent() const
{
    return m_alignIndent->isChecked();
}

bool PreferencesPage::matchBrackets() const
{
    return m_matchBrackets->isChecked();
}

QString PreferencesPage::newlineStyle() const
{
    if (!m_newlineGroup)
        return QStringLiteral("CRLF");
    return m_newlineGroup->checkedId() == 0 ? QStringLiteral("LF") : QStringLiteral("CRLF");
}

int PreferencesPage::zoomPercent() const
{
    return m_zoom->currentData().toInt();
}

bool PreferencesPage::ctrlWheelZoom() const
{
    return m_ctrlWheelZoom->isChecked();
}

int PreferencesPage::readingSpeed() const
{
    return m_readingSpeed->value();
}

QString PreferencesPage::themeName() const
{
    return m_theme->currentData().toString();
}

QString PreferencesPage::imageUploaderMode() const
{
    return m_imageMode->currentData().toString();
}

QString PreferencesPage::imageLocalFolder() const
{
    return m_imageLocalFolder->text().trimmed();
}

QString PreferencesPage::picgoCliPath() const
{
    return m_imageCliPath->text().trimmed();
}

QString PreferencesPage::picgoAppPath() const
{
    return m_imageAppPath->text().trimmed();
}

bool PreferencesPage::imagePreferRelativePath() const
{
    return m_imagePreferRelative->isChecked();
}

bool PreferencesPage::imageAddDotSlash() const
{
    return m_imageAddDotSlash->isChecked();
}

bool PreferencesPage::imageEscapeImageUrl() const
{
    return m_imageEscapeUrl->isChecked();
}

bool PreferencesPage::cloudEnabled() const
{
    return m_cloudEnabled->isChecked();
}

QString PreferencesPage::cloudUrl() const
{
    return m_cloudUrl->text().trimmed();
}

QString PreferencesPage::cloudUsername() const
{
    return m_cloudUsername->text();
}

QString PreferencesPage::cloudPassword() const
{
    return m_cloudPassword->text();
}
