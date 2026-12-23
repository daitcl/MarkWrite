#include "MainWindow.h"

#include "DocumentTab.h"
#include "CloudSync.h"
#include "FileIndex.h"
#include "FindBar.h"
#include "FolderSearchDialog.h"
#include "HistoryDialog.h"
#include "ImageReferences.h"
#include "ImageUploader.h"
#include "MarkdownEditor.h"
#include "MarkdownRenderer.h"
#include "MdniceFormatter.h"
#include "PreferencesPage.h"
#include "PreviewView.h"
#include "PublishDialog.h"
#include "QuickOpenDialog.h"
#include "RichClipboard.h"
#include "VditorView.h"
#include "WeChatPublishWindow.h"

#include <cstdlib>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QCursor>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFileSystemModel>
#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QHash>
#include <QPalette>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPrintDialog>
#include <QPrintPreviewDialog>
#include <QPrinter>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QSaveFile>
#include <QSettings>
#include <QSet>
#include <QSignalBlocker>
#include <QStandardPaths>
#include <QStatusBar>
#include <QTabWidget>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>
#include <QVector>

namespace {

// Typora 状态栏的字数上下箭头：自绘两个小 V 形，整块可点击打开统计。
class StatsSpinButton : public QToolButton
{
public:
    explicit StatsSpinButton(QWidget *parent = nullptr)
        : QToolButton(parent)
    {
        setObjectName(QStringLiteral("statsSpinButton"));
        setAutoRaise(true);
        setFixedSize(18, 20);
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::NoFocus);
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing, true);
        QColor color = palette().color(QPalette::WindowText);
        color.setAlpha(underMouse() ? 235 : 150);
        QPen pen(color, 1.25);
        pen.setCapStyle(Qt::RoundCap);
        pen.setJoinStyle(Qt::RoundJoin);
        painter.setPen(pen);
        const int cx = width() / 2;
        QPainterPath up;
        up.moveTo(cx - 3.5, 9);
        up.lineTo(cx, 5.5);
        up.lineTo(cx + 3.5, 9);
        painter.drawPath(up);
        QPainterPath down;
        down.moveTo(cx - 3.5, 13);
        down.lineTo(cx, 16.5);
        down.lineTo(cx + 3.5, 13);
        painter.drawPath(down);
    }
};

QString sessionFilePath()
{
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    QDir().mkpath(dir);
    return dir + QStringLiteral("/session.json");
}

QString normalizedFilePath(const QString &path)
{
    if (path.isEmpty())
        return QString();
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
}

bool sameFilePath(const QString &a, const QString &b)
{
    const QString na = normalizedFilePath(a);
    const QString nb = normalizedFilePath(b);
#ifdef Q_OS_WIN
    return na.compare(nb, Qt::CaseInsensitive) == 0;
#else
    return na == nb;
#endif
}

// 读取发布中心最近一次保存的排版设置，供菜单里的快捷复制复用。
MdniceOptions mdniceOptionsFromSettings()
{
    QSettings settings;
    MdniceOptions options;
    options.themeId = settings.value(QStringLiteral("publish/theme"),
                                     MdniceFormatter::defaultThemeId()).toString();
    options.accent = settings.value(QStringLiteral("publish/accent")).toString();
    options.fontFamily =
        settings.value(QStringLiteral("publish/font"), QStringLiteral("sans")).toString();
    options.fontScale = settings.value(QStringLiteral("publish/fontScale"), 2).toInt();
    options.codeTheme =
        settings.value(QStringLiteral("publish/codeTheme"), QStringLiteral("dark")).toString();
    options.convertExternalLinks =
        settings.value(QStringLiteral("publish/linkRefs"), true).toBool();
    options.embedLocalImages = true;
    return options;
}

const char *kImageFileFilter = "图片 (*.png *.jpg *.jpeg *.gif *.svg *.webp *.bmp)";

QString makeImageMarkdown(const QString &target, const QString &alt)
{
    QString escapedAlt = alt;
    escapedAlt.replace(QStringLiteral("["), QStringLiteral("\\["));
    escapedAlt.replace(QStringLiteral("]"), QStringLiteral("\\]"));
    return QStringLiteral("![%1](%2)").arg(escapedAlt, target);
}

int lineColumnToOffset(const QString &text, int line, int column)
{
    const int targetLine = qMax(1, line);
    int currentLine = 1;
    int start = 0;
    while (currentLine < targetLine) {
        const int newline = text.indexOf(QLatin1Char('\n'), start);
        if (newline < 0)
            return text.size();
        start = newline + 1;
        ++currentLine;
    }
    int end = text.indexOf(QLatin1Char('\n'), start);
    if (end < 0)
        end = text.size();
    if (end > start && text.at(end - 1) == QLatin1Char('\r'))
        --end;
    return start + qBound(0, column - 1, end - start);
}

QString uniqueDestinationPath(const QString &folder, const QString &fileName,
                              const QString &sourcePath)
{
    const QFileInfo info(fileName);
    const QString suffix = info.suffix();
    const QString base = suffix.isEmpty()
        ? fileName
        : fileName.left(fileName.size() - suffix.size() - 1);
    QString candidate = QDir(folder).filePath(fileName);
    int index = 1;
    while (QFileInfo::exists(candidate)) {
        if (!sourcePath.isEmpty() && sameFilePath(candidate, sourcePath))
            return candidate;
        const QString numbered = suffix.isEmpty()
            ? QStringLiteral("%1-%2").arg(base).arg(index)
            : QStringLiteral("%1-%2.%3").arg(base).arg(index).arg(suffix);
        candidate = QDir(folder).filePath(numbered);
        ++index;
    }
    return candidate;
}

bool moveLocalFile(const QString &source, const QString &destination, QString *error)
{
    if (sameFilePath(source, destination))
        return true;
    if (!QFileInfo::exists(destination))
        QDir().mkpath(QFileInfo(destination).absolutePath());
    if (QFile::rename(source, destination))
        return true;
    if (QFile::copy(source, destination) && QFile::remove(source))
        return true;
    if (error)
        *error = QStringLiteral("无法移动文件到：%1").arg(destination);
    return false;
}

QString remoteImageFileName(const QString &source)
{
    QUrl url(source.trimmed());
    QString name = QUrl::fromPercentEncoding(url.fileName().toUtf8()).trimmed();
    name.replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|\\x00-\\x1F]")),
                 QStringLiteral("-"));
    if (name.isEmpty())
        name = QStringLiteral("image");
    if (QFileInfo(name).suffix().isEmpty())
        name += QStringLiteral(".png");
    return name;
}

void downloadRemoteImage(
    QObject *context, const QString &source, const QString &destination,
    std::function<void(bool ok, const QString &error)> callback)
{
    QUrl url(source.trimmed());
    if (!url.isValid()
        || (url.scheme().compare(QLatin1String("http"), Qt::CaseInsensitive) != 0
            && url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) != 0)) {
        if (callback)
            callback(false, QStringLiteral("仅支持下载 http/https 图片地址。"));
        return;
    }
    QDir().mkpath(QFileInfo(destination).absolutePath());
    QNetworkAccessManager *manager = new QNetworkAccessManager(context);
    manager->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("MarkWrite/0.3"));
    QNetworkReply *reply = manager->get(request);
    QTimer *timer = new QTimer(reply);
    timer->setSingleShot(true);
    QObject::connect(timer, &QTimer::timeout, reply, [reply]() { reply->abort(); });
    timer->start(20000);
    QObject::connect(reply, &QNetworkReply::finished, context,
                     [reply, manager, timer, destination, callback]() {
                         timer->stop();
                         const QByteArray data = reply->readAll();
                         const int status =
                             reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                         QString error;
                         if (reply->error() != QNetworkReply::NoError) {
                             error = reply->errorString();
                         } else if (status >= 400) {
                             error = QStringLiteral("服务器返回 HTTP %1").arg(status);
                         } else if (data.isEmpty()) {
                             error = QStringLiteral("下载内容为空");
                         }
                         if (error.isEmpty()) {
                             QSaveFile file(destination);
                             if (!file.open(QIODevice::WriteOnly)
                                 || file.write(data) != data.size() || !file.commit()) {
                                 error = QStringLiteral("无法写入文件：%1").arg(destination);
                             }
                         }
                         reply->deleteLater();
                         manager->deleteLater();
                         if (callback)
                             callback(error.isEmpty(), error);
                     });
}

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setAcceptDrops(true);
    resize(1240, 860);
    setMinimumSize(880, 600);

    m_imageService = new ImageUploader(this);

    // ---- central area：Typora 式单栏，没有可见的分栏 ----
    QWidget *central = new QWidget(this);
    central->setObjectName(QStringLiteral("central"));
    QVBoxLayout *layout = new QVBoxLayout(central);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_tabs = new QTabWidget(central);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setDocumentMode(true);
    layout->addWidget(m_tabs, 1);

    m_findBar = new FindBar(central);
    m_findBar->hide();
    layout->addWidget(m_findBar);
    setCentralWidget(central);

    // ---- sidebar：文件树 + 大纲，对应 Typora 左侧栏 ----
    m_outlineDock = new QDockWidget(QStringLiteral("侧边栏"), this);
    m_outlineDock->setObjectName(QStringLiteral("sidebarDock"));
    m_outlineDock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);
    m_sideTabs = new QTabWidget(m_outlineDock);
    m_sideTabs->setDocumentMode(true);

    m_fileModel = new QFileSystemModel(this);
    m_fileModel->setFilter(QDir::AllDirs | QDir::Files | QDir::NoDotAndDotDot);
    m_fileModel->setNameFilters(QStringList() << QStringLiteral("*.md") << QStringLiteral("*.markdown")
                                              << QStringLiteral("*.mdown") << QStringLiteral("*.txt"));
    m_fileModel->setNameFilterDisables(false);
    m_fileModel->setRootPath(QDir::homePath());

    m_fileTree = new QTreeView(m_outlineDock);
    m_fileTree->setModel(m_fileModel);
    m_fileTree->setRootIndex(m_fileModel->index(QDir::homePath()));
    for (int c = 1; c < 4; ++c)
        m_fileTree->hideColumn(c);
    m_fileTree->setHeaderHidden(true);
    m_fileTree->setIndentation(14);
    m_fileTree->setAnimated(true);

    m_outline = new QTreeWidget(m_outlineDock);
    m_outline->setHeaderHidden(true);
    m_outline->setIndentation(14);

    m_sideTabs->addTab(m_fileTree, QStringLiteral("文件"));
    m_sideTabs->addTab(m_outline, QStringLiteral("大纲"));
    m_outlineDock->setWidget(m_sideTabs);
    m_outlineDock->setTitleBarWidget(new QWidget(m_outlineDock));
    m_outlineDock->hide();
    addDockWidget(Qt::LeftDockWidgetArea, m_outlineDock);
    resizeDocks({m_outlineDock}, {260}, Qt::Horizontal);

    // ---- status bar：左下角像 Typora，只放两个开关：侧边栏、源代码模式 ----
    m_sidebarToggle = new QToolButton(this);
    m_sidebarToggle->setObjectName(QStringLiteral("statusIconButton"));
    m_sidebarToggle->setAutoRaise(true);
    m_sidebarToggle->setCheckable(true);
    m_sidebarToggle->setText(QStringLiteral("☰"));
    m_sidebarToggle->setToolTip(QStringLiteral("显示 / 隐藏侧边栏"));
    m_sidebarToggle->setFixedSize(26, 22);

    m_modeButton = new QToolButton(this);
    m_modeButton->setObjectName(QStringLiteral("statusIconButton"));
    m_modeButton->setAutoRaise(true);
    m_modeButton->setCheckable(true);
    m_modeButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    m_modeButton->setText(QStringLiteral("</>"));
    m_modeButton->setToolTip(QStringLiteral("启用源代码模式"));
    m_modeButton->setMinimumHeight(22);

    m_positionLabel = new QLabel(QStringLiteral("行 1，列 1"), this);

    // 拼写检查：Typora 状态栏的 “A✓” 开关。
    m_spellButton = new QToolButton(this);
    m_spellButton->setObjectName(QStringLiteral("statusIconButton"));
    m_spellButton->setAutoRaise(true);
    m_spellButton->setCheckable(true);
    m_spellButton->setChecked(QSettings().value(QStringLiteral("editor/spellCheckEnabled"), true).toBool());
    m_spellButton->setText(QStringLiteral("A✓"));
    m_spellButton->setToolTip(QStringLiteral("拼写检查"));
    m_spellButton->setFixedSize(32, 22);

    // 字数：Typora 的 “1776 词” + 上下箭头（点开统计详情）。
    m_wordsLabel = new QToolButton(this);
    m_wordsLabel->setObjectName(QStringLiteral("statusWordsButton"));
    m_wordsLabel->setAutoRaise(true);
    m_wordsLabel->setText(QStringLiteral("0 词"));
    m_wordsLabel->setToolTip(QStringLiteral("字数统计"));
    m_wordsLabel->setCursor(Qt::PointingHandCursor);
    connect(m_wordsLabel, &QToolButton::clicked, this, &MainWindow::showStatisticsMenu);
    m_statsBox = new QWidget(this);
    QHBoxLayout *statsLayout = new QHBoxLayout(m_statsBox);
    statsLayout->setContentsMargins(2, 0, 0, 0);
    statsLayout->setSpacing(2);
    statsLayout->addWidget(m_wordsLabel);

    StatsSpinButton *spinBox = new StatsSpinButton(m_statsBox);
    spinBox->setToolTip(QStringLiteral("字数统计"));
    connect(spinBox, &QToolButton::clicked, this, &MainWindow::showStatisticsMenu);
    statsLayout->addWidget(spinBox);

    // 统计面板：贴在状态栏上方，点击“N 词”展开（Typora 的统计浮层）。
    m_statsPanel = new QFrame(this);
    m_statsPanel->setObjectName(QStringLiteral("statsPanel"));
    m_statsPanel->hide();
    QVBoxLayout *panelLayout = new QVBoxLayout(m_statsPanel);
    panelLayout->setContentsMargins(12, 8, 14, 8);
    panelLayout->setSpacing(2);
    m_statsLines = new QLabel(m_statsPanel);
    m_statsWords = new QLabel(m_statsPanel);
    m_statsChars = new QLabel(m_statsPanel);
    m_statsMinutes = new QLabel(m_statsPanel);
    panelLayout->addWidget(m_statsLines);
    panelLayout->addWidget(m_statsWords);
    panelLayout->addWidget(m_statsChars);
    panelLayout->addWidget(m_statsMinutes);

    // 单独持有定时器：重复点击“N 词”时重启计时，旧的一次性定时器不会
    // 把刚重新打开的浮层提前收掉。
    m_statsHideTimer = new QTimer(this);
    m_statsHideTimer->setSingleShot(true);
    m_statsHideTimer->setInterval(5000);
    connect(m_statsHideTimer, &QTimer::timeout, this, [this]() {
        if (m_statsPanel)
            m_statsPanel->hide();
    });

    statusBar()->addWidget(m_sidebarToggle);
    statusBar()->addWidget(m_modeButton);
    statusBar()->addWidget(m_positionLabel);
    statusBar()->addPermanentWidget(m_spellButton);
    statusBar()->addPermanentWidget(m_statsBox);

    connect(m_spellButton, &QToolButton::toggled, this, [this](bool enabled) {
        m_spellLanguage = enabled ? QStringLiteral("auto") : QStringLiteral("off");
        QSettings settings;
        settings.setValue(QStringLiteral("editor/spellCheckEnabled"), enabled);
        settings.setValue(QStringLiteral("editor/spellLanguage"), m_spellLanguage);
        for (int i = 0; i < m_tabs->count(); ++i) {
            if (DocumentTab *t = qobject_cast<DocumentTab *>(m_tabs->widget(i)))
                t->vditor()->setSpellCheckEnabled(enabled);
        }
        if (m_preferencesPage && m_prefsOpen)
            m_preferencesPage->setSpellLanguage(m_spellLanguage);
    });

    connect(CloudSync::instance(), &CloudSync::syncFinished, this,
            [this](const QString &, bool ok, const QString &message) {
        statusBar()->showMessage(
            ok ? message : QStringLiteral("云同步失败：%1").arg(message),
            ok ? 3000 : 8000);
    });

    // ---- actions ----
    QAction *newAct = new QAction(QStringLiteral("新建"), this);
    newAct->setShortcut(QKeySequence::New);
    QAction *openAct = new QAction(QStringLiteral("打开…"), this);
    openAct->setShortcut(QKeySequence::Open);
    QAction *openFolderAct = new QAction(QStringLiteral("打开文件夹…"), this);
    QAction *quickOpenAct = new QAction(QStringLiteral("快速打开…"), this);
    quickOpenAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+P")));
    QAction *reloadAct = new QAction(QStringLiteral("重新载入"), this);
    reloadAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+R")));
    QAction *saveAct = new QAction(QStringLiteral("保存"), this);
    saveAct->setShortcut(QKeySequence::Save);
    QAction *saveAsAct = new QAction(QStringLiteral("另存为…"), this);
    saveAsAct->setShortcut(QKeySequence::SaveAs);
    QAction *exportHtmlAct = new QAction(QStringLiteral("HTML…"), this);
    QAction *exportPdfAct = new QAction(QStringLiteral("PDF…"), this);
    QAction *printAct = new QAction(QStringLiteral("打印…"), this);
    QAction *prefsAct = new QAction(QStringLiteral("偏好设置…"), this);
    prefsAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+,")));
    QAction *closeAct = new QAction(QStringLiteral("关闭"), this);
    closeAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+W")));
    QAction *quitAct = new QAction(QStringLiteral("退出"), this);
    quitAct->setShortcut(QKeySequence::Quit);

    QAction *undoAct = new QAction(QStringLiteral("撤销"), this);
    undoAct->setShortcut(QKeySequence::Undo);
    QAction *redoAct = new QAction(QStringLiteral("重做"), this);
    redoAct->setShortcut(QKeySequence::Redo);
    QAction *cutAct = new QAction(QStringLiteral("剪切"), this);
    cutAct->setShortcut(QKeySequence::Cut);
    QAction *copyAct = new QAction(QStringLiteral("复制"), this);
    copyAct->setShortcut(QKeySequence::Copy);
    QAction *pasteAct = new QAction(QStringLiteral("粘贴"), this);
    pasteAct->setShortcut(QKeySequence::Paste);
    QAction *selectAllAct = new QAction(QStringLiteral("全选"), this);
    selectAllAct->setShortcut(QKeySequence::SelectAll);
    QAction *findAct = new QAction(QStringLiteral("查找…"), this);
    findAct->setShortcut(QKeySequence::Find);
    QAction *folderSearchAct = new QAction(QStringLiteral("在文件夹中查找…"), this);
    folderSearchAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F")));
    QAction *replaceAct = new QAction(QStringLiteral("替换…"), this);
    replaceAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+H")));
    QAction *copyHtmlAct = new QAction(QStringLiteral("复制为 HTML"), this);
    QAction *wechatCopyAct = new QAction(QStringLiteral("复制公众号排版 HTML"), this);
    QAction *zhihuCopyAct = new QAction(QStringLiteral("复制知乎排版 HTML"), this);
    QAction *publishAct = new QAction(QStringLiteral("发布到多个平台…"), this);

    QAction *quoteAct = new QAction(QStringLiteral("引用"), this);
    quoteAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Q")));
    QAction *codeBlockAct = new QAction(QStringLiteral("代码块"), this);
    codeBlockAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+K")));
    QAction *mathBlockAct = new QAction(QStringLiteral("公式块"), this);
    mathBlockAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+M")));
    QAction *orderedListAct = new QAction(QStringLiteral("有序列表"), this);
    orderedListAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+O")));
    QAction *bulletListAct = new QAction(QStringLiteral("无序列表"), this);
    bulletListAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+U")));
    QAction *taskListAct = new QAction(QStringLiteral("任务列表"), this);
    taskListAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+T")));
    QAction *tableAct = new QAction(QStringLiteral("表格"), this);
    tableAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+T")));
    QAction *ruleAct = new QAction(QStringLiteral("水平分割线"), this);
    ruleAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+R")));
    QAction *frontMatterAct = new QAction(QStringLiteral("YAML Front Matter"), this);
    QAction *tocAct = new QAction(QStringLiteral("目录 [TOC]"), this);
    QAction *footnoteAct = new QAction(QStringLiteral("脚注"), this);

    QAction *boldAct = new QAction(QStringLiteral("加粗"), this);
    boldAct->setShortcut(QKeySequence::Bold);
    QAction *italicAct = new QAction(QStringLiteral("斜体"), this);
    italicAct->setShortcut(QKeySequence::Italic);
    QAction *underlineAct = new QAction(QStringLiteral("下划线"), this);
    underlineAct->setShortcut(QKeySequence::Underline);
    QAction *strikeAct = new QAction(QStringLiteral("删除线"), this);
    strikeAct->setShortcut(QKeySequence(QStringLiteral("Alt+Shift+5")));
    QAction *inlineCodeAct = new QAction(QStringLiteral("行内代码"), this);
    inlineCodeAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+`")));
    QAction *highlightAct = new QAction(QStringLiteral("高亮"), this);
    highlightAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+H")));
    QAction *supAct = new QAction(QStringLiteral("上标"), this);
    QAction *subAct = new QAction(QStringLiteral("下标"), this);
    QAction *commentAct = new QAction(QStringLiteral("注释"), this);
    QAction *linkAct = new QAction(QStringLiteral("超链接"), this);
    linkAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+K")));
    QAction *imageAct = new QAction(QStringLiteral("插入图片…"), this);
    QAction *uploadAllImagesAct = new QAction(QStringLiteral("上传所有本地图片"), this);

    m_liveAction = new QAction(QStringLiteral("实时渲染"), this);
    m_liveAction->setCheckable(true);
    m_liveAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Alt+L")));
    m_readAction = new QAction(QStringLiteral("阅读模式"), this);
    m_readAction->setCheckable(true);
    m_sourceModeAction = new QAction(QStringLiteral("源码模式"), this);
    m_sourceModeAction->setCheckable(true);
    m_sourceModeAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+/")));
    m_splitAction = new QAction(QStringLiteral("分栏预览"), this);
    m_splitAction->setCheckable(true);
    m_splitAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+P")));

    QActionGroup *modeGroup = new QActionGroup(this);
    modeGroup->setExclusive(true);
    modeGroup->addAction(m_liveAction);
    modeGroup->addAction(m_readAction);
    modeGroup->addAction(m_sourceModeAction);
    modeGroup->addAction(m_splitAction);

    m_focusAction = new QAction(QStringLiteral("专注模式"), this);
    m_focusAction->setCheckable(true);
    m_focusAction->setShortcut(QKeySequence(QStringLiteral("F8")));
    m_typewriterAction = new QAction(QStringLiteral("打字机模式"), this);
    m_typewriterAction->setCheckable(true);
    m_typewriterAction->setShortcut(QKeySequence(QStringLiteral("F9")));
    QAction *fullScreenAct = new QAction(QStringLiteral("全屏"), this);
    fullScreenAct->setCheckable(true);
    fullScreenAct->setShortcut(QKeySequence(QStringLiteral("F11")));
    m_sidebarAction = new QAction(QStringLiteral("侧边栏"), this);
    m_sidebarAction->setCheckable(true);
    m_sidebarAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+L")));
    QAction *outlineAct = new QAction(QStringLiteral("大纲"), this);

    QAction *aboutAct = new QAction(QStringLiteral("关于 MarkWrite"), this);
    QAction *shortcutsAct = new QAction(QStringLiteral("快捷键参考"), this);

    // ---- 文件 ----
    QMenu *fileMenu = menuBar()->addMenu(QStringLiteral("文件"));
    fileMenu->addAction(newAct);
    fileMenu->addAction(openAct);
    fileMenu->addAction(quickOpenAct);
    fileMenu->addAction(openFolderAct);
    m_recentMenu = fileMenu->addMenu(QStringLiteral("最近打开"));
    fileMenu->addSeparator();
    fileMenu->addAction(saveAct);
    fileMenu->addAction(saveAsAct);
    fileMenu->addAction(reloadAct);
    QAction *historyAct = fileMenu->addAction(QStringLiteral("版本历史…"));
    connect(historyAct, &QAction::triggered, this, &MainWindow::showHistory);
    QAction *syncHistoryAct = fileMenu->addAction(QStringLiteral("同步版本到云端"));
    connect(syncHistoryAct, &QAction::triggered, this, [this]() {
        DocumentTab *tab = currentTab();
        if (!tab || tab->filePath().isEmpty()) {
            QMessageBox::information(this, QStringLiteral("云端版本历史"),
                                     QStringLiteral("请先保存文件，再同步版本历史。"));
            return;
        }
        statusBar()->showMessage(QStringLiteral("正在同步版本历史…"), 0);
        CloudSync::instance()->syncNow(tab->filePath());
    });
    QMenu *exportMenu = fileMenu->addMenu(QStringLiteral("导出"));
    exportMenu->addAction(exportHtmlAct);
    exportMenu->addAction(exportPdfAct);
    fileMenu->addAction(printAct);
    fileMenu->addSeparator();
    fileMenu->addAction(prefsAct);
    fileMenu->addSeparator();
    fileMenu->addAction(closeAct);
    fileMenu->addAction(quitAct);

    // ---- 编辑 ----
    QMenu *editMenu = menuBar()->addMenu(QStringLiteral("编辑"));
    editMenu->addAction(undoAct);
    editMenu->addAction(redoAct);
    editMenu->addSeparator();
    editMenu->addAction(cutAct);
    editMenu->addAction(copyAct);
    editMenu->addAction(pasteAct);
    editMenu->addAction(selectAllAct);
    editMenu->addSeparator();
    editMenu->addAction(findAct);
    editMenu->addAction(folderSearchAct);
    editMenu->addAction(replaceAct);
    editMenu->addSeparator();
    editMenu->addAction(copyHtmlAct);
    editMenu->addSeparator();
    editMenu->addAction(imageAct);
    editMenu->addAction(uploadAllImagesAct);
    editMenu->addAction(linkAct);

    // ---- 段落 ----
    QMenu *paraMenu = menuBar()->addMenu(QStringLiteral("段落"));
    QMenu *headingMenu = paraMenu->addMenu(QStringLiteral("标题"));
    for (int level = 1; level <= 6; ++level) {
        QAction *act = headingMenu->addAction(QStringLiteral("标题 %1").arg(level));
        act->setShortcut(QKeySequence(QStringLiteral("Ctrl+%1").arg(level)));
        connect(act, &QAction::triggered, this, [this, level]() { applyHeading(level); });
    }
    QAction *plainAct = paraMenu->addAction(QStringLiteral("正文"));
    plainAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+0")));
    connect(plainAct, &QAction::triggered, this, [this]() { applyHeading(0); });
    paraMenu->addSeparator();
    paraMenu->addAction(quoteAct);
    paraMenu->addAction(codeBlockAct);
    paraMenu->addAction(mathBlockAct);
    paraMenu->addSeparator();
    paraMenu->addAction(orderedListAct);
    paraMenu->addAction(bulletListAct);
    paraMenu->addAction(taskListAct);
    paraMenu->addSeparator();
    paraMenu->addAction(tableAct);
    paraMenu->addAction(ruleAct);
    paraMenu->addAction(tocAct);
    paraMenu->addAction(footnoteAct);
    paraMenu->addAction(frontMatterAct);

    // ---- 格式 ----
    QMenu *formatMenu = menuBar()->addMenu(QStringLiteral("格式"));
    formatMenu->addAction(boldAct);
    formatMenu->addAction(italicAct);
    formatMenu->addAction(underlineAct);
    formatMenu->addAction(strikeAct);
    formatMenu->addAction(inlineCodeAct);
    formatMenu->addAction(highlightAct);
    formatMenu->addAction(supAct);
    formatMenu->addAction(subAct);
    formatMenu->addSeparator();
    formatMenu->addAction(linkAct);
    QMenu *imageMenu = formatMenu->addMenu(QStringLiteral("图片"));
    m_imageMenu = imageMenu;
    populateImageMenu(imageMenu);
    formatMenu->addAction(commentAct);

    // ---- 发布（mdnice 风格）----
    QMenu *publishMenu = menuBar()->addMenu(QStringLiteral("发布"));
    publishMenu->addAction(wechatCopyAct);
    publishMenu->addAction(zhihuCopyAct);
    publishMenu->addSeparator();
    publishMenu->addAction(publishAct);
    publishMenu->addAction(copyHtmlAct);

    // ---- 视图 ----
    QMenu *viewMenu = menuBar()->addMenu(QStringLiteral("视图"));
    viewMenu->addAction(m_liveAction);
    viewMenu->addAction(m_readAction);
    viewMenu->addAction(m_sourceModeAction);
    viewMenu->addAction(m_splitAction);
    viewMenu->addAction(m_sidebarAction);
    viewMenu->addAction(outlineAct);
    viewMenu->addSeparator();
    viewMenu->addAction(m_focusAction);
    viewMenu->addAction(m_typewriterAction);
    viewMenu->addAction(fullScreenAct);

    // ---- 主题 ----
    QMenu *themeMenu = menuBar()->addMenu(QStringLiteral("主题"));
    m_themeGroup = new QActionGroup(this);
    m_themeGroup->setExclusive(true);
    for (const Theme &theme : Theme::all()) {
        QAction *act = themeMenu->addAction(theme.label);
        act->setCheckable(true);
        act->setData(theme.name);
        m_themeGroup->addAction(act);
        connect(act, &QAction::triggered, this, [this, theme]() { applyThemeByName(theme.name); });
    }

    // ---- 帮助 ----
    QMenu *helpMenu = menuBar()->addMenu(QStringLiteral("帮助"));
    helpMenu->addAction(shortcutsAct);
    helpMenu->addAction(aboutAct);

    // ---- wiring ----
    connect(newAct, &QAction::triggered, this, &MainWindow::newDocument);
    connect(openAct, &QAction::triggered, this, &MainWindow::openDocument);
    connect(openFolderAct, &QAction::triggered, this, &MainWindow::openFolder);
    connect(quickOpenAct, &QAction::triggered, this, &MainWindow::quickOpen);
    connect(reloadAct, &QAction::triggered, this, &MainWindow::reloadDocument);
    connect(saveAct, &QAction::triggered, this, &MainWindow::saveDocument);
    connect(saveAsAct, &QAction::triggered, this, &MainWindow::saveDocumentAs);
    connect(exportHtmlAct, &QAction::triggered, this, &MainWindow::exportHtml);
    connect(exportPdfAct, &QAction::triggered, this, &MainWindow::exportPdf);
    connect(printAct, &QAction::triggered, this, &MainWindow::printDocument);
    connect(prefsAct, &QAction::triggered, this, &MainWindow::showPreferences);
    connect(closeAct, &QAction::triggered, this, [this]() {
        if (m_tabs->count() > 0)
            closeTab(m_tabs->currentIndex());
    });
    connect(quitAct, &QAction::triggered, this, &MainWindow::close);

    connect(findAct, &QAction::triggered, this, &MainWindow::showFind);
    connect(folderSearchAct, &QAction::triggered, this, &MainWindow::folderSearch);
    connect(replaceAct, &QAction::triggered, this, &MainWindow::showReplace);
    connect(copyHtmlAct, &QAction::triggered, this, &MainWindow::copyAsHtml);
    connect(wechatCopyAct, &QAction::triggered, this, &MainWindow::copyForWechat);
    connect(zhihuCopyAct, &QAction::triggered, this, &MainWindow::copyForZhihu);
    connect(publishAct, &QAction::triggered, this, &MainWindow::publishToPlatforms);

    connect(undoAct, &QAction::triggered, this, [this]() {
        if (auto *ed = qobject_cast<QPlainTextEdit *>(QApplication::focusWidget()))
            ed->undo();
        else if (auto *e = activeEditor())
            e->undo();
    });
    connect(redoAct, &QAction::triggered, this, [this]() {
        if (auto *ed = qobject_cast<QPlainTextEdit *>(QApplication::focusWidget()))
            ed->redo();
        else if (auto *e = activeEditor())
            e->redo();
    });
    connect(cutAct, &QAction::triggered, this, []() {
        if (auto *ed = qobject_cast<QPlainTextEdit *>(QApplication::focusWidget()))
            ed->cut();
    });
    connect(copyAct, &QAction::triggered, this, []() {
        if (auto *ed = qobject_cast<QPlainTextEdit *>(QApplication::focusWidget()))
            ed->copy();
        else if (auto *browser = qobject_cast<QTextBrowser *>(QApplication::focusWidget()))
            browser->copy();
    });
    connect(pasteAct, &QAction::triggered, this, []() {
        if (auto *ed = qobject_cast<QPlainTextEdit *>(QApplication::focusWidget()))
            ed->paste();
    });
    connect(selectAllAct, &QAction::triggered, this, []() {
        if (auto *ed = qobject_cast<QPlainTextEdit *>(QApplication::focusWidget()))
            ed->selectAll();
        else if (auto *browser = qobject_cast<QTextBrowser *>(QApplication::focusWidget()))
            browser->selectAll();
    });

    connect(m_liveAction, &QAction::triggered, this, [this]() {
        applyMode(DocumentTab::LiveMode);
    });
    connect(m_readAction, &QAction::triggered, this, [this]() {
        applyMode(DocumentTab::ReadMode);
    });
    connect(m_sourceModeAction, &QAction::triggered, this, [this]() {
        applyMode(DocumentTab::SourceMode);
    });
    connect(m_splitAction, &QAction::triggered, this, [this]() {
        applyMode(DocumentTab::SplitMode);
    });
    connect(m_sidebarAction, &QAction::toggled, this, &MainWindow::toggleSidebar);
    connect(m_sidebarToggle, &QToolButton::toggled, this, [this](bool on) {
        {
            const QSignalBlocker blocker(m_sidebarAction);
            m_sidebarAction->setChecked(on);
        }
        toggleSidebar(on);
    });
    connect(m_sidebarAction, &QAction::toggled, m_sidebarToggle, [this](bool on) {
        if (m_sidebarToggle->isChecked() != on) {
            const QSignalBlocker blocker(m_sidebarToggle);
            m_sidebarToggle->setChecked(on);
        }
    });
    connect(m_modeButton, &QToolButton::clicked, this, [this](bool checked) {
        if (!currentTab())
            return;
        applyMode(checked ? DocumentTab::SourceMode : DocumentTab::LiveMode);
    });
    connect(m_focusAction, &QAction::toggled, this, &MainWindow::toggleFocusMode);
    connect(m_typewriterAction, &QAction::toggled, this, &MainWindow::toggleTypewriter);
    connect(fullScreenAct, &QAction::toggled, this, &MainWindow::toggleFullScreen);
    connect(aboutAct, &QAction::triggered, this, &MainWindow::showAbout);
    connect(shortcutsAct, &QAction::triggered, this, &MainWindow::showShortcuts);

    connect(quoteAct, &QAction::triggered, this, &MainWindow::toggleQuote);
    connect(codeBlockAct, &QAction::triggered, this, &MainWindow::insertCodeBlock);
    connect(mathBlockAct, &QAction::triggered, this, &MainWindow::insertMathBlock);
    connect(orderedListAct, &QAction::triggered, this, [this]() { applyList(1); });
    connect(bulletListAct, &QAction::triggered, this, [this]() { applyList(0); });
    connect(taskListAct, &QAction::triggered, this, [this]() { applyList(2); });
    connect(tableAct, &QAction::triggered, this, &MainWindow::insertTable);
    connect(ruleAct, &QAction::triggered, this, &MainWindow::insertHorizontalRule);
    connect(frontMatterAct, &QAction::triggered, this, &MainWindow::insertFrontMatter);
    connect(tocAct, &QAction::triggered, this, &MainWindow::insertToc);
    connect(footnoteAct, &QAction::triggered, this, &MainWindow::insertFootnote);

    connect(boldAct, &QAction::triggered, this, [this]() { wrapSelection(QStringLiteral("**"), QStringLiteral("**")); });
    connect(italicAct, &QAction::triggered, this, [this]() { wrapSelection(QStringLiteral("*"), QStringLiteral("*")); });
    connect(underlineAct, &QAction::triggered, this, [this]() { wrapSelection(QStringLiteral("<u>"), QStringLiteral("</u>")); });
    connect(strikeAct, &QAction::triggered, this, [this]() { wrapSelection(QStringLiteral("~~"), QStringLiteral("~~")); });
    connect(inlineCodeAct, &QAction::triggered, this, [this]() { wrapSelection(QStringLiteral("`"), QStringLiteral("`")); });
    connect(highlightAct, &QAction::triggered, this, &MainWindow::insertHighlight);
    connect(supAct, &QAction::triggered, this, &MainWindow::insertSuperscript);
    connect(subAct, &QAction::triggered, this, &MainWindow::insertSubscript);
    connect(commentAct, &QAction::triggered, this, &MainWindow::insertComment);
    connect(linkAct, &QAction::triggered, this, [this]() {
        bool ok = false;
        const QString url = QInputDialog::getText(this, QStringLiteral("插入链接"),
                                                  QStringLiteral("链接地址："), QLineEdit::Normal,
                                                  QStringLiteral("https://"), &ok);
        if (ok && !url.isEmpty())
            wrapSelection(QStringLiteral("["), QStringLiteral("](") + url + QStringLiteral(")"));
    });
    connect(imageAct, &QAction::triggered, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("插入图片"), QString(),
                                                          QStringLiteral("图片 (*.png *.jpg *.jpeg *.gif *.svg *.webp)"));
        if (path.isEmpty())
            return;
        insertImageFile(path);
    });
    connect(uploadAllImagesAct, &QAction::triggered,
            this, &MainWindow::uploadAllLocalImages);

    connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::onTabChanged);
    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &MainWindow::closeTab);

    connect(m_findBar, &FindBar::findNextRequested, this, &MainWindow::findNext);
    connect(m_findBar, &FindBar::replaceOneRequested, this, &MainWindow::replaceOne);
    connect(m_findBar, &FindBar::replaceAllRequested, this, &MainWindow::replaceAll);
    connect(m_findBar, &FindBar::closed, this, [this]() {
        if (currentTab())
            currentTab()->editor()->setFocus();
    });

    connect(m_outline, &QTreeWidget::itemClicked, this, &MainWindow::onOutlineItemClicked);
    connect(m_recentMenu, &QMenu::aboutToShow, this, &MainWindow::rebuildRecentMenu);
    connect(m_fileTree, &QTreeView::doubleClicked, this, [this](const QModelIndex &index) {
        const QString path = m_fileModel->filePath(index);
        if (QFileInfo(path).isFile())
            openFile(path);
    });
    connect(outlineAct, &QAction::triggered, this, [this]() {
        m_sidebarAction->setChecked(true);
        m_sideTabs->setCurrentIndex(1);
    });
    connect(m_outlineDock, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        m_sidebarAction->blockSignals(true);
        m_sidebarAction->setChecked(visible);
        m_sidebarAction->blockSignals(false);
    });

    m_autosaveTimer = new QTimer(this);
    connect(m_autosaveTimer, &QTimer::timeout, this, &MainWindow::autosave);

    loadSettings();
    applyImageSettings();
    syncImageInsertPolicyActions();
    applyTheme();
    applyEditorPreferences();
    statusBar()->setVisible(m_showStatusBar);
    if (m_focusAction) {
        QSignalBlocker blocker(m_focusAction);
        m_focusAction->setChecked(m_focusMode);
    }
    if (m_typewriterAction) {
        QSignalBlocker blocker(m_typewriterAction);
        m_typewriterAction->setChecked(m_typewriter);
    }

    if (!restoreSession())
        newDocument();

    if (m_autosaveMinutes > 0)
        m_autosaveTimer->start(m_autosaveMinutes * 60 * 1000);
}

DocumentTab *MainWindow::currentTab() const
{
    return qobject_cast<DocumentTab *>(m_tabs->currentWidget());
}

DocumentTab *MainWindow::createTab(const QString &path)
{
    DocumentTab *tab = new DocumentTab(m_tabs);
    tab->setTheme(m_theme);
    tab->setTypewriterMode(m_typewriter);
    tab->setFocusMode(m_focusMode);
    tab->setLineNumbersVisible(m_lineNumbers);
    tab->setNewlineStyle(m_newlineStyle);
    tab->vditor()->setSpellCheckEnabled(m_spellLanguage != QStringLiteral("off"));
    tab->vditor()->setZoomPercent(m_zoomPercent);
    tab->vditor()->setCtrlWheelZoom(m_ctrlWheelZoom);
    tab->editor()->setIndentWidth(m_indentWidth);
    tab->editor()->setAlignIndent(m_alignIndent);
    tab->editor()->setMatchBrackets(m_matchBrackets);

    QFont font(m_fontFamily.isEmpty() ? QFontDatabase::systemFont(QFontDatabase::FixedFont).family()
                                      : m_fontFamily);
    font.setPointSize(m_fontSize);
    tab->setEditorFont(font);

    const int index = m_tabs->addTab(tab, QStringLiteral("未命名"));
    m_tabs->setCurrentIndex(index);

    connect(tab, &DocumentTab::modificationChanged, this, [this, tab](bool modified) {
        const int i = m_tabs->indexOf(tab);
        if (i < 0)
            return;
        m_tabs->setTabText(i, (modified ? QStringLiteral("• ") : QString()) + tab->displayName());
        updateWindowTitle();
    });
    connect(tab, &DocumentTab::outlineChanged, this, [this, tab]() {
        if (tab == currentTab())
            rebuildOutline();
    });
    connect(tab, &DocumentTab::statisticsChanged, this, [this, tab](int chars, int words, int lines) {
        if (tab != currentTab())
            return;
        m_lastChars = chars;
        m_lastWords = words;
        m_lastLines = qMax(1, lines);
        m_lastMinutes = qMax(1, words / qMax(1, m_readingSpeed));
        m_wordsLabel->setText(QStringLiteral("%1 词").arg(words));
    });
    connect(tab, &DocumentTab::cursorPositionChanged, this, [this, tab](int line, int column) {
        if (tab != currentTab())
            return;
        m_positionLabel->setText(QStringLiteral("行 %1，列 %2").arg(line).arg(column));
    });
    connect(tab->vditor(), &VditorView::zoomChanged, this, [this](int percent) {
        m_zoomPercent = percent;
        if (m_preferencesPage && m_prefsOpen)
            m_preferencesPage->setZoomPercent(percent);
        saveSettings();
    });
    connect(tab, &DocumentTab::modeChanged, this, [this, tab](int mode) {
        if (tab != currentTab())
            return;
        syncModeActions(mode);
        updateModeButton();
    });
    connect(tab, &DocumentTab::externalChangeReloaded, this, [this, tab]() {
        if (tab == currentTab()) {
            rebuildOutline();
            updateStatus();
            updateWindowTitle();
        }
        statusBar()->showMessage(QStringLiteral("已同步外部文件的最新内容"), 3500);
    });
    connect(tab, &DocumentTab::externalConflictDetected, this, [this, tab]() {
        if (tab == currentTab()) {
            statusBar()->showMessage(
                QStringLiteral("文件已在外部被修改，请选择“保留我的修改”或“放弃修改并载入外部版本”"),
                6000);
        }
    });

    // LiveMode 的 Vditor 和源码模式的 QPlainTextEdit 都走同一个图片服务。
    connect(tab->vditor(), &VditorView::imagePasted, this,
            [this, tab](const QImage &image) { insertClipboardImage(image, tab); });
    connect(tab->vditor(), &VditorView::imagePlaceholderBrowseRequested, this,
            [this, tab](int line, int column, const QString &markdown) {
                if (tab == currentTab())
                    onImagePlaceholderBrowse(tab, line, column, markdown);
            });
    connect(tab->vditor(), &VditorView::imagePlaceholderPathEntered, this,
            [this, tab](int line, int column, const QString &markdown,
                        const QString &path) {
                if (tab == currentTab())
                    insertImageAtPlaceholderPath(tab, line, column, path, markdown);
            });
    connect(tab, &DocumentTab::imageContextMenuRequested, this,
            [this, tab](const QString &source) { showImageContextMenu(tab, source); });
    connect(tab->editor(), &MarkdownEditor::imagePasted, this,
            [this, tab](const QImage &image) { insertClipboardImage(image, tab); });

    // Typora 的默认姿态是“无分栏的阅读/写作视图”；双击正文进入源码模式。
    connect(tab->preview(), &PreviewView::doubleClicked, this, [this]() {
        applyMode(DocumentTab::SourceMode);
    });

    if (!path.isEmpty()) {
        QString error;
        if (!tab->loadFile(path, &error))
            QMessageBox::warning(this, QStringLiteral("打开失败"), error);
        addRecentFile(path);
        tab->setMode(DocumentTab::LiveMode);
    } else {
        tab->setMode(DocumentTab::LiveMode);
    }

    m_tabs->setTabText(index, tab->displayName());
    syncModeActions(tab->mode());
    rebuildOutline();
    updateWindowTitle();
    updateStatus();
    return tab;
}

void MainWindow::newDocument()
{
    DocumentTab *tab = createTab();
    tab->editor()->setFocus();
}

void MainWindow::openDocument()
{
    const QString startDir = m_recentFiles.isEmpty() ? QDir::homePath()
                                                     : QFileInfo(m_recentFiles.first()).absolutePath();
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("打开 Markdown"), startDir,
        QStringLiteral("Markdown (*.md *.markdown *.mdown *.txt);;所有文件 (*)"));
    if (path.isEmpty())
        return;
    openFile(path);
}

void MainWindow::openFolder()
{
    const QString dir = QFileDialog::getExistingDirectory(this, QStringLiteral("打开文件夹"),
                                                          QDir::homePath());
    if (!dir.isEmpty())
        openFolderPath(dir);
}

void MainWindow::openFolderPath(const QString &path)
{
    if (path.isEmpty())
        return;
    updateSidebarRoot(path);
    m_sidebarAction->setChecked(true);
    m_sideTabs->setCurrentIndex(0);
}

void MainWindow::updateSidebarRoot(const QString &path)
{
    m_fileModel->setRootPath(path);
    m_fileTree->setRootIndex(m_fileModel->index(path));
}

void MainWindow::openFile(const QString &rawPath)
{
    const QString path = normalizedFilePath(rawPath);
    if (path.isEmpty())
        return;
    for (int i = 0; i < m_tabs->count(); ++i) {
        DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i));
        if (tab && !tab->filePath().isEmpty() && sameFilePath(tab->filePath(), path)) {
            m_tabs->setCurrentIndex(i);
            updateWindowTitle();
            return;
        }
    }
    // Reuse the pristine untitled tab instead of stacking a second empty tab,
    // matching Typora's behaviour when a document is opened from the shell.
    if (m_tabs->count() == 1) {
        DocumentTab *only = qobject_cast<DocumentTab *>(m_tabs->widget(0));
        if (only && only->filePath().isEmpty()
            && only->markdown().trimmed().isEmpty()) {
            QString error;
            if (only->loadFile(path, &error)) {
                only->setMode(DocumentTab::LiveMode);
                only->setModified(false);
                addRecentFile(path);
                m_tabs->setTabText(m_tabs->indexOf(only), only->displayName());
                updateWindowTitle();
                return;
            }
        }
    }
    DocumentTab *opened = createTab(path);
    // A restored or auto-created blank tab should not linger next to the file
    // the user explicitly asked to open.
    for (int i = m_tabs->count() - 1; i >= 0; --i) {
        DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i));
        if (!tab || tab == opened)
            continue;
        if (tab->filePath().isEmpty()
            && tab->markdown().trimmed().isEmpty()) {
            m_tabs->removeTab(i);
            tab->deleteLater();
        }
    }
    m_tabs->setCurrentWidget(opened);
    updateWindowTitle();
}

QStringList MainWindow::openFilePaths() const
{
    QStringList paths;
    if (!m_tabs)
        return paths;
    for (int i = 0; i < m_tabs->count(); ++i) {
        DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i));
        if (tab && !tab->filePath().isEmpty())
            paths << normalizedFilePath(tab->filePath());
    }
    return paths;
}

bool MainWindow::exportCurrent(const QString &path, QString *error)
{
    DocumentTab *tab = currentTab();
    if (!tab) {
        if (error)
            *error = QStringLiteral("没有打开的文档");
        return false;
    }
    if (path.endsWith(QLatin1String(".pdf"), Qt::CaseInsensitive))
        tab->exportPdf(path, error);
    else
        tab->exportHtml(path, error);
    return error ? error->isEmpty() : true;
}

void MainWindow::setThemeName(const QString &name)
{
    applyThemeByName(name);
}

void MainWindow::setViewName(const QString &name)
{
    if (name == QLatin1String("live"))
        applyMode(DocumentTab::LiveMode);
    else if (name == QLatin1String("source"))
        applyMode(DocumentTab::SourceMode);
    else if (name == QLatin1String("split"))
        applyMode(DocumentTab::SplitMode);
    else
        applyMode(DocumentTab::ReadMode);
}

void MainWindow::setSidebarShown(bool visible)
{
    if (m_sidebarAction)
        m_sidebarAction->setChecked(visible);
}

bool MainWindow::saveDocument()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return false;
    if (tab->filePath().isEmpty())
        return saveDocumentAs();
    const bool hadExternalConflict = tab->hasExternalConflict();
    QString error;
    if (!tab->saveFile(tab->filePath(), &error)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"),
                             QStringLiteral("无法写入“%1”：\n%2\n\n文件可能正被其他程序占用或只读。")
                                 .arg(tab->displayName(), error.isEmpty()
                                                              ? QStringLiteral("未知错误")
                                                              : error));
        return false;
    }
    m_tabs->setTabText(m_tabs->currentIndex(), tab->displayName());
    addRecentFile(tab->filePath());
    if (hadExternalConflict)
        statusBar()->showMessage(QStringLiteral("已保存，本地内容已覆盖外部修改"), 3500);
    return true;
}

bool MainWindow::saveDocumentAs()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return false;
    const QString suggested = tab->filePath().isEmpty() ? QDir::homePath() + QStringLiteral("/未命名.md")
                                                        : tab->filePath();
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("保存 Markdown"), suggested,
                                                      QStringLiteral("Markdown (*.md);;所有文件 (*)"));
    if (path.isEmpty())
        return false;
    QString error;
    if (!tab->saveFile(path, &error)) {
        QMessageBox::warning(this, QStringLiteral("保存失败"), error);
        return false;
    }
    m_tabs->setTabText(m_tabs->currentIndex(), tab->displayName());
    addRecentFile(path);
    return true;
}

void MainWindow::exportHtml()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QString base = tab->filePath().isEmpty()
                             ? QDir::homePath() + QStringLiteral("/未命名")
                             : QFileInfo(tab->filePath()).absolutePath() + QLatin1Char('/')
                                   + QFileInfo(tab->filePath()).completeBaseName();
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出 HTML"),
                                                      base + QStringLiteral(".html"),
                                                      QStringLiteral("HTML (*.html)"));
    if (path.isEmpty())
        return;
    QString error;
    tab->exportHtml(path, &error);
    if (!error.isEmpty())
        QMessageBox::warning(this, QStringLiteral("导出失败"), error);
    else
        statusBar()->showMessage(QStringLiteral("已导出 %1").arg(path), 4000);
}

void MainWindow::exportPdf()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QString base = tab->filePath().isEmpty()
                             ? QDir::homePath() + QStringLiteral("/未命名")
                             : QFileInfo(tab->filePath()).absolutePath() + QLatin1Char('/')
                                   + QFileInfo(tab->filePath()).completeBaseName();
    const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("导出 PDF"),
                                                      base + QStringLiteral(".pdf"),
                                                      QStringLiteral("PDF (*.pdf)"));
    if (path.isEmpty())
        return;
    QString error;
    tab->exportPdf(path, &error);
    if (!error.isEmpty())
        QMessageBox::warning(this, QStringLiteral("导出失败"), error);
    else
        statusBar()->showMessage(QStringLiteral("已导出 %1").arg(path), 4000);
}

void MainWindow::showHistory()
{
    DocumentTab *tab = currentTab();
    if (!tab || tab->filePath().isEmpty()) {
        QMessageBox::information(this, QStringLiteral("版本历史"),
                                 QStringLiteral("请先保存文件，历史快照只针对已保存的文档。"));
        return;
    }
    HistoryDialog dialog(tab->filePath(), this);
    if (dialog.exec() == QDialog::Accepted) {
        tab->setMarkdown(dialog.selectedContent(), tab->filePath());
        tab->setModified(true);
        rebuildOutline();
        updateStatus();
        statusBar()->showMessage(QStringLiteral("已恢复到所选历史版本（尚未保存）"), 5000);
    }
}

void MainWindow::printDocument()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;

    // Typora opens a print preview first; Qt's preview dialog also hosts the
    // "打印" button, and the pages it shows come from the very same layout the
    // PDF export uses.
    QPrinter printer(QPrinter::HighResolution);
    printer.setPageSize(QPageSize(QPageSize::A4));
    printer.setPageMargins(QMarginsF(18, 18, 16, 16), QPageLayout::Millimeter);

    QPrintPreviewDialog preview(&printer, this);
    preview.setWindowTitle(QStringLiteral("打印预览 — MarkWrite"));
    preview.resize(1100, 860);
    connect(&preview, &QPrintPreviewDialog::paintRequested, tab,
            [tab](QPrinter *target) { tab->printToPrinter(target); });
    preview.exec();
}

bool MainWindow::maybeSave(DocumentTab *tab)
{
    if (!tab || !tab->isModified())
        return true;
    const QMessageBox::StandardButton answer = QMessageBox::warning(
        this, QStringLiteral("未保存的修改"),
        QStringLiteral("“%1”有未保存的修改，要保存吗？").arg(tab->displayName()),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
    if (answer == QMessageBox::Cancel)
        return false;
    if (answer == QMessageBox::Save) {
        m_tabs->setCurrentWidget(tab);
        if (saveDocument())
            return true;
        // 保存可能因外部程序占用、只读或磁盘错误失败；仍给用户一条关闭出口，
        // 避免“既保存不了又关不掉”的死循环。
        const QMessageBox::StandardButton discard = QMessageBox::warning(
            this, QStringLiteral("无法保存"),
            QStringLiteral("“%1”未能保存。要放弃未保存的修改并继续关闭吗？")
                .arg(tab->displayName()),
            QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel);
        return discard == QMessageBox::Discard;
    }
    return true;
}

void MainWindow::closeTab(int index)
{
    DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(index));
    if (!maybeSave(tab))
        return;
    m_tabs->removeTab(index);
    tab->deleteLater();
    if (m_tabs->count() == 0)
        newDocument();
    rebuildOutline();
}

void MainWindow::onTabChanged(int)
{
    DocumentTab *tab = currentTab();
    if (tab) {
        syncModeActions(tab->mode());
        // 状态栏的字数/统计属于当前文档，切换后必须立即刷新。
        tab->refreshMetrics();
    }
    rebuildOutline();
    updateWindowTitle();
    updateStatus();
    if (m_statsPanel && m_statsPanel->isVisible()) {
        m_statsPanel->hide();
        if (m_statsHideTimer)
            m_statsHideTimer->stop();
    }
}

void MainWindow::rebuildOutline()
{
    m_outline->clear();
    DocumentTab *tab = currentTab();
    if (!tab)
        return;

    const QVector<QPair<int, QString>> headings = tab->outline();
    const QStringList lines = tab->markdown().split(QLatin1Char('\n'));
    QVector<QTreeWidgetItem *> stack;
    for (const auto &entry : headings) {
        QTreeWidgetItem *item = new QTreeWidgetItem;
        item->setText(0, entry.second);
        item->setData(0, Qt::UserRole, entry.first);

        int level = 1;
        if (entry.first >= 0 && entry.first < lines.size()) {
            const QString text = lines.at(entry.first).trimmed();
            int hashes = 0;
            while (hashes < text.size() && text.at(hashes) == QLatin1Char('#'))
                ++hashes;
            level = qBound(1, hashes, 6);
        }

        while (!stack.isEmpty() && stack.size() >= level)
            stack.removeLast();
        if (stack.isEmpty())
            m_outline->addTopLevelItem(item);
        else
            stack.last()->addChild(item);
        stack.append(item);
    }
    m_outline->expandAll();
}

void MainWindow::onOutlineItemClicked(QTreeWidgetItem *item, int)
{
    DocumentTab *tab = currentTab();
    if (!tab || !item)
        return;
    const int blockNumber = item->data(0, Qt::UserRole).toInt();
    if (tab->mode() == DocumentTab::LiveMode || tab->mode() == DocumentTab::ReadMode)
        applyMode(DocumentTab::SourceMode);
    QTextBlock block = tab->editor()->document()->findBlockByNumber(blockNumber);
    if (!block.isValid())
        return;
    QTextCursor cursor(block);
    tab->editor()->setTextCursor(cursor);
    tab->editor()->centerCursor();
    tab->editor()->setFocus();
}

void MainWindow::showFind()
{
    m_findBar->setReplaceVisible(false);
    m_findBar->show();
    m_findBar->focusFind();
}

void MainWindow::showReplace()
{
    m_findBar->setReplaceVisible(true);
    m_findBar->show();
    m_findBar->focusFind();
}

void MainWindow::findNext(const QString &text, bool backward, bool caseSensitive)
{
    DocumentTab *tab = currentTab();
    if (!tab || text.isEmpty())
        return;
    if (tab->mode() != DocumentTab::SourceMode)
        applyMode(DocumentTab::SourceMode);
    QTextDocument::FindFlags flags;
    if (backward)
        flags |= QTextDocument::FindBackward;
    if (caseSensitive)
        flags |= QTextDocument::FindCaseSensitively;

    QTextDocument *doc = tab->editor()->document();
    QTextCursor cursor = doc->find(text, tab->editor()->textCursor(), flags);
    if (cursor.isNull())
        cursor = doc->find(text, backward ? doc->characterCount() : 0, flags);
    if (cursor.isNull()) {
        statusBar()->showMessage(QStringLiteral("未找到“%1”").arg(text), 3000);
        return;
    }
    tab->editor()->setTextCursor(cursor);
    tab->editor()->centerCursor();
}

void MainWindow::replaceOne(const QString &text, const QString &replacement, bool caseSensitive)
{
    DocumentTab *tab = currentTab();
    if (!tab || text.isEmpty())
        return;
    if (tab->mode() != DocumentTab::SourceMode)
        applyMode(DocumentTab::SourceMode);
    QTextCursor cursor = tab->editor()->textCursor();
    if (cursor.hasSelection() && cursor.selectedText() == text) {
        cursor.insertText(replacement);
        tab->editor()->setTextCursor(cursor);
    }
    findNext(text, false, caseSensitive);
}

void MainWindow::replaceAll(const QString &text, const QString &replacement, bool caseSensitive)
{
    DocumentTab *tab = currentTab();
    if (!tab || text.isEmpty())
        return;
    if (tab->mode() != DocumentTab::SourceMode)
        applyMode(DocumentTab::SourceMode);
    QTextDocument::FindFlags flags;
    if (caseSensitive)
        flags |= QTextDocument::FindCaseSensitively;

    QTextDocument *doc = tab->editor()->document();
    QTextCursor edit(doc);
    edit.beginEditBlock();
    int count = 0;
    QTextCursor found = doc->find(text, 0, flags);
    while (!found.isNull()) {
        found.insertText(replacement);
        ++count;
        found = doc->find(text, found, flags);
    }
    edit.endEditBlock();
    statusBar()->showMessage(QStringLiteral("已替换 %1 处").arg(count), 3000);
}

void MainWindow::updateStatus()
{
    DocumentTab *tab = currentTab();
    if (!tab) {
        updateModeButton();
        return;
    }
    const QTextCursor cursor = tab->editor()->textCursor();
    m_positionLabel->setText(QStringLiteral("行 %1，列 %2")
                                 .arg(cursor.blockNumber() + 1)
                                 .arg(cursor.positionInBlock() + 1));
    updateModeButton();
}

void MainWindow::showStatisticsMenu()
{
    if (!m_statsPanel)
        return;
    if (m_statsPanel->isVisible()) {
        m_statsPanel->hide();
        if (m_statsHideTimer)
            m_statsHideTimer->stop();
        return;
    }
    m_statsLines->setText(QStringLiteral("段落  %1").arg(m_lastLines));
    m_statsWords->setText(QStringLiteral("字数  %1").arg(m_lastWords));
    m_statsChars->setText(QStringLiteral("字符  %1").arg(m_lastChars));
    m_statsMinutes->setText(QStringLiteral("阅读时间  约 %1 分钟").arg(m_lastMinutes));
    m_statsPanel->adjustSize();
    const int x = width() - m_statsPanel->width() - 18;
    const int y = height() - statusBar()->height() - m_statsPanel->height() - 8;
    m_statsPanel->move(qMax(8, x), qMax(8, y));
    m_statsPanel->show();
    m_statsPanel->raise();
    if (m_statsHideTimer)
        m_statsHideTimer->start();
}

void MainWindow::updateWindowTitle()
{
    if (m_prefsOpen) {
        setWindowTitle(QStringLiteral("偏好设置 — MarkWrite"));
        return;
    }
    DocumentTab *tab = currentTab();
    if (!tab) {
        setWindowTitle(QStringLiteral("MarkWrite"));
        return;
    }
    setWindowTitle(QStringLiteral("%1%2 — MarkWrite")
                       .arg(tab->isModified() ? QStringLiteral("*") : QString(), tab->displayName()));
}

void MainWindow::setSourceMode(bool enabled)
{
    applyMode(enabled ? DocumentTab::SourceMode : DocumentTab::ReadMode);
}

void MainWindow::setSplitMode(bool enabled)
{
    applyMode(enabled ? DocumentTab::SplitMode : DocumentTab::ReadMode);
}

void MainWindow::setLiveMode(bool enabled)
{
    applyMode(enabled ? DocumentTab::LiveMode : DocumentTab::ReadMode);
}

void MainWindow::applyMode(int mode)
{
    if (mode < DocumentTab::ReadMode || mode > DocumentTab::LiveMode)
        return;

    m_sourceMode = (mode == DocumentTab::SourceMode);
    DocumentTab *tab = currentTab();
    const bool modeChanged = tab && tab->mode() != DocumentTab::Mode(mode);
    if (tab && modeChanged)
        tab->setMode(DocumentTab::Mode(mode));

    syncModeActions(mode);
    updateModeButton();

    if (tab) {
        if ((mode == DocumentTab::ReadMode || mode == DocumentTab::LiveMode) && tab->vditor())
            tab->vditor()->focusEditor();
        else
            tab->editor()->setFocus();
    }
}

void MainWindow::syncModeActions(int mode)
{
    QAction *actions[] = {m_liveAction, m_readAction, m_sourceModeAction, m_splitAction};
    const int modes[] = {DocumentTab::LiveMode, DocumentTab::ReadMode,
                         DocumentTab::SourceMode, DocumentTab::SplitMode};
    for (int i = 0; i < 4; ++i) {
        if (!actions[i])
            continue;
        actions[i]->blockSignals(true);
        actions[i]->setChecked(mode == modes[i]);
        actions[i]->blockSignals(false);
    }
}

void MainWindow::updateModeButton()
{
    if (!m_modeButton)
        return;
    DocumentTab *tab = currentTab();
    if (!tab) {
        m_modeButton->setEnabled(false);
        m_modeButton->setChecked(false);
        m_modeButton->setText(QStringLiteral("</>"));
        m_modeButton->setToolTip(QStringLiteral("启用源代码模式"));
        return;
    }
    m_modeButton->setEnabled(true);
    m_modeButton->setChecked(tab->mode() == DocumentTab::SourceMode);
    switch (tab->mode()) {
    case DocumentTab::SourceMode:
        m_modeButton->setText(QStringLiteral("</> 退出源代码模式"));
        m_modeButton->setToolTip(QStringLiteral("退出源代码模式"));
        break;
    case DocumentTab::SplitMode:
        m_modeButton->setText(QStringLiteral("分栏预览"));
        m_modeButton->setToolTip(QStringLiteral("启用源代码模式"));
        break;
    case DocumentTab::ReadMode:
        m_modeButton->setText(QStringLiteral("阅读模式"));
        m_modeButton->setToolTip(QStringLiteral("启用源代码模式"));
        break;
    case DocumentTab::LiveMode:
    default:
        m_modeButton->setText(QStringLiteral("</>"));
        m_modeButton->setToolTip(QStringLiteral("启用源代码模式"));
        break;
    }
}

void MainWindow::toggleTypewriter(bool enabled)
{
    m_typewriter = enabled;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i)))
            tab->setTypewriterMode(enabled);
    }
}

void MainWindow::toggleFocusMode(bool enabled)
{
    m_focusMode = enabled;
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i)))
            tab->setFocusMode(enabled);
    }
    if (enabled)
        m_sidebarAction->setChecked(false);
}

void MainWindow::toggleSidebar(bool visible)
{
    m_outlineDock->setVisible(visible);
}

void MainWindow::toggleFullScreen(bool enabled)
{
    if (enabled)
        showFullScreen();
    else
        showNormal();
}

void MainWindow::applyThemeByName(const QString &name)
{
    m_theme = Theme::byName(name);
    applyTheme();
}

void MainWindow::applyTheme()
{
    // 统一 Widgets 侧的调色板。夜间主题下仅靠样式表无法覆盖
    // QTreeView 的 viewport、QTabBar 的 native 绘制背景，会出现
    // “正文深色、侧栏浅色”的割裂；palette 是从根上解决该问题。
    QPalette palette;
    palette.setColor(QPalette::Window, QColor(m_theme.windowBg));
    palette.setColor(QPalette::WindowText, QColor(m_theme.previewFg));
    palette.setColor(QPalette::Base, QColor(m_theme.previewBg));
    palette.setColor(QPalette::AlternateBase, QColor(m_theme.currentLine));
    palette.setColor(QPalette::Text, QColor(m_theme.editorFg));
    palette.setColor(QPalette::PlaceholderText, QColor(m_theme.muted));
    palette.setColor(QPalette::Button, QColor(m_theme.editorBg));
    palette.setColor(QPalette::ButtonText, QColor(m_theme.editorFg));
    palette.setColor(QPalette::Highlight, QColor(m_theme.selectionBg));
    palette.setColor(QPalette::HighlightedText, QColor(m_theme.previewFg));
    palette.setColor(QPalette::ToolTipBase, QColor(m_theme.previewBg));
    palette.setColor(QPalette::ToolTipText, QColor(m_theme.previewFg));
    palette.setColor(QPalette::Disabled, QPalette::Text, QColor(m_theme.muted));
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, QColor(m_theme.muted));
    qApp->setPalette(palette);

    qApp->setStyleSheet(m_theme.appStyleSheet());
    QVector<bool> modified;
    modified.reserve(m_tabs->count());
    for (int i = 0; i < m_tabs->count(); ++i) {
        DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i));
        modified.append(tab ? tab->isModified() : false);
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i)))
            tab->setTheme(m_theme);
    }
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i))) {
            tab->setModified(modified.at(i));
            m_tabs->setTabText(i, (modified.at(i) ? QStringLiteral("• ") : QString()) + tab->displayName());
        }
    }
    if (m_themeGroup) {
        for (QAction *act : m_themeGroup->actions())
            act->setChecked(act->data().toString() == m_theme.name);
    }
}

void MainWindow::showPreferences()
{
    if (m_prefsOpen) {
        if (m_preferencesPage) {
            m_preferencesPage->show();
            m_preferencesPage->raise();
            m_preferencesPage->setFocus();
        }
        return;
    }

    if (!m_preferencesPage) {
        m_preferencesPage = new PreferencesPage(this);
        connect(m_preferencesPage, &PreferencesPage::closeRequested,
                this, &MainWindow::closePreferences);
        connect(m_preferencesPage, &PreferencesPage::settingsChanged, this,
                [this]() { applyPreferencesFromPage(false); });
        connect(m_preferencesPage, &PreferencesPage::clearRecentRequested, this, [this]() {
            m_recentFiles.clear();
            rebuildRecentMenu();
            saveSettings();
        });
        connect(m_preferencesPage, &PreferencesPage::exportHtmlRequested,
                this, &MainWindow::exportHtml);
        connect(m_preferencesPage, &PreferencesPage::exportPdfRequested,
                this, &MainWindow::exportPdf);
        connect(m_preferencesPage, &PreferencesPage::showAboutRequested,
                this, &MainWindow::showAbout);
        connect(m_preferencesPage, &PreferencesPage::checkUpdatesRequested,
                this, &MainWindow::checkUpdates);
        connect(m_preferencesPage, &PreferencesPage::shortcutsRequested,
                this, &MainWindow::showShortcuts);
    }

    m_preferencesPage->setFontFamily(
        m_fontFamily.isEmpty() ? QFontDatabase::systemFont(QFontDatabase::FixedFont).family()
                               : m_fontFamily);
    m_preferencesPage->setFontSize(m_fontSize);
    m_preferencesPage->setLineNumbers(m_lineNumbers);
    m_preferencesPage->setSpellLanguage(m_spellLanguage);
    m_preferencesPage->setIndentWidth(m_indentWidth);
    m_preferencesPage->setAlignIndent(m_alignIndent);
    m_preferencesPage->setMatchBrackets(m_matchBrackets);
    m_preferencesPage->setNewlineStyle(m_newlineStyle);
    m_preferencesPage->setZoomPercent(m_zoomPercent);
    m_preferencesPage->setCtrlWheelZoom(m_ctrlWheelZoom);
    m_preferencesPage->setReadingSpeed(m_readingSpeed);
    m_preferencesPage->setWritingModes(m_typewriter, m_focusMode);
    m_preferencesPage->setThemeName(m_theme.name);
    m_preferencesPage->setShowStatusBar(m_showStatusBar);
    m_preferencesPage->setAutosaveMinutes(m_autosaveMinutes);
    m_preferencesPage->setRestoreSession(m_restoreSession);
    m_preferencesPage->setRememberRecent(m_rememberRecent);
    m_preferencesPage->setImageSettings(m_imageUploaderMode, m_imageLocalFolder,
                                        m_picgoCliPath, m_picgoAppPath);
    m_preferencesPage->setImageSyntaxSettings(m_imagePreferRelative, m_imageAddDotSlash,
                                             m_imageEscapeUrl);
    const CloudSync::Config cloud = CloudSync::instance()->config();
    m_preferencesPage->setCloudSettings(cloud.enabled, cloud.baseUrl,
                                       cloud.username, cloud.password);

    m_prefsSidebarWasVisible = m_outlineDock->isVisible();
    m_prefsFindWasVisible = m_findBar->isVisible();

    m_prefsOpen = true;
    menuBar()->hide();
    statusBar()->hide();
    m_outlineDock->hide();
    m_findBar->hide();

    // 偏好页只是覆盖在客户区最上层，不隐藏标签页本身：
    // QWebEngineView 隐藏后再显示会丢合成表面，恢复时只剩黑底。
    m_preferencesPage->setGeometry(rect());
    m_preferencesPage->show();
    m_preferencesPage->raise();
    m_preferencesPage->setFocus();
    setWindowTitle(QStringLiteral("偏好设置 — MarkWrite"));
}

void MainWindow::closePreferences()
{
    if (!m_prefsOpen || !m_preferencesPage)
        return;

    applyPreferencesFromPage(true);
    m_preferencesPage->hide();
    m_prefsOpen = false;

    menuBar()->show();
    statusBar()->setVisible(m_showStatusBar);
    m_outlineDock->setVisible(m_prefsSidebarWasVisible);
    m_findBar->setVisible(m_prefsFindWasVisible);
    updateWindowTitle();

    if (DocumentTab *tab = currentTab()) {
        tab->raise();
        tab->update();
        tab->editor()->setFocus();
    }
}

void MainWindow::applyPreferencesFromPage(bool persist)
{
    if (!m_preferencesPage)
        return;

    m_fontFamily = m_preferencesPage->fontFamily();
    m_fontSize = m_preferencesPage->fontSize();
    m_lineNumbers = m_preferencesPage->lineNumbers();
    m_indentWidth = m_preferencesPage->indentWidth();
    m_alignIndent = m_preferencesPage->alignIndent();
    m_matchBrackets = m_preferencesPage->matchBrackets();
    m_newlineStyle = m_preferencesPage->newlineStyle();
    m_spellLanguage = m_preferencesPage->spellLanguage();
    m_zoomPercent = m_preferencesPage->zoomPercent();
    m_ctrlWheelZoom = m_preferencesPage->ctrlWheelZoom();
    m_readingSpeed = m_preferencesPage->readingSpeed();
    m_autosaveMinutes = m_preferencesPage->autosaveMinutes();
    m_restoreSession = m_preferencesPage->restoreSession();
    m_rememberRecent = m_preferencesPage->rememberRecent();
    m_showStatusBar = m_preferencesPage->showStatusBar();

    const bool typewriter = m_preferencesPage->typewriterMode();
    if (typewriter != m_typewriter) {
        if (m_typewriterAction) {
            QSignalBlocker blocker(m_typewriterAction);
            m_typewriterAction->setChecked(typewriter);
        }
        toggleTypewriter(typewriter);
    }
    const bool focusMode = m_preferencesPage->focusMode();
    if (focusMode != m_focusMode) {
        if (m_focusAction) {
            QSignalBlocker blocker(m_focusAction);
            m_focusAction->setChecked(focusMode);
        }
        toggleFocusMode(focusMode);
    }

    const bool spellEnabled = m_preferencesPage->spellCheck();
    if (m_spellButton && m_spellButton->isChecked() != spellEnabled) {
        const QSignalBlocker blocker(m_spellButton);
        m_spellButton->setChecked(spellEnabled);
    }

    const QString themeName = m_preferencesPage->themeName();
    if (!themeName.isEmpty() && themeName != m_theme.name)
        applyThemeByName(themeName);

    m_imageUploaderMode = m_preferencesPage->imageUploaderMode();
    m_imageLocalFolder = m_preferencesPage->imageLocalFolder();
    m_picgoCliPath = m_preferencesPage->picgoCliPath();
    m_picgoAppPath = m_preferencesPage->picgoAppPath();
    m_imagePreferRelative = m_preferencesPage->imagePreferRelativePath();
    m_imageAddDotSlash = m_preferencesPage->imageAddDotSlash();
    m_imageEscapeUrl = m_preferencesPage->imageEscapeImageUrl();

    applyEditorPreferences();
    applyImageSettings();

    if (persist) {
        CloudSync::Config cloudConfig;
        cloudConfig.enabled = m_preferencesPage->cloudEnabled();
        cloudConfig.baseUrl = m_preferencesPage->cloudUrl();
        cloudConfig.username = m_preferencesPage->cloudUsername();
        cloudConfig.password = m_preferencesPage->cloudPassword();
        CloudSync::instance()->applyConfig(cloudConfig);

        if (!m_rememberRecent) {
            m_recentFiles.clear();
            rebuildRecentMenu();
        }
        saveSettings();
        if (m_autosaveMinutes > 0)
            m_autosaveTimer->start(m_autosaveMinutes * 60 * 1000);
        else
            m_autosaveTimer->stop();
    }
}

void MainWindow::applyEditorPreferences()
{
    QFont font(m_fontFamily.isEmpty() ? QFontDatabase::systemFont(QFontDatabase::FixedFont).family()
                                      : m_fontFamily);
    font.setPointSize(m_fontSize);
    for (int i = 0; i < m_tabs->count(); ++i) {
        if (DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i))) {
            tab->setEditorFont(font);
            tab->setLineNumbersVisible(m_lineNumbers);
            tab->setNewlineStyle(m_newlineStyle);
            tab->editor()->setIndentWidth(m_indentWidth);
            tab->editor()->setAlignIndent(m_alignIndent);
            tab->editor()->setMatchBrackets(m_matchBrackets);
            tab->vditor()->setZoomPercent(m_zoomPercent);
            tab->vditor()->setCtrlWheelZoom(m_ctrlWheelZoom);
            tab->vditor()->setSpellCheckEnabled(m_spellLanguage != QStringLiteral("off"));
            tab->refreshMetrics();
        }
    }
}

void MainWindow::applyImageSettings()
{
    ImageUploader::Settings settings;
    settings.mode = m_imageUploaderMode;
    settings.localFolder = m_imageLocalFolder;
    settings.picgoCliPath = m_picgoCliPath;
    settings.picgoAppPath = m_picgoAppPath;
    settings.preferRelativePath = m_imagePreferRelative;
    settings.addDotSlash = m_imageAddDotSlash;
    settings.escapeImageUrl = m_imageEscapeUrl;
    m_imageService->setSettings(settings);
}

void MainWindow::populateImageMenu(QMenu *menu)
{
    if (!menu)
        return;
    menu->clear();

    QAction *insertAct = menu->addAction(QStringLiteral("插入图片…"));
    insertAct->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+I")));
    connect(insertAct, &QAction::triggered, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("插入图片"),
            currentTab() ? QFileInfo(currentTab()->filePath()).absolutePath() : QString(),
            QString::fromLatin1(kImageFileFilter));
        if (!path.isEmpty())
            insertImageFile(path);
    });

    QAction *insertLocalAct = menu->addAction(QStringLiteral("插入本地图片…"));
    connect(insertLocalAct, &QAction::triggered, this, [this]() {
        const QString path = QFileDialog::getOpenFileName(
            this, QStringLiteral("插入本地图片"),
            currentTab() ? QFileInfo(currentTab()->filePath()).absolutePath() : QString(),
            QString::fromLatin1(kImageFileFilter));
        if (!path.isEmpty())
            insertLocalImageFile(path);
    });
    menu->addSeparator();

    QAction *openLocationAct = menu->addAction(QStringLiteral("打开图片位置…"));
    connect(openLocationAct, &QAction::triggered, this, [this]() {
        DocumentTab *tab = currentTab();
        const QString source = imageSourceForAction(tab);
        if (!source.isEmpty())
            openImageLocation(source);
    });

    QAction *copyImageAct = menu->addAction(QStringLiteral("拷贝图片"));
    connect(copyImageAct, &QAction::triggered, this, [this]() {
        DocumentTab *tab = currentTab();
        const QString source = imageSourceForAction(tab);
        if (!source.isEmpty())
            copyImageFile(source);
    });

    QMenu *zoomMenu = menu->addMenu(QStringLiteral("缩放图片"));
    for (int percent : {25, 50, 75, 100, 125, 150, 175, 200}) {
        QAction *zoomAct = zoomMenu->addAction(QStringLiteral("%1%").arg(percent));
        connect(zoomAct, &QAction::triggered, this, [this, percent]() {
            DocumentTab *tab = currentTab();
            const QString source = imageSourceForAction(tab);
            if (!source.isEmpty())
                applyImageZoom(source, percent);
        });
    }

    QMenu *syntaxMenu = menu->addMenu(QStringLiteral("转换图片语法"));
    QAction *toMarkdownAct = syntaxMenu->addAction(QStringLiteral("Markdown  ![alt](src)"));
    connect(toMarkdownAct, &QAction::triggered, this, [this]() {
        DocumentTab *tab = currentTab();
        const QString source = imageSourceForAction(tab);
        if (!source.isEmpty())
            applyImageSyntaxConversion(source, false);
    });
    QAction *toHtmlAct = syntaxMenu->addAction(
        QStringLiteral("HTML  <img src=\"src\" alt=\"alt\" />"));
    connect(toHtmlAct, &QAction::triggered, this, [this]() {
        DocumentTab *tab = currentTab();
        const QString source = imageSourceForAction(tab);
        if (!source.isEmpty())
            applyImageSyntaxConversion(source, true);
    });

    QAction *deleteAct = menu->addAction(QStringLiteral("删除图片文件"));
    connect(deleteAct, &QAction::triggered, this, [this]() {
        DocumentTab *tab = currentTab();
        const QString source = imageSourceForAction(tab);
        if (!source.isEmpty())
            deleteImageFile(source);
    });
    menu->addSeparator();

    QAction *copyToAct = menu->addAction(QStringLiteral("复制图片到…"));
    connect(copyToAct, &QAction::triggered, this, [this]() {
        DocumentTab *tab = currentTab();
        const QString source = imageSourceForAction(tab);
        if (!source.isEmpty())
            copyImageTo(source);
    });

    QAction *moveToAct = menu->addAction(QStringLiteral("重命名/移动图片到…"));
    connect(moveToAct, &QAction::triggered, this, [this]() {
        DocumentTab *tab = currentTab();
        const QString source = imageSourceForAction(tab);
        if (!source.isEmpty())
            moveImageTo(source);
    });

    QAction *uploadAct = menu->addAction(QStringLiteral("上传图片"));
    connect(uploadAct, &QAction::triggered, this, [this]() {
        DocumentTab *tab = currentTab();
        const QString source = imageSourceForAction(tab);
        if (tab && !source.isEmpty())
            uploadImageSource(tab, source);
    });
    menu->addSeparator();

    QAction *copyAllAct = menu->addAction(QStringLiteral("复制所有图片到…"));
    connect(copyAllAct, &QAction::triggered, this, &MainWindow::copyAllImages);
    QAction *moveAllAct = menu->addAction(QStringLiteral("移动所有图片到…"));
    connect(moveAllAct, &QAction::triggered, this, &MainWindow::moveAllImages);
    QAction *uploadAllAct = menu->addAction(QStringLiteral("上传所有本地图片"));
    connect(uploadAllAct, &QAction::triggered, this, &MainWindow::uploadAllLocalImages);
    QAction *reloadAct = menu->addAction(QStringLiteral("重新加载所有图片"));
    connect(reloadAct, &QAction::triggered, this, [this]() {
        if (DocumentTab *tab = currentTab()) {
            tab->vditor()->reloadImages();
            statusBar()->showMessage(QStringLiteral("已重新加载所有图片"), 2500);
        }
    });
    menu->addSeparator();

    QMenu *insertPolicyMenu = menu->addMenu(QStringLiteral("当插入本地图片时"));
    QActionGroup *policyGroup = new QActionGroup(insertPolicyMenu);
    policyGroup->setExclusive(true);
    m_imageInsertCopyAction = insertPolicyMenu->addAction(QStringLiteral("复制到图片文件夹"));
    m_imageInsertCopyAction->setCheckable(true);
    policyGroup->addAction(m_imageInsertCopyAction);
    connect(m_imageInsertCopyAction, &QAction::triggered, this, [this]() {
        setImageInsertPolicy(QStringLiteral("folder"));
    });
    m_imageInsertOriginalAction = insertPolicyMenu->addAction(QStringLiteral("保持原路径"));
    m_imageInsertOriginalAction->setCheckable(true);
    policyGroup->addAction(m_imageInsertOriginalAction);
    connect(m_imageInsertOriginalAction, &QAction::triggered, this, [this]() {
        setImageInsertPolicy(QStringLiteral("original"));
    });
    syncImageInsertPolicyActions();

    QAction *rootAct = menu->addAction(QStringLiteral("设置图片根目录…"));
    connect(rootAct, &QAction::triggered, this, &MainWindow::setImageRootFolder);

    QAction *prefsAct = menu->addAction(QStringLiteral("全局图像设置…"));
    connect(prefsAct, &QAction::triggered, this, &MainWindow::showImagePreferences);
}

void MainWindow::syncImageInsertPolicyActions()
{
    if (m_imageInsertCopyAction) {
        QSignalBlocker blocker(m_imageInsertCopyAction);
        m_imageInsertCopyAction->setChecked(m_imageInsertPolicy == QStringLiteral("folder"));
    }
    if (m_imageInsertOriginalAction) {
        QSignalBlocker blocker(m_imageInsertOriginalAction);
        m_imageInsertOriginalAction->setChecked(m_imageInsertPolicy == QStringLiteral("original"));
    }
}

void MainWindow::setImageInsertPolicy(const QString &policy)
{
    m_imageInsertPolicy = policy == QStringLiteral("original")
        ? QStringLiteral("original") : QStringLiteral("folder");
    saveSettings();
    syncImageInsertPolicyActions();
    statusBar()->showMessage(
        m_imageInsertPolicy == QStringLiteral("original")
            ? QStringLiteral("插入本地图片时将保持原路径")
            : QStringLiteral("插入本地图片时将复制到图片文件夹"),
        3500);
}

void MainWindow::showImagePreferences()
{
    showPreferences();
    if (m_preferencesPage)
        m_preferencesPage->selectImagePage();
}

void MainWindow::setImageRootFolder()
{
    DocumentTab *tab = currentTab();
    const QString start = !m_imageRootFolder.isEmpty() && QDir(m_imageRootFolder).exists()
        ? m_imageRootFolder
        : (tab && !tab->filePath().isEmpty() ? QFileInfo(tab->filePath()).absolutePath()
                                             : QDir::currentPath());
    const QString folder = QFileDialog::getExistingDirectory(
        this, QStringLiteral("设置图片根目录"), start);
    if (folder.isEmpty())
        return;
    m_imageRootFolder = QDir::cleanPath(folder);
    saveSettings();
    statusBar()->showMessage(QStringLiteral("图片根目录已设置为：%1").arg(m_imageRootFolder), 5000);
}

QString MainWindow::imageSourceForAction(DocumentTab *tab) const
{
    if (!m_actionImageSource.trimmed().isEmpty())
        return m_actionImageSource;
    if (!tab)
        return QString();
    const QString markdown = tab->markdown();
    const QVector<ImageReference> refs = findImageReferences(markdown, tab->filePath());
    if (refs.isEmpty())
        return QString();
    if (refs.size() == 1)
        return refs.first().target;

    const int cursorLine = tab->cursorLine();
    for (const ImageReference &ref : refs) {
        int line = 1;
        for (int i = 0; i < ref.fullStart && i < markdown.size(); ++i) {
            if (markdown.at(i) == QLatin1Char('\n'))
                ++line;
        }
        if (line == cursorLine)
            return ref.target;
    }
    return refs.first().target;
}

QString MainWindow::resolvedPathForImage(const ImageReference &ref,
                                         const QString &documentPath) const
{
    if (ref.localPath.isEmpty())
        return QString();
    if (!QFileInfo::exists(ref.localPath) && !m_imageRootFolder.isEmpty()) {
        QString target = ref.target.trimmed();
        if (target.startsWith(QLatin1String("file://")))
            target = QUrl(target).toLocalFile();
        target = QUrl::fromPercentEncoding(target.toUtf8());
        if (!QDir::isAbsolutePath(target)) {
            const QString rooted = QDir(m_imageRootFolder).filePath(target);
            if (QFileInfo::exists(rooted))
                return QDir::cleanPath(rooted);
        }
    }
    return ref.localPath;
}

void MainWindow::insertImageFile(const QString &path)
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    if (tab->mode() == DocumentTab::ReadMode)
        applyMode(DocumentTab::LiveMode);

    const QString alt = QFileInfo(path).completeBaseName();
    QPointer<DocumentTab> guard(tab);
    statusBar()->showMessage(QStringLiteral("正在处理图片…"), 0);
    m_imageService->uploadFile(path, tab->filePath(),
                               [this, guard, alt](const ImageUploader::Result &result) {
        statusBar()->clearMessage();
        if (!guard)
            return;
        if (!result.ok) {
            statusBar()->showMessage(result.error, 6000);
            QMessageBox::warning(this, QStringLiteral("插入图片失败"), result.error);
            return;
        }
        insertImageMarkdown(result.target, alt, guard.data());
        if (result.uploaded)
            statusBar()->showMessage(QStringLiteral("图片已上传到图床并插入"), 4000);
        else if (!result.error.isEmpty())
            statusBar()->showMessage(result.error, 7000);
        else
            statusBar()->showMessage(QStringLiteral("图片已保存到 %1").arg(result.localPath), 5000);
    });
}

void MainWindow::insertLocalImageFile(const QString &path)
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    if (tab->mode() == DocumentTab::ReadMode)
        applyMode(DocumentTab::LiveMode);
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        QMessageBox::warning(this, QStringLiteral("插入本地图片"),
                             QStringLiteral("图片文件不存在：%1").arg(path));
        return;
    }
    const QString alt = info.completeBaseName();
    QPointer<DocumentTab> guard(tab);
    prepareLocalImageTarget(
        info.absoluteFilePath(), tab,
        [this, guard, alt](const QString &target, const QString &localPath) {
            if (!guard || target.isEmpty())
                return;
            insertImageMarkdown(target, alt, guard.data());
            if (!localPath.isEmpty())
                statusBar()->showMessage(QStringLiteral("图片已保存到 %1").arg(localPath), 5000);
            else
                statusBar()->showMessage(QStringLiteral("已插入本地图片"), 3000);
        });
}

void MainWindow::prepareLocalImageTarget(
    const QString &path, DocumentTab *tab,
    std::function<void(const QString &target, const QString &localPath)> callback)
{
    const QString documentPath = tab ? tab->filePath() : QString();
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        QMessageBox::warning(this, QStringLiteral("插入图片失败"),
                             QStringLiteral("图片文件不存在：%1").arg(path));
        if (callback)
            callback(QString(), QString());
        return;
    }
    const QString absolutePath = info.absoluteFilePath();
    if (m_imageInsertPolicy == QStringLiteral("original")) {
        if (callback) {
            callback(m_imageService->markdownTargetForLocalPath(absolutePath, documentPath),
                     QString());
        }
        return;
    }
    statusBar()->showMessage(QStringLiteral("正在保存图片…"), 0);
    m_imageService->saveLocalFile(
        absolutePath, documentPath, QString(),
        [this, callback](const ImageUploader::Result &result) {
            statusBar()->clearMessage();
            if (!result.ok) {
                statusBar()->showMessage(result.error, 6000);
                QMessageBox::warning(this, QStringLiteral("插入图片失败"), result.error);
                if (callback)
                    callback(QString(), QString());
                return;
            }
            if (callback)
                callback(result.target, result.localPath);
        });
}

void MainWindow::onImagePlaceholderBrowse(DocumentTab *tab, int line, int column,
                                          const QString &markdown)
{
    if (!tab || m_imagePlaceholderDialogOpen || tab != currentTab())
        return;
    const QString snapshot = markdown.isEmpty() ? tab->markdown() : markdown;
    const int offset = lineColumnToOffset(snapshot, line, column);
    if (offset < 5 || snapshot.mid(offset - 5, 5) != QLatin1String("![]()"))
        return;

    m_imagePlaceholderDialogOpen = true;
    const QString startDir = tab->filePath().isEmpty()
        ? QDir::currentPath()
        : QFileInfo(tab->filePath()).absolutePath();
    const QString path = QFileDialog::getOpenFileName(
        this, QStringLiteral("选择图片"), startDir, QString::fromLatin1(kImageFileFilter));
    m_imagePlaceholderDialogOpen = false;
    if (path.isEmpty()) {
        if (tab == currentTab())
            tab->vditor()->focusEditor();
        return;
    }
    insertLocalImageAtPlaceholder(tab, line, column, path, snapshot);
}

void MainWindow::insertImageAtPlaceholderPath(DocumentTab *tab, int line, int column,
                                              const QString &path, const QString &snapshot)
{
    if (!tab)
        return;
    QString target = path.trimmed();
    if (target.isEmpty())
        return;
    if (QDir::isAbsolutePath(target) && QFileInfo::exists(target)) {
        target = m_imageService->markdownTargetForLocalPath(target, tab->filePath());
    } else {
        target = QDir::fromNativeSeparators(target);
    }
    if (!target.isEmpty() && !target.startsWith(QLatin1Char('<'))
        && target.contains(QRegularExpression(QStringLiteral("\\s")))) {
        target = QStringLiteral("<%1>").arg(target);
    }
    const QString markdown = snapshot.isEmpty() ? tab->markdown() : snapshot;
    const QString imageMarkdown = makeImageMarkdown(target, QString());
    int newColumn = column;
    const QString updated = replaceEmptyImagePlaceholder(
        markdown, line, column, imageMarkdown, &newColumn);
    if (updated == markdown) {
        insertImageMarkdown(target, QString(), tab);
        return;
    }
    tab->replaceMarkdown(updated, line, qMax(1, newColumn));
    statusBar()->showMessage(QStringLiteral("已插入图片"), 2500);
}

void MainWindow::insertLocalImageAtPlaceholder(DocumentTab *tab, int line, int column,
                                               const QString &path, const QString &markdown)
{
    if (!tab)
        return;
    const QFileInfo info(path);
    if (!info.exists() || !info.isFile()) {
        QMessageBox::warning(this, QStringLiteral("插入图片失败"),
                             QStringLiteral("图片文件不存在：%1").arg(path));
        return;
    }
    const QString alt = info.completeBaseName();
    QPointer<DocumentTab> guard(tab);
    prepareLocalImageTarget(
        info.absoluteFilePath(), tab,
        [this, guard, line, column, alt, markdown](const QString &target,
                                                   const QString &localPath) {
            if (!guard || target.isEmpty())
                return;
            replacePlaceholderWithImage(guard.data(), line, column, target, alt, localPath,
                                        markdown);
        });
}

void MainWindow::replacePlaceholderWithImage(DocumentTab *tab, int line, int column,
                                             const QString &target, const QString &alt,
                                             const QString &localPath, const QString &snapshot)
{
    if (!tab)
        return;
    const QString markdown = snapshot.isEmpty() ? tab->markdown() : snapshot;
    const QString imageMarkdown = makeImageMarkdown(target, alt);
    int newColumn = column;
    const QString updated = replaceEmptyImagePlaceholder(
        markdown, line, column, imageMarkdown, &newColumn);
    if (updated == markdown) {
        insertImageMarkdown(target, alt, tab);
        return;
    }
    tab->replaceMarkdown(updated, line, qMax(1, newColumn));
    if (!localPath.isEmpty())
        statusBar()->showMessage(QStringLiteral("图片已保存到 %1").arg(localPath), 5000);
    else
        statusBar()->showMessage(QStringLiteral("已插入本地图片"), 3000);
}

void MainWindow::openImageLocation(const QString &source)
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QVector<ImageReference> matches =
        findImageReferencesForSource(tab->markdown(), tab->filePath(), source);
    QString path = matches.isEmpty()
        ? resolveLocalImagePath(source, tab->filePath())
        : resolvedPathForImage(matches.first(), tab->filePath());
    if (path.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("打开图片位置"),
                                 QStringLiteral("这张图片不是本地图片。"));
        return;
    }
    if (!QFileInfo::exists(path)) {
        QMessageBox::warning(this, QStringLiteral("打开图片位置"),
                             QStringLiteral("图片文件不存在：%1").arg(path));
        return;
    }
    QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(path).absolutePath()));
    statusBar()->showMessage(QStringLiteral("已打开图片所在文件夹"), 3000);
}

void MainWindow::copyImageFile(const QString &source)
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QVector<ImageReference> matches =
        findImageReferencesForSource(tab->markdown(), tab->filePath(), source);
    const QString path = matches.isEmpty()
        ? resolveLocalImagePath(source, tab->filePath())
        : resolvedPathForImage(matches.first(), tab->filePath());
    if (path.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("拷贝图片"),
                                 QStringLiteral("仅支持拷贝本地图片。"));
        return;
    }
    const QImage image(path);
    if (image.isNull()) {
        QMessageBox::warning(this, QStringLiteral("拷贝图片"),
                             QStringLiteral("无法读取图片文件：%1").arg(path));
        return;
    }
    QApplication::clipboard()->setImage(image);
    statusBar()->showMessage(QStringLiteral("已拷贝图片"), 2500);
}

void MainWindow::copyImageTo(const QString &source)
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QVector<ImageReference> matches =
        findImageReferencesForSource(tab->markdown(), tab->filePath(), source);
    if (!matches.isEmpty() && !matches.first().isLocal) {
        const QString downloadUrl = decodedImageTarget(matches.first());
        const QString docDir = tab->filePath().isEmpty()
            ? QDir::currentPath()
            : QFileInfo(tab->filePath()).absolutePath();
        const QString destination = QFileDialog::getSaveFileName(
            this, QStringLiteral("复制图片到"),
            QDir(docDir).filePath(remoteImageFileName(downloadUrl)),
            QString::fromLatin1(kImageFileFilter));
        if (destination.isEmpty())
            return;
        const QString finalDestination = QFileInfo(destination).absoluteFilePath();
        if (QFileInfo::exists(finalDestination) && !QFile::remove(finalDestination)) {
            QMessageBox::warning(this, QStringLiteral("复制图片失败"),
                                 QStringLiteral("无法覆盖目标文件：%1").arg(finalDestination));
            return;
        }
        statusBar()->showMessage(QStringLiteral("正在下载图片…"), 0);
        QPointer<DocumentTab> guard(tab);
        const QString sourceKey = source;
        downloadRemoteImage(
            this, downloadUrl, finalDestination,
            [this, guard, sourceKey, downloadUrl, finalDestination](bool ok,
                                                                  const QString &error) {
                statusBar()->clearMessage();
                if (!ok) {
                    QMessageBox::warning(this, QStringLiteral("复制图片失败"),
                                         error.isEmpty()
                                             ? QStringLiteral("无法下载图片")
                                             : error);
                    return;
                }
                if (!guard)
                    return;
                const QString newTarget = m_imageService->markdownTargetForLocalPath(
                    finalDestination, guard->filePath());
                const QString current = guard->markdown();
                QString updated = replaceImageTarget(
                    current, guard->filePath(), sourceKey, newTarget);
                if (updated == current) {
                    updated = replaceImageTarget(
                        current, guard->filePath(), downloadUrl, newTarget);
                }
                if (updated != current)
                    guard->replaceMarkdown(updated);
                statusBar()->showMessage(
                    QStringLiteral("线上图片已下载到 %1").arg(finalDestination), 5000);
            });
        return;
    }
    const QString path = matches.isEmpty()
        ? resolveLocalImagePath(source, tab->filePath())
        : resolvedPathForImage(matches.first(), tab->filePath());
    if (path.isEmpty() || !QFileInfo::exists(path)) {
        QMessageBox::information(this, QStringLiteral("复制图片到"),
                                 QStringLiteral("找不到可复制的本地图片文件。"));
        return;
    }
    const QString docDir = tab->filePath().isEmpty() ? QDir::currentPath()
                                                     : QFileInfo(tab->filePath()).absolutePath();
    const QString destination = QFileDialog::getSaveFileName(
        this, QStringLiteral("复制图片到"), QDir(docDir).filePath(QFileInfo(path).fileName()),
        QString::fromLatin1(kImageFileFilter));
    if (destination.isEmpty() || sameFilePath(path, destination))
        return;
    QDir().mkpath(QFileInfo(destination).absolutePath());
    if (QFileInfo::exists(destination) && !QFile::remove(destination)) {
        QMessageBox::warning(this, QStringLiteral("复制图片失败"),
                             QStringLiteral("无法覆盖目标文件：%1").arg(destination));
        return;
    }
    if (!QFile::copy(path, destination)) {
        QMessageBox::warning(this, QStringLiteral("复制图片失败"),
                             QStringLiteral("无法复制图片到：%1").arg(destination));
        return;
    }
    statusBar()->showMessage(QStringLiteral("图片已复制到 %1").arg(destination), 4500);
}

void MainWindow::moveImageTo(const QString &source)
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QVector<ImageReference> matches =
        findImageReferencesForSource(tab->markdown(), tab->filePath(), source);
    if (matches.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("重命名/移动图片"),
                                 QStringLiteral("当前文档中没有找到这张图片。"));
        return;
    }
    const ImageReference ref = matches.first();
    if (!ref.isLocal) {
        const QString downloadUrl = decodedImageTarget(ref);
        const QString docDir = tab->filePath().isEmpty()
            ? QDir::currentPath()
            : QFileInfo(tab->filePath()).absolutePath();
        const QString destination = QFileDialog::getSaveFileName(
            this, QStringLiteral("重命名/移动图片到"),
            QDir(docDir).filePath(remoteImageFileName(downloadUrl)),
            QString::fromLatin1(kImageFileFilter));
        if (destination.isEmpty())
            return;
        const QString finalDestination = QFileInfo(destination).absoluteFilePath();
        if (QFileInfo::exists(finalDestination)) {
            const auto answer = QMessageBox::question(
                this, QStringLiteral("重命名/移动图片"),
                QStringLiteral("目标文件已存在，是否覆盖？\n\n%1").arg(finalDestination));
            if (answer != QMessageBox::Yes)
                return;
            if (!QFile::remove(finalDestination)) {
                QMessageBox::warning(this, QStringLiteral("移动图片失败"),
                                     QStringLiteral("无法覆盖目标文件：%1").arg(finalDestination));
                return;
            }
        }
        statusBar()->showMessage(QStringLiteral("正在下载图片…"), 0);
        QPointer<DocumentTab> guard(tab);
        const QString sourceKey = source;
        downloadRemoteImage(
            this, downloadUrl, finalDestination,
            [this, guard, sourceKey, downloadUrl, finalDestination](bool ok,
                                                                  const QString &error) {
                statusBar()->clearMessage();
                if (!ok) {
                    QMessageBox::warning(this, QStringLiteral("移动图片失败"),
                                         error.isEmpty()
                                             ? QStringLiteral("无法下载图片")
                                             : error);
                    return;
                }
                if (!guard)
                    return;
                const QString newTarget = m_imageService->markdownTargetForLocalPath(
                    finalDestination, guard->filePath());
                const QString current = guard->markdown();
                QString updated = replaceImageTarget(
                    current, guard->filePath(), sourceKey, newTarget);
                if (updated == current) {
                    updated = replaceImageTarget(
                        current, guard->filePath(), downloadUrl, newTarget);
                }
                if (updated != current)
                    guard->replaceMarkdown(updated);
                statusBar()->showMessage(
                    QStringLiteral("线上图片已下载到 %1").arg(finalDestination), 5000);
            });
        return;
    }
    const QString referencePath = ref.localPath;
    const QString actualPath = resolvedPathForImage(ref, tab->filePath());
    if (actualPath.isEmpty() || !QFileInfo::exists(actualPath)) {
        QMessageBox::information(this, QStringLiteral("重命名/移动图片"),
                                 QStringLiteral("找不到可移动的本地图片文件。"));
        return;
    }
    const QString destination = QFileDialog::getSaveFileName(
        this, QStringLiteral("重命名/移动图片到"), actualPath,
        QString::fromLatin1(kImageFileFilter));
    if (destination.isEmpty() || sameFilePath(actualPath, destination))
        return;
    QDir().mkpath(QFileInfo(destination).absolutePath());
    if (QFileInfo::exists(destination)) {
        const auto answer = QMessageBox::question(
            this, QStringLiteral("重命名/移动图片"),
            QStringLiteral("目标文件已存在，是否覆盖？\n\n%1").arg(destination));
        if (answer != QMessageBox::Yes)
            return;
        if (!QFile::remove(destination)) {
            QMessageBox::warning(this, QStringLiteral("移动图片失败"),
                                 QStringLiteral("无法覆盖目标文件：%1").arg(destination));
            return;
        }
    }
    QString error;
    if (!moveLocalFile(actualPath, destination, &error)) {
        QMessageBox::warning(this, QStringLiteral("移动图片失败"), error);
        return;
    }
    const QString newTarget =
        m_imageService->markdownTargetForLocalPath(destination, tab->filePath());
    const QString currentMarkdown = tab->markdown();
    const QString updated = replaceLocalImagePath(
        currentMarkdown, tab->filePath(), referencePath, newTarget);
    if (updated != currentMarkdown)
        tab->replaceMarkdown(updated);
    statusBar()->showMessage(QStringLiteral("图片已移动到 %1").arg(destination), 4500);
}

void MainWindow::deleteImageFile(const QString &source)
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QVector<ImageReference> matches =
        findImageReferencesForSource(tab->markdown(), tab->filePath(), source);
    if (matches.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("删除图片文件"),
                                 QStringLiteral("当前文档中没有找到这张图片。"));
        return;
    }
    const QString path = resolvedPathForImage(matches.first(), tab->filePath());
    const auto answer = QMessageBox::question(
        this, QStringLiteral("删除图片文件"),
        QStringLiteral("确定要删除图片文件并从文档中移除引用吗？\n\n%1")
            .arg(path.isEmpty() ? matches.first().target : path),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes)
        return;
    if (!path.isEmpty() && QFileInfo::exists(path) && !QFile::remove(path)) {
        QMessageBox::warning(this, QStringLiteral("删除图片失败"),
                             QStringLiteral("无法删除图片文件：%1").arg(path));
        return;
    }
    const QString updated = removeImageReferences(
        tab->markdown(), tab->filePath(), source);
    tab->replaceMarkdown(updated);
    statusBar()->showMessage(QStringLiteral("已删除图片文件"), 3000);
}

void MainWindow::applyImageZoom(const QString &source, int percent)
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QString markdown = tab->markdown();
    const QString updated = setImageZoom(markdown, tab->filePath(), source, percent);
    if (updated == markdown) {
        statusBar()->showMessage(QStringLiteral("图片缩放：%1%").arg(percent), 2500);
        return;
    }
    tab->replaceMarkdown(updated);
    statusBar()->showMessage(QStringLiteral("图片缩放已设置为 %1%").arg(percent), 3000);
}

void MainWindow::applyImageSyntaxConversion(const QString &source, bool toHtml)
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QString markdown = tab->markdown();
    const QString updated = convertImageSyntax(markdown, tab->filePath(), source, toHtml);
    if (updated == markdown) {
        statusBar()->showMessage(
            toHtml ? QStringLiteral("图片已经是 HTML 语法")
                   : QStringLiteral("图片已经是 Markdown 语法"),
            3000);
        return;
    }
    tab->replaceMarkdown(updated);
    statusBar()->showMessage(
        toHtml ? QStringLiteral("已转换为 HTML 图片语法")
               : QStringLiteral("已转换为 Markdown 图片语法"),
        3000);
}

void MainWindow::copyAllImages()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QVector<ImageReference> refs = findImageReferences(tab->markdown(), tab->filePath());
    QStringList paths;
    QSet<QString> seen;
    for (const ImageReference &ref : refs) {
        if (!ref.isLocal)
            continue;
        const QString path = resolvedPathForImage(ref, tab->filePath());
        if (path.isEmpty())
            continue;
#ifdef Q_OS_WIN
        const QString key = path.toLower();
#else
        const QString key = path;
#endif
        if (seen.contains(key))
            continue;
        seen.insert(key);
        paths.append(path);
    }
    if (paths.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("复制所有图片"),
                                 QStringLiteral("当前文档中没有本地图片。"));
        return;
    }
    const QString folder = QFileDialog::getExistingDirectory(
        this, QStringLiteral("复制所有图片到"),
        tab->filePath().isEmpty() ? QDir::currentPath()
                                  : QFileInfo(tab->filePath()).absolutePath());
    if (folder.isEmpty())
        return;
    int copied = 0;
    int skipped = 0;
    QString firstError;
    for (const QString &path : paths) {
        if (!QFileInfo::exists(path)) {
            if (firstError.isEmpty())
                firstError = QStringLiteral("文件不存在：%1").arg(path);
            continue;
        }
        const QString destination = uniqueDestinationPath(
            folder, QFileInfo(path).fileName(), path);
        if (sameFilePath(path, destination)) {
            ++skipped;
            continue;
        }
        if (QFile::copy(path, destination)) {
            ++copied;
        } else if (firstError.isEmpty()) {
            firstError = QStringLiteral("无法复制：%1").arg(path);
        }
    }
    if (!firstError.isEmpty()) {
        QMessageBox::warning(
            this, QStringLiteral("复制所有图片"),
            QStringLiteral("已复制 %1 张图片，跳过 %2 张。\n\n%3")
                .arg(copied).arg(skipped).arg(firstError));
    } else {
        statusBar()->showMessage(
            QStringLiteral("已复制 %1 张图片到 %2").arg(copied).arg(folder), 5000);
    }
}

void MainWindow::moveAllImages()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QString originalMarkdown = tab->markdown();
    const QVector<ImageReference> refs =
        findImageReferences(originalMarkdown, tab->filePath());
    struct MoveEntry { QString referencePath; QString actualPath; };
    QVector<MoveEntry> entries;
    QSet<QString> seen;
    for (const ImageReference &ref : refs) {
        if (!ref.isLocal)
            continue;
        const QString actual = resolvedPathForImage(ref, tab->filePath());
        if (actual.isEmpty())
            continue;
#ifdef Q_OS_WIN
        const QString key = actual.toLower();
#else
        const QString key = actual;
#endif
        if (seen.contains(key))
            continue;
        seen.insert(key);
        entries.append({ ref.localPath, actual });
    }
    if (entries.isEmpty()) {
        QMessageBox::information(this, QStringLiteral("移动所有图片"),
                                 QStringLiteral("当前文档中没有本地图片。"));
        return;
    }
    const QString folder = QFileDialog::getExistingDirectory(
        this, QStringLiteral("移动所有图片到"),
        tab->filePath().isEmpty() ? QDir::currentPath()
                                  : QFileInfo(tab->filePath()).absolutePath());
    if (folder.isEmpty())
        return;

    QString updated = originalMarkdown;
    int moved = 0;
    int skipped = 0;
    QString firstError;
    for (const MoveEntry &entry : entries) {
        if (!QFileInfo::exists(entry.actualPath)) {
            if (firstError.isEmpty())
                firstError = QStringLiteral("文件不存在：%1").arg(entry.actualPath);
            continue;
        }
        const QString destination = uniqueDestinationPath(
            folder, QFileInfo(entry.actualPath).fileName(), entry.actualPath);
        if (sameFilePath(entry.actualPath, destination)) {
            ++skipped;
            continue;
        }
        QString error;
        if (!moveLocalFile(entry.actualPath, destination, &error)) {
            if (firstError.isEmpty())
                firstError = error;
            continue;
        }
        const QString newTarget =
            m_imageService->markdownTargetForLocalPath(destination, tab->filePath());
        updated = replaceLocalImagePath(
            updated, tab->filePath(), entry.referencePath, newTarget);
        ++moved;
    }
    if (updated != originalMarkdown)
        tab->replaceMarkdown(updated);
    if (!firstError.isEmpty()) {
        QMessageBox::warning(
            this, QStringLiteral("移动所有图片"),
            QStringLiteral("已移动 %1 张图片，跳过 %2 张。\n\n%3")
                .arg(moved).arg(skipped).arg(firstError));
    } else {
        statusBar()->showMessage(
            QStringLiteral("已移动 %1 张图片到 %2").arg(moved).arg(folder), 5000);
    }
}

void MainWindow::uploadAllLocalImages()
{
    DocumentTab *tab = currentTab();
    const QString title = QStringLiteral("上传所有本地图片");
    if (!tab) {
        QMessageBox::information(this, title, QStringLiteral("当前没有打开的文档。"));
        return;
    }
    if (m_imageUploadBusy) {
        statusBar()->showMessage(QStringLiteral("图片上传任务正在进行，请稍候…"), 3000);
        return;
    }

    const QVector<ImageReference> refs = findImageReferences(tab->markdown(), tab->filePath());
    QStringList paths;
    QSet<QString> seen;
    for (const ImageReference &ref : refs) {
        if (!ref.isLocal || ref.localPath.isEmpty())
            continue;
        const QFileInfo info(ref.localPath);
        QString key = info.exists() ? info.canonicalFilePath()
                                    : QDir::cleanPath(info.absoluteFilePath());
        if (key.isEmpty())
            key = QDir::cleanPath(info.absoluteFilePath());
#ifdef Q_OS_WIN
        key = key.toLower();
#endif
        if (seen.contains(key))
            continue;
        seen.insert(key);
        paths.append(QDir::cleanPath(info.absoluteFilePath()));
    }

    if (paths.isEmpty()) {
        QMessageBox::information(this, title,
                                 QStringLiteral("当前文档中没有找到需要上传的本地图片。"));
        return;
    }
    if (!m_imageService->canUploadToCloud()) {
        QMessageBox::information(
            this, title,
            QStringLiteral("尚未配置可用的图片上传服务。\n\n"
                           "请先打开“文件 → 偏好设置 → 图像”，配置 PicGo-Core 或 PicGo 应用，"
                           "再上传本地图片。"));
        return;
    }

    m_imageUploadBusy = true;
    uploadNextLocalImage(tab, paths, 0, 0, 0, QString());
}

void MainWindow::uploadNextLocalImage(DocumentTab *tab, const QStringList &paths, int index,
                                      int succeeded, int failed, const QString &firstError)
{
    QPointer<DocumentTab> guard(tab);
    if (!guard) {
        m_imageUploadBusy = false;
        statusBar()->clearMessage();
        return;
    }
    if (index >= paths.size()) {
        m_imageUploadBusy = false;
        if (failed == 0) {
            statusBar()->showMessage(
                QStringLiteral("已上传全部本地图片（共 %1 张）").arg(succeeded), 6000);
            return;
        }
        statusBar()->showMessage(
            QStringLiteral("图片上传完成：成功 %1 张，失败 %2 张").arg(succeeded).arg(failed),
            8000);
        QMessageBox::warning(
            this, QStringLiteral("上传所有本地图片"),
            QStringLiteral("图片上传完成：成功 %1 张，失败 %2 张。\n\n%3")
                .arg(succeeded).arg(failed).arg(firstError));
        return;
    }

    const QString path = paths.at(index);
    const int currentNumber = index + 1;
    statusBar()->showMessage(
        QStringLiteral("正在上传图片（%1/%2）：%3")
            .arg(currentNumber).arg(paths.size()).arg(QFileInfo(path).fileName()),
        0);

    m_imageService->uploadToCloud(
        path, guard->filePath(),
        [this, guard, paths, index, succeeded, failed, firstError, path](
            const ImageUploader::Result &result) {
            if (!guard) {
                m_imageUploadBusy = false;
                statusBar()->clearMessage();
                return;
            }
            int nextSucceeded = succeeded;
            int nextFailed = failed;
            QString nextFirstError = firstError;
            if (result.ok && result.uploaded && !result.target.trimmed().isEmpty()) {
                const QString currentMarkdown = guard->markdown();
                const QString updated = replaceLocalImagePath(
                    currentMarkdown, guard->filePath(), path, result.target);
                if (updated != currentMarkdown) {
                    guard->replaceMarkdown(updated);
                    ++nextSucceeded;
                } else {
                    ++nextFailed;
                    if (nextFirstError.isEmpty()) {
                        nextFirstError = QStringLiteral("%1：上传成功，但未在文档中找到对应的本地图片引用")
                                             .arg(QFileInfo(path).fileName());
                    }
                }
            } else {
                ++nextFailed;
                if (nextFirstError.isEmpty()) {
                    QString reason = result.error.trimmed();
                    if (reason.isEmpty())
                        reason = QStringLiteral("未知错误");
                    nextFirstError = QStringLiteral("%1：%2").arg(QFileInfo(path).fileName(), reason);
                }
            }
            QTimer::singleShot(0, this,
                               [this, guard, paths, index, nextSucceeded, nextFailed,
                                nextFirstError]() {
                if (!guard) {
                    m_imageUploadBusy = false;
                    statusBar()->clearMessage();
                    return;
                }
                uploadNextLocalImage(guard.data(), paths, index + 1, nextSucceeded,
                                     nextFailed, nextFirstError);
            });
        });
}

void MainWindow::showImageContextMenu(DocumentTab *tab, const QString &source)
{
    if (!tab)
        return;
    if (!m_imageMenu)
        m_imageMenu = new QMenu(this);
    if (m_imageMenu->actions().isEmpty())
        populateImageMenu(m_imageMenu);
    m_actionImageSource = source;
    m_imageMenu->exec(QCursor::pos());
    m_actionImageSource.clear();
}

void MainWindow::uploadImageSource(DocumentTab *tab, const QString &source)
{
    if (!tab)
        return;
    if (m_imageUploadBusy) {
        statusBar()->showMessage(QStringLiteral("图片上传任务正在进行，请稍候…"), 3000);
        return;
    }
    const QString localPath = resolveLocalImagePath(source, tab->filePath());
    if (localPath.isEmpty()) {
        statusBar()->showMessage(QStringLiteral("这张图片不是本地图片，无需上传。"), 4000);
        return;
    }
    const QFileInfo info(localPath);
    if (!info.exists() || !info.isFile()) {
        const QString message = QStringLiteral("本地图片文件不存在：%1").arg(localPath);
        statusBar()->showMessage(message, 6000);
        QMessageBox::warning(this, QStringLiteral("上传此图片"), message);
        return;
    }
    if (!m_imageService->canUploadToCloud()) {
        QMessageBox::information(
            this, QStringLiteral("上传此图片"),
            QStringLiteral("尚未配置可用的图片上传服务。\n\n"
                           "请先打开“文件 → 偏好设置 → 图像”，配置 PicGo-Core 或 PicGo 应用，"
                           "再上传这张图片。"));
        return;
    }

    m_imageUploadBusy = true;
    QPointer<DocumentTab> guard(tab);
    const QString fileName = info.fileName();
    statusBar()->showMessage(QStringLiteral("正在上传图片：%1").arg(fileName), 0);
    m_imageService->uploadToCloud(
        info.absoluteFilePath(), tab->filePath(),
        [this, guard, localPath, fileName](const ImageUploader::Result &result) {
            m_imageUploadBusy = false;
            if (!guard)
                return;
            if (!result.ok || !result.uploaded || result.target.trimmed().isEmpty()) {
                QString reason = result.error.trimmed();
                if (reason.isEmpty())
                    reason = QStringLiteral("未知错误");
                statusBar()->showMessage(QStringLiteral("图片上传失败：%1").arg(reason), 6000);
                QMessageBox::warning(this, QStringLiteral("上传此图片"), reason);
                return;
            }
            const QString currentMarkdown = guard->markdown();
            const QString updated = replaceLocalImagePath(
                currentMarkdown, guard->filePath(), localPath, result.target);
            if (updated != currentMarkdown) {
                guard->replaceMarkdown(updated);
                statusBar()->showMessage(
                    QStringLiteral("图片已上传并更新链接：%1").arg(fileName), 5000);
            } else {
                statusBar()->showMessage(
                    QStringLiteral("图片已上传，但未在文档中找到对应的本地图片引用"), 6000);
            }
        });
}

void MainWindow::insertClipboardImage(const QImage &image, DocumentTab *tab)
{
    if (!tab || image.isNull())
        return;
    QPointer<DocumentTab> guard(tab);
    statusBar()->showMessage(QStringLiteral("正在处理粘贴的图片…"), 0);
    m_imageService->uploadImage(image, tab->filePath(),
                                [this, guard](const ImageUploader::Result &result) {
        statusBar()->clearMessage();
        if (!guard)
            return;
        if (!result.ok) {
            statusBar()->showMessage(result.error, 6000);
            QMessageBox::warning(this, QStringLiteral("粘贴图片失败"), result.error);
            return;
        }
        insertImageMarkdown(result.target, QString(), guard.data());
        if (result.uploaded)
            statusBar()->showMessage(QStringLiteral("图片已上传到图床并插入"), 4000);
        else if (!result.error.isEmpty())
            statusBar()->showMessage(result.error, 7000);
        else
            statusBar()->showMessage(QStringLiteral("图片已保存到 %1").arg(result.localPath), 5000);
    });
}

void MainWindow::insertImageMarkdown(const QString &target, const QString &alt,
                                     DocumentTab *tab)
{
    if (!tab)
        return;
    const QString markdown = makeImageMarkdown(target, alt);

    if (tab->mode() == DocumentTab::SourceMode) {
        QTextCursor cursor = tab->editor()->textCursor();
        cursor.insertText(markdown);
        tab->editor()->setTextCursor(cursor);
        tab->editor()->setFocus();
    } else if (tab->mode() == DocumentTab::SplitMode) {
        tab->editor()->insertPlainText(markdown);
        tab->editor()->setFocus();
    } else {
        tab->vditor()->insertMarkdown(markdown);
        tab->vditor()->focusEditor();
    }
}

void MainWindow::showAbout()
{
    QMessageBox::about(this, QStringLiteral("关于 MarkWrite"),
                       QStringLiteral("<b>MarkWrite</b> — 按 Typora 视觉与交互重建的 Qt6 Markdown 编辑器<br/>"
                                      "主题：Github / Night / Pixyll / Whitey / Newsprint<br/>"
                                      "单栏阅读 + 源码模式 + 分栏预览；大纲 / 文件树 / 专注 / 打字机；"
                                      "查找替换、任务列表、公式块、Mermaid 占位、目录、导出 HTML/PDF。<br/><br/>"
                                      "纯手写实现，未复用任何第三方编辑器代码。"));
}

QString MainWindow::currentBrowseRoot() const
{
    if (DocumentTab *tab = currentTab()) {
        if (!tab->filePath().isEmpty())
            return QFileInfo(tab->filePath()).absolutePath();
    }
    if (m_fileTree && m_fileTree->rootIndex().isValid())
        return m_fileModel->filePath(m_fileTree->rootIndex());
    QSettings settings;
    const QString lastFolder = settings.value(QStringLiteral("files/lastFolder")).toString();
    if (!lastFolder.isEmpty() && QDir(lastFolder).exists())
        return lastFolder;
    return QDir::homePath();
}

void MainWindow::quickOpen()
{
    const QString root = currentBrowseRoot();
    QStringList paths = FileIndex::collectMarkdownFiles(root);
    // Recent files first when they belong to the current folder tree.
    for (auto it = m_recentFiles.crbegin(); it != m_recentFiles.crend(); ++it) {
        if (it->startsWith(root, Qt::CaseInsensitive))
            paths.removeAll(*it);
    }
    QStringList ordered = m_recentFiles + paths;
    QStringList seen;
    QStringList unique;
    for (const QString &path : ordered) {
        if (!seen.contains(path) && QFileInfo::exists(path)) {
            seen.append(path);
            unique.append(path);
        }
    }
    QuickOpenDialog dialog(unique, root, this);
    if (dialog.exec() == QDialog::Accepted && !dialog.selectedPath().isEmpty())
        openFile(dialog.selectedPath());
}

void MainWindow::folderSearch()
{
    const QString root = currentBrowseRoot();
    FolderSearchDialog dialog(root, this);
    if (dialog.exec() != QDialog::Accepted)
        return;
    const FileSearchHit hit = dialog.selectedHit();
    if (hit.path.isEmpty())
        return;
    openFile(hit.path);
    if (DocumentTab *tab = currentTab()) {
        if (tab->mode() == DocumentTab::ReadMode)
            applyMode(DocumentTab::LiveMode);
        tab->editor()->gotoLine(hit.line, hit.column, 0);
        tab->editor()->setFocus();
    }
}

void MainWindow::reloadDocument()
{
    DocumentTab *tab = currentTab();
    if (!tab || tab->filePath().isEmpty())
        return;
    if (tab->isModified()) {
        const int choice = QMessageBox::warning(
            this, QStringLiteral("重新载入"),
            QStringLiteral("当前文档有未保存的修改，重新载入会丢弃这些修改。"),
            QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
            QMessageBox::Cancel);
        if (choice == QMessageBox::Cancel)
            return;
        if (choice == QMessageBox::Save && !saveDocument())
            return;
    }
    QString error;
    if (!tab->loadFile(tab->filePath(), &error)) {
        QMessageBox::warning(this, QStringLiteral("重新载入失败"), error);
        return;
    }
    statusBar()->showMessage(QStringLiteral("已重新载入"), 2500);
}

void MainWindow::copyAsHtml()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QString markdown = tab->markdown();
    const QString baseDir = tab->filePath().isEmpty() ? QString()
                                                       : QFileInfo(tab->filePath()).absolutePath();
    MarkdownRenderer renderer;
    const QString html = renderer.renderDocument(markdown, baseDir);
    RichClipboard::copyHtml(html, markdown);
    statusBar()->showMessage(QStringLiteral("已复制为 HTML"), 2500);
}

void MainWindow::copyForWechat()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QString markdown = tab->markdown();
    if (markdown.trimmed().isEmpty()) {
        statusBar()->showMessage(QStringLiteral("当前文档为空，没有可复制的内容"), 2500);
        return;
    }
    const QString baseDir = tab->filePath().isEmpty() ? QString()
                                                       : QFileInfo(tab->filePath()).absolutePath();
    const QString html = MdniceFormatter::render(markdown, mdniceOptionsFromSettings(), baseDir,
                                                 MdniceFormatter::WeChat);
    RichClipboard::copyHtml(html);
    statusBar()->showMessage(QStringLiteral("已复制公众号 mdnice 排版 HTML，粘贴到图文编辑器即可"), 3500);
}

void MainWindow::copyForZhihu()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return;
    const QString markdown = tab->markdown();
    if (markdown.trimmed().isEmpty()) {
        statusBar()->showMessage(QStringLiteral("当前文档为空，没有可复制的内容"), 2500);
        return;
    }
    const QString baseDir = tab->filePath().isEmpty() ? QString()
                                                       : QFileInfo(tab->filePath()).absolutePath();
    const QString html = MdniceFormatter::render(markdown, mdniceOptionsFromSettings(), baseDir,
                                                 MdniceFormatter::Zhihu);
    RichClipboard::copyHtml(html);
    statusBar()->showMessage(QStringLiteral("已复制知乎排版 HTML，粘贴到知乎编辑器即可"), 3500);
}

void MainWindow::publishToPlatforms()
{
    DocumentTab *tab = currentTab();
    if (!tab) {
        QMessageBox::information(this, QStringLiteral("发布"), QStringLiteral("请先打开一篇文档。"));
        return;
    }
    const QString markdown = tab->markdown();
    if (markdown.trimmed().isEmpty()) {
        QMessageBox::information(this, QStringLiteral("发布"), QStringLiteral("当前文档为空。"));
        return;
    }
    const QString baseDir = tab->filePath().isEmpty() ? QString()
                                                       : QFileInfo(tab->filePath()).absolutePath();
    PublishDialog dialog(markdown, baseDir, this);
    if (dialog.exec() != QDialog::Accepted)
        return;

    RichClipboard::copyHtml(dialog.html());

    if (dialog.copyOnly()) {
        statusBar()->showMessage(QStringLiteral("已复制 mdnice HTML"), 3000);
        return;
    }

    const QStringList selected = dialog.selectedPlatforms();
    int opened = 0;
    for (const PublishDialog::Platform &platform : PublishDialog::platforms()) {
        if (!selected.contains(platform.id) || platform.url.isEmpty())
            continue;
        if (platform.id == QStringLiteral("wechat")) {
            // 公众号没有稳定的公开“新建图文”深链：token 只存在于当前登录会话里。
            // 在应用内打开后台，登录后读取 token 并自动进入图文编辑器。
            WeChatPublishWindow *assistant = new WeChatPublishWindow(dialog.html(), this);
            assistant->setAttribute(Qt::WA_DeleteOnClose);
            assistant->show();
        } else {
            QDesktopServices::openUrl(QUrl(platform.url));
        }
        ++opened;
    }
    statusBar()->showMessage(
        QStringLiteral("已复制排版并打开 %1 个平台，登录后 Ctrl+V 粘贴发布").arg(opened), 5000);
}

void MainWindow::showShortcuts()
{
    QMessageBox::information(
        this, QStringLiteral("快捷键参考"),
        QStringLiteral("<b>常用快捷键</b><br/>"
                       "Ctrl+N 新建 · Ctrl+O 打开 · Ctrl+P 快速打开 · Ctrl+S 保存 · Ctrl+W 关闭<br/>"
                       "Ctrl+R 重新载入 · Ctrl+Shift+F 文件夹搜索<br/>"
                       "Ctrl+B 加粗 · Ctrl+I 斜体 · Ctrl+U 下划线 · Ctrl+K 链接<br/>"
                       "Ctrl+F 查找 · Ctrl+H 替换 · Ctrl+/ 源码模式 · Ctrl+Shift+P 分栏<br/>"
                       "Ctrl+1…6 标题 · Ctrl+0 正文 · Ctrl+T 表格<br/>"
                       "F8 专注 · F9 打字机 · F11 全屏 · Ctrl+Shift+L 侧边栏"));
}

void MainWindow::checkUpdates()
{
    QMessageBox::information(
        this, QStringLiteral("检查更新"),
        QStringLiteral("<b>MarkWrite 0.3.0</b><br/>"
                       "当前为本地构建版本，自动更新服务尚未接入。<br/>"
                       "如需新版本，请从项目的发布页面下载最新安装包。"));
}

void MainWindow::addRecentFile(const QString &path)
{
    if (!m_rememberRecent)
        return;
    m_recentFiles.removeAll(path);
    m_recentFiles.prepend(path);
    while (m_recentFiles.size() > 8)
        m_recentFiles.removeLast();
}

void MainWindow::rebuildRecentMenu()
{
    m_recentMenu->clear();
    if (m_recentFiles.isEmpty()) {
        QAction *empty = m_recentMenu->addAction(QStringLiteral("（无）"));
        empty->setEnabled(false);
        return;
    }
    for (const QString &path : m_recentFiles) {
        QAction *act = m_recentMenu->addAction(QFileInfo(path).fileName());
        act->setToolTip(path);
        connect(act, &QAction::triggered, this, [this, path]() { openFile(path); });
    }
}

void MainWindow::loadSettings()
{
    QSettings settings;
    m_theme = Theme::byName(settings.value(QStringLiteral("editor/theme"), QStringLiteral("github")).toString());
    m_typewriter = settings.value(QStringLiteral("editor/typewriter"), false).toBool();
    m_focusMode = settings.value(QStringLiteral("editor/focusMode"), false).toBool();
    m_recentFiles = settings.value(QStringLiteral("editor/recentFiles")).toStringList();

    m_fontFamily = settings.value(QStringLiteral("editor/fontFamily")).toString();
    m_fontSize = settings.value(QStringLiteral("editor/fontSize"), 12).toInt();
    m_lineNumbers = settings.value(QStringLiteral("editor/lineNumbers"), false).toBool();
    m_indentWidth = settings.value(QStringLiteral("editor/indentWidth"), 2).toInt();
    m_alignIndent = settings.value(QStringLiteral("editor/alignIndent"), false).toBool();
    m_matchBrackets = settings.value(QStringLiteral("editor/matchBrackets"), true).toBool();
    m_newlineStyle = settings.value(QStringLiteral("editor/newlineStyle"), QStringLiteral("CRLF")).toString();
    const bool oldSpell = settings.value(QStringLiteral("editor/spellCheckEnabled"), true).toBool();
    m_spellLanguage = settings.value(QStringLiteral("editor/spellLanguage"),
                                     oldSpell ? QStringLiteral("auto") : QStringLiteral("off")).toString();
    m_zoomPercent = settings.value(QStringLiteral("view/zoomPercent"), 100).toInt();
    m_ctrlWheelZoom = settings.value(QStringLiteral("view/ctrlWheelZoom"), false).toBool();
    m_readingSpeed = settings.value(QStringLiteral("editor/readingSpeed"), 382).toInt();
    m_autosaveMinutes = settings.value(QStringLiteral("editor/autosaveMinutes"), 5).toInt();
    m_restoreSession = settings.value(QStringLiteral("editor/restoreSession"), true).toBool();
    m_showStatusBar = settings.value(QStringLiteral("window/showStatusBar"), true).toBool();
    m_rememberRecent = settings.value(QStringLiteral("files/rememberRecent"), true).toBool();

    m_imageUploaderMode = settings.value(QStringLiteral("image/uploader"),
                                         QStringLiteral("auto")).toString();
    m_imageLocalFolder = settings.value(QStringLiteral("image/localFolder")).toString();
    m_picgoCliPath = settings.value(QStringLiteral("image/picgoCliPath")).toString();
    m_picgoAppPath = settings.value(QStringLiteral("image/picgoAppPath")).toString();
    m_imagePreferRelative = settings.value(QStringLiteral("image/preferRelativePath"), true).toBool();
    m_imageAddDotSlash = settings.value(QStringLiteral("image/addDotSlash"), false).toBool();
    m_imageEscapeUrl = settings.value(QStringLiteral("image/escapeImageUrl"), false).toBool();
    const QString insertPolicy = settings.value(QStringLiteral("image/insertPolicy"),
                                                QStringLiteral("folder")).toString();
    m_imageInsertPolicy = insertPolicy == QStringLiteral("original")
        ? QStringLiteral("original") : QStringLiteral("folder");
    m_imageRootFolder = settings.value(QStringLiteral("image/rootFolder")).toString();

    const QByteArray geometry = settings.value(QStringLiteral("window/geometry")).toByteArray();
    if (!geometry.isEmpty())
        restoreGeometry(geometry);
    const QByteArray state = settings.value(QStringLiteral("window/state")).toByteArray();
    if (!state.isEmpty())
        restoreState(state);

    const QString lastFolder = settings.value(QStringLiteral("files/lastFolder")).toString();
    if (!lastFolder.isEmpty() && QDir(lastFolder).exists())
        updateSidebarRoot(lastFolder);
}

void MainWindow::saveSettings()
{
    QSettings settings;
    settings.setValue(QStringLiteral("editor/theme"), m_theme.name);
    settings.setValue(QStringLiteral("editor/typewriter"), m_typewriter);
    settings.setValue(QStringLiteral("editor/focusMode"), m_focusMode);
    settings.setValue(QStringLiteral("editor/recentFiles"), m_recentFiles);
    settings.setValue(QStringLiteral("editor/fontFamily"), m_fontFamily);
    settings.setValue(QStringLiteral("editor/fontSize"), m_fontSize);
    settings.setValue(QStringLiteral("editor/lineNumbers"), m_lineNumbers);
    settings.setValue(QStringLiteral("editor/indentWidth"), m_indentWidth);
    settings.setValue(QStringLiteral("editor/alignIndent"), m_alignIndent);
    settings.setValue(QStringLiteral("editor/matchBrackets"), m_matchBrackets);
    settings.setValue(QStringLiteral("editor/newlineStyle"), m_newlineStyle);
    settings.setValue(QStringLiteral("editor/spellLanguage"), m_spellLanguage);
    settings.setValue(QStringLiteral("editor/spellCheckEnabled"), m_spellLanguage != QStringLiteral("off"));
    settings.setValue(QStringLiteral("view/zoomPercent"), m_zoomPercent);
    settings.setValue(QStringLiteral("view/ctrlWheelZoom"), m_ctrlWheelZoom);
    settings.setValue(QStringLiteral("editor/readingSpeed"), m_readingSpeed);
    settings.setValue(QStringLiteral("editor/autosaveMinutes"), m_autosaveMinutes);
    settings.setValue(QStringLiteral("editor/restoreSession"), m_restoreSession);
    settings.setValue(QStringLiteral("window/showStatusBar"), m_showStatusBar);
    settings.setValue(QStringLiteral("files/rememberRecent"), m_rememberRecent);
    settings.setValue(QStringLiteral("image/uploader"), m_imageUploaderMode);
    settings.setValue(QStringLiteral("image/localFolder"), m_imageLocalFolder);
    settings.setValue(QStringLiteral("image/picgoCliPath"), m_picgoCliPath);
    settings.setValue(QStringLiteral("image/picgoAppPath"), m_picgoAppPath);
    settings.setValue(QStringLiteral("image/preferRelativePath"), m_imagePreferRelative);
    settings.setValue(QStringLiteral("image/addDotSlash"), m_imageAddDotSlash);
    settings.setValue(QStringLiteral("image/escapeImageUrl"), m_imageEscapeUrl);
    settings.setValue(QStringLiteral("image/insertPolicy"), m_imageInsertPolicy);
    settings.setValue(QStringLiteral("image/rootFolder"), m_imageRootFolder);
    settings.setValue(QStringLiteral("files/lastFolder"), m_fileTree->rootIndex().isValid()
                                                              ? m_fileModel->filePath(m_fileTree->rootIndex())
                                                              : QString());
    settings.setValue(QStringLiteral("window/geometry"), saveGeometry());
    settings.setValue(QStringLiteral("window/state"), saveState());
}

void MainWindow::saveSession()
{
    if (!m_restoreSession) {
        QFile::remove(sessionFilePath());
        return;
    }

    QJsonArray docs;
    QSet<QString> savedPaths;
    for (int i = 0; i < m_tabs->count(); ++i) {
        DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i));
        if (!tab)
            continue;
        if (tab->filePath().isEmpty() && tab->markdown().trimmed().isEmpty())
            continue;
        if (!tab->filePath().isEmpty()) {
            const QString key = QFileInfo(tab->filePath()).absoluteFilePath().toLower();
            if (savedPaths.contains(key))
                continue;
            savedPaths.insert(key);
        }
        QJsonObject doc;
        doc.insert(QStringLiteral("path"), tab->filePath());
        doc.insert(QStringLiteral("content"), tab->markdown());
        doc.insert(QStringLiteral("modified"), tab->isModified());
        doc.insert(QStringLiteral("mode"), int(tab->mode()));
        docs.append(doc);
    }

    QJsonObject root;
    root.insert(QStringLiteral("version"), 1);
    root.insert(QStringLiteral("documents"), docs);

    QFile file(sessionFilePath());
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
}

bool MainWindow::restoreSession()
{
    if (qEnvironmentVariableIsSet("MARKWRITE_NO_SESSION"))
        return false;

    if (!m_restoreSession)
        return false;
    QFile file(sessionFilePath());
    if (!file.open(QIODevice::ReadOnly))
        return false;
    const QJsonDocument json = QJsonDocument::fromJson(file.readAll());
    file.close();
    if (!json.isObject())
        return false;

    const QJsonArray docs = json.object().value(QStringLiteral("documents")).toArray();
    if (docs.isEmpty())
        return false;

    // 同一路径只恢复一个标签；若历史上留下了未保存副本，优先磁盘态
    // （modified=false），避免把旧的脏缓冲区重新带回编辑器。
    QVector<QJsonObject> ordered;
    QHash<QString, int> pathIndex;
    for (const QJsonValue &value : docs) {
        const QJsonObject doc = value.toObject();
        const QString path = doc.value(QStringLiteral("path")).toString();
        if (path.isEmpty()) {
            ordered.append(doc);
            continue;
        }
        const QString key = QFileInfo(path).absoluteFilePath().toLower();
        if (!pathIndex.contains(key)) {
            pathIndex.insert(key, ordered.size());
            ordered.append(doc);
        } else {
            const int existing = pathIndex.value(key);
            if (ordered[existing].value(QStringLiteral("modified")).toBool()
                && !doc.value(QStringLiteral("modified")).toBool()) {
                ordered[existing] = doc;
            }
        }
    }

    int restored = 0;
    for (const QJsonObject &doc : ordered) {
        if (restored >= 12)
            break;
        const QString path = doc.value(QStringLiteral("path")).toString();
        const QString content = doc.value(QStringLiteral("content")).toString();
        const bool modified = doc.value(QStringLiteral("modified")).toBool();

        DocumentTab *tab = nullptr;
        if (!path.isEmpty() && QFileInfo::exists(path)) {
            createTab(path);
            tab = currentTab();
        } else if (!content.trimmed().isEmpty()) {
            tab = createTab();
            tab->setMarkdown(content);
        } else {
            continue;
        }
        if (tab) {
            if (modified && !content.isEmpty() && content != tab->markdown()) {
                tab->setMarkdown(content, path);
                tab->setModified(true);
            }
            const int mode = doc.value(QStringLiteral("mode")).toInt();
            if (mode >= DocumentTab::ReadMode && mode <= DocumentTab::SplitMode)
                tab->setMode(DocumentTab::Mode(mode));
            ++restored;
        }
    }
    return restored > 0;
}

void MainWindow::autosave()
{
    saveSession();
}

void MainWindow::closeEvent(QCloseEvent *event)
{
    if (m_prefsOpen)
        applyPreferencesFromPage(true);
    for (int i = 0; i < m_tabs->count(); ++i) {
        DocumentTab *tab = qobject_cast<DocumentTab *>(m_tabs->widget(i));
        if (tab && tab->isModified()) {
            m_tabs->setCurrentIndex(i);
            if (!maybeSave(tab)) {
                event->ignore();
                return;
            }
        }
    }
    saveSession();
    saveSettings();
    event->accept();
    // Qt WebEngine 6.12 在 Windows 上正常析构 QWebEngineView 时会触发
    // 0xC0000421（verifier.dll）退出崩溃。此时会话、设置与文件都以同步落盘，
    // 延后一拍直接结束进程，跳过栈上窗口/WebEngine 的析构路径。
    QApplication::setQuitOnLastWindowClosed(false);
    QTimer::singleShot(0, qApp, []() { ::exit(0); });
}

void MainWindow::resizeEvent(QResizeEvent *event)
{
    QMainWindow::resizeEvent(event);
    if (m_prefsOpen && m_preferencesPage)
        m_preferencesPage->setGeometry(rect());
}

void MainWindow::dragEnterEvent(QDragEnterEvent *event)
{
    if (event->mimeData()->hasUrls())
        event->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *event)
{
    const QList<QUrl> urls = event->mimeData()->urls();
    for (const QUrl &url : urls) {
        if (!url.isLocalFile())
            continue;
        const QString path = url.toLocalFile();
        const QString suffix = QFileInfo(path).suffix().toLower();
        static const QStringList images = {QStringLiteral("png"), QStringLiteral("jpg"),
                                          QStringLiteral("jpeg"), QStringLiteral("gif"),
                                          QStringLiteral("svg"), QStringLiteral("webp")};
        DocumentTab *tab = currentTab();
        if (images.contains(suffix) && tab) {
            QDir dir = tab->filePath().isEmpty()
                           ? QDir(QDir::homePath())
                           : QDir(QFileInfo(tab->filePath()).absolutePath());
            dir.mkpath(QStringLiteral("assets"));
            const QString dst = dir.filePath(QStringLiteral("assets/") + QFileInfo(path).fileName());
            if (QFileInfo(path).absoluteFilePath() != QFileInfo(dst).absoluteFilePath())
                QFile::copy(path, dst);
            const QString rel = tab->filePath().isEmpty()
                                    ? dst
                                    : QStringLiteral("assets/") + QFileInfo(path).fileName();
            MarkdownEditor *ed = activeEditor();
            if (ed)
                ed->insertPlainText(QStringLiteral("![%1](%2)").arg(QFileInfo(path).completeBaseName(), rel));
        } else {
            openFile(path);
        }
    }
    event->acceptProposedAction();
}

MarkdownEditor *MainWindow::activeEditor()
{
    DocumentTab *tab = currentTab();
    if (!tab)
        return nullptr;
    // 旧的格式化动作仍基于 QPlainTextEdit 的 QTextCursor。LiveMode 的
    // 编辑器是 Vditor，必须先把内容写回源码编辑器，避免修改到隐藏的旧缓冲区。
    if (tab->mode() != DocumentTab::SourceMode)
        applyMode(DocumentTab::SourceMode);
    return tab->editor();
}

void MainWindow::applyHeading(int level)
{
    DocumentTab *tab = currentTab();
    if (tab && tab->mode() == DocumentTab::LiveMode && tab->vditor() && tab->vditor()->isReady()) {
        tab->vditor()->setHeadingLevel(level);
        return;
    }
    MarkdownEditor *ed = activeEditor();
    if (!ed)
        return;
    QTextCursor cursor = ed->textCursor();
    QTextBlock block = cursor.block();
    QString body = block.text();
    body.remove(QRegularExpression(QStringLiteral("^\\s*#{1,6}\\s+")));

    QTextCursor blockCursor(block);
    blockCursor.movePosition(QTextCursor::StartOfBlock);
    blockCursor.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
    const QString prefix = level > 0 ? QString(level, QLatin1Char('#')) + QLatin1Char(' ')
                                     : QString();
    blockCursor.insertText(prefix + body);
    blockCursor.movePosition(QTextCursor::EndOfBlock);
    ed->setTextCursor(blockCursor);
}

void MainWindow::toggleQuote()
{
    MarkdownEditor *ed = activeEditor();
    if (!ed)
        return;
    QTextCursor selection = ed->textCursor();
    const int start = selection.selectionStart();
    const int end = selection.selectionEnd();

    QTextBlock block = ed->document()->findBlock(start);
    QTextCursor edit(ed->document());
    edit.beginEditBlock();
    while (block.isValid() && block.position() <= end) {
        QTextCursor bc(block);
        bc.movePosition(QTextCursor::StartOfBlock);
        bc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        QString body = block.text();
        const bool quoted = body.trimmed().startsWith(QLatin1Char('>'));
        body.remove(QRegularExpression(QStringLiteral("^\\s*>\\s?")));
        bc.insertText(quoted ? body : QStringLiteral("> ") + body);
        block = block.next();
    }
    edit.endEditBlock();
}

void MainWindow::applyList(int mode)
{
    MarkdownEditor *ed = activeEditor();
    if (!ed)
        return;
    QTextCursor selection = ed->textCursor();
    const int start = selection.selectionStart();
    const int end = selection.selectionEnd();

    QTextBlock block = ed->document()->findBlock(start);
    QTextCursor edit(ed->document());
    edit.beginEditBlock();
    int number = 1;
    while (block.isValid() && block.position() <= end) {
        QTextCursor bc(block);
        bc.movePosition(QTextCursor::StartOfBlock);
        bc.movePosition(QTextCursor::EndOfBlock, QTextCursor::KeepAnchor);
        QString body = block.text();
        body.remove(QRegularExpression(QStringLiteral("^\\s*([-*+]\\s+(\\[[ xX]\\]\\s+)?|\\d+[.)]\\s+)")));
        QString prefix;
        if (mode == 1)
            prefix = QStringLiteral("%1. ").arg(number++);
        else if (mode == 2)
            prefix = QStringLiteral("- [ ] ");
        else
            prefix = QStringLiteral("- ");
        bc.insertText(prefix + body);
        block = block.next();
    }
    edit.endEditBlock();
}

void MainWindow::insertCodeBlock()
{
    MarkdownEditor *ed = activeEditor();
    if (!ed)
        return;
    QTextCursor cursor = ed->textCursor();
    const QString selected = cursor.hasSelection() ? cursor.selectedText() : QString();
    if (cursor.hasSelection()) {
        cursor.insertText(QStringLiteral("```\n") + selected + QStringLiteral("\n```"));
    } else {
        cursor.insertText(QStringLiteral("```\n\n```"));
        cursor.setPosition(cursor.position() - 4);
        ed->setTextCursor(cursor);
    }
}

void MainWindow::insertMathBlock()
{
    MarkdownEditor *ed = activeEditor();
    if (!ed)
        return;
    QTextCursor cursor = ed->textCursor();
    const QString selected = cursor.hasSelection() ? cursor.selectedText() : QString();
    if (cursor.hasSelection()) {
        cursor.insertText(QStringLiteral("$$\n") + selected + QStringLiteral("\n$$"));
    } else {
        cursor.insertText(QStringLiteral("$$\n\n$$"));
        cursor.setPosition(cursor.position() - 3);
        ed->setTextCursor(cursor);
    }
}

void MainWindow::insertTable()
{
    bool ok = false;
    const int rows = QInputDialog::getInt(this, QStringLiteral("插入表格"), QStringLiteral("行数（不含表头）："),
                                          3, 1, 50, 1, &ok);
    if (!ok)
        return;
    const int cols = QInputDialog::getInt(this, QStringLiteral("插入表格"), QStringLiteral("列数："), 3, 1, 12, 1, &ok);
    if (!ok)
        return;

    QString header;
    QString separator;
    for (int c = 0; c < cols; ++c) {
        header += QStringLiteral(" | 列 %1").arg(c + 1);
        separator += QStringLiteral(" | ---");
    }
    header = QLatin1Char('|') + header + QStringLiteral(" |");
    separator = QLatin1Char('|') + separator + QStringLiteral(" |");

    QString text = QLatin1Char('\n') + header + QLatin1Char('\n') + separator + QLatin1Char('\n');
    for (int r = 0; r < rows; ++r)
        text += QLatin1Char('|') + QStringLiteral("  |").repeated(cols) + QLatin1Char('\n');
    insertSnippet(text);
}

void MainWindow::insertHorizontalRule()
{
    insertSnippet(QStringLiteral("\n---\n"));
}

void MainWindow::insertFrontMatter()
{
    MarkdownEditor *ed = activeEditor();
    if (!ed)
        return;
    QTextCursor cursor(ed->document());
    cursor.movePosition(QTextCursor::Start);
    cursor.insertText(QStringLiteral("---\ntitle: \n---\n\n"));
    ed->setTextCursor(cursor);
}

void MainWindow::insertToc()
{
    insertSnippet(QStringLiteral("\n[TOC]\n"));
}

void MainWindow::insertFootnote()
{
    MarkdownEditor *ed = activeEditor();
    if (!ed)
        return;
    QTextCursor cursor = ed->textCursor();
    cursor.insertText(QStringLiteral("[^1]"));
    QTextCursor end(ed->document());
    end.movePosition(QTextCursor::End);
    end.insertText(QStringLiteral("\n\n[^1]: 脚注内容\n"));
    ed->setTextCursor(cursor);
}

void MainWindow::insertHighlight()
{
    wrapSelection(QStringLiteral("=="), QStringLiteral("=="));
}

void MainWindow::insertSuperscript()
{
    wrapSelection(QStringLiteral("^"), QStringLiteral("^"));
}

void MainWindow::insertSubscript()
{
    wrapSelection(QStringLiteral("~"), QStringLiteral("~"));
}

void MainWindow::insertComment()
{
    wrapSelection(QStringLiteral("<!-- "), QStringLiteral(" -->"));
}

void MainWindow::wrapSelection(const QString &left, const QString &right)
{
    DocumentTab *tab = currentTab();
    // LiveMode 的正文在 Vditor 里，直接让页面用 execCommand 包裹选区，
    // 不再为了一个 Ctrl+B 把整篇文档切回源码模式。
    if (tab && tab->mode() == DocumentTab::LiveMode && tab->vditor()->isReady()) {
        tab->vditor()->wrapSelection(left, right);
        return;
    }

    MarkdownEditor *ed = activeEditor();
    if (!ed)
        return;
    QTextCursor cursor = ed->textCursor();
    if (cursor.hasSelection()) {
        QString selected = cursor.selectedText();
        if (selected.startsWith(left) && selected.endsWith(right)
            && selected.size() >= left.size() + right.size()) {
            selected = selected.mid(left.size(), selected.size() - left.size() - right.size());
            cursor.insertText(selected);
            ed->setTextCursor(cursor);
            return;
        }
        cursor.insertText(left + selected + right);
        cursor.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, right.size());
        cursor.movePosition(QTextCursor::Left, QTextCursor::KeepAnchor, selected.size());
        ed->setTextCursor(cursor);
    } else {
        cursor.insertText(left + right);
        cursor.movePosition(QTextCursor::Left, QTextCursor::MoveAnchor, right.size());
        ed->setTextCursor(cursor);
    }
}

void MainWindow::insertSnippet(const QString &text)
{
    MarkdownEditor *ed = activeEditor();
    if (!ed)
        return;
    QTextCursor cursor = ed->textCursor();
    cursor.insertText(text);
    ed->setTextCursor(cursor);
}
