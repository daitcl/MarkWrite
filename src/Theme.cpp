#include "Theme.h"

Theme Theme::byName(const QString &name)
{
    for (const Theme &t : all()) {
        if (t.name == name)
            return t;
    }
    return all().first();
}

QVector<Theme> Theme::all()
{
    // 1) GitHub —— Typora 默认浅色主题的排版习惯：白底、灰黑正文、蓝色链接、浅灰代码块。
    Theme github;
    github.name = QStringLiteral("github");
    github.label = QStringLiteral("Github（浅色）");
    github.dark = false;
    github.windowBg = QStringLiteral("#ffffff");
    github.editorBg = QStringLiteral("#ffffff");
    github.editorFg = QStringLiteral("#333333");
    github.gutterBg = QStringLiteral("#fafafa");
    github.gutterFg = QStringLiteral("#b0b0b0");
    github.currentLine = QStringLiteral("#f7f8fa");
    github.selectionBg = QStringLiteral("#b3d7ff");
    github.previewBg = QStringLiteral("#ffffff");
    github.previewFg = QStringLiteral("#333333");
    github.muted = QStringLiteral("#777777");
    github.accent = QStringLiteral("#4183c4");
    github.link = QStringLiteral("#4183c4");
    github.codeBg = QStringLiteral("#f6f8fa");
    github.codeFg = QStringLiteral("#333333");
    github.border = QStringLiteral("#e1e4e8");
    github.quoteBar = QStringLiteral("#dfe2e5");
    github.headingRule = QStringLiteral("#eaecef");
    github.bodyFont = QStringLiteral("'Segoe UI','Microsoft YaHei','PingFang SC',sans-serif");
    github.monoFont = QStringLiteral("'Consolas','Cascadia Mono','DejaVu Sans Mono',monospace");

    // 2) Night —— Typora 自带深色主题：深灰底、灰白正文、暗蓝链接。
    Theme night;
    night.name = QStringLiteral("night");
    night.label = QStringLiteral("Night（深色）");
    night.dark = true;
    night.windowBg = QStringLiteral("#363b40");
    night.editorBg = QStringLiteral("#363b40");
    night.editorFg = QStringLiteral("#b8bfc6");
    night.gutterBg = QStringLiteral("#31363b");
    night.gutterFg = QStringLiteral("#5f666d");
    night.currentLine = QStringLiteral("#3c4147");
    night.selectionBg = QStringLiteral("#4a5560");
    night.previewBg = QStringLiteral("#363b40");
    night.previewFg = QStringLiteral("#b8bfc6");
    night.muted = QStringLiteral("#868e96");
    night.accent = QStringLiteral("#7aa2f7");
    night.link = QStringLiteral("#6a9fb5");
    night.codeBg = QStringLiteral("#2f3439");
    night.codeFg = QStringLiteral("#d5d9dd");
    night.border = QStringLiteral("#4a4f55");
    night.quoteBar = QStringLiteral("#5a6068");
    night.headingRule = QStringLiteral("#4a4f55");
    night.bodyFont = QStringLiteral("'Segoe UI','Microsoft YaHei','PingFang SC',sans-serif");
    night.monoFont = QStringLiteral("'Consolas','Cascadia Mono','DejaVu Sans Mono',monospace");

    // 3) Pixyll —— Typora 早年经典的衬线主题：暖白底、衬线标题、砖红强调。
    Theme pixyll;
    pixyll.name = QStringLiteral("pixyll");
    pixyll.label = QStringLiteral("Pixyll（衬线）");
    pixyll.dark = false;
    pixyll.windowBg = QStringLiteral("#ffffff");
    pixyll.editorBg = QStringLiteral("#ffffff");
    pixyll.editorFg = QStringLiteral("#2b2b2b");
    pixyll.gutterBg = QStringLiteral("#fafafa");
    pixyll.gutterFg = QStringLiteral("#c2c2c2");
    pixyll.currentLine = QStringLiteral("#faf7f5");
    pixyll.selectionBg = QStringLiteral("#f3d9d3");
    pixyll.previewBg = QStringLiteral("#ffffff");
    pixyll.previewFg = QStringLiteral("#2b2b2b");
    pixyll.muted = QStringLiteral("#8a8a8a");
    pixyll.accent = QStringLiteral("#c0392b");
    pixyll.link = QStringLiteral("#c0392b");
    pixyll.codeBg = QStringLiteral("#f9f9f9");
    pixyll.codeFg = QStringLiteral("#333333");
    pixyll.border = QStringLiteral("#e3e3e3");
    pixyll.quoteBar = QStringLiteral("#e7c6c0");
    pixyll.headingRule = QStringLiteral("#ececec");
    pixyll.bodyFont = QStringLiteral("Georgia,'Songti SC','SimSun',serif");
    pixyll.monoFont = QStringLiteral("'Consolas','DejaVu Sans Mono',monospace");

    // 4) Whitey —— Typora 早年默认浅色主题：纯白、灰阶标题、极简。
    Theme whitey;
    whitey.name = QStringLiteral("whitey");
    whitey.label = QStringLiteral("Whitey（极简）");
    whitey.dark = false;
    whitey.windowBg = QStringLiteral("#ffffff");
    whitey.editorBg = QStringLiteral("#ffffff");
    whitey.editorFg = QStringLiteral("#333333");
    whitey.gutterBg = QStringLiteral("#ffffff");
    whitey.gutterFg = QStringLiteral("#c8c8c8");
    whitey.currentLine = QStringLiteral("#fafafa");
    whitey.selectionBg = QStringLiteral("#d7e6f7");
    whitey.previewBg = QStringLiteral("#ffffff");
    whitey.previewFg = QStringLiteral("#333333");
    whitey.muted = QStringLiteral("#888888");
    whitey.accent = QStringLiteral("#555555");
    whitey.link = QStringLiteral("#4183c4");
    whitey.codeBg = QStringLiteral("#f8f8f8");
    whitey.codeFg = QStringLiteral("#333333");
    whitey.border = QStringLiteral("#e6e6e6");
    whitey.quoteBar = QStringLiteral("#dddddd");
    whitey.headingRule = QStringLiteral("#eeeeee");
    whitey.bodyFont = QStringLiteral("'Segoe UI','Microsoft YaHei','PingFang SC',sans-serif");
    whitey.monoFont = QStringLiteral("'Consolas','DejaVu Sans Mono',monospace");

    // 5) Newsprint —— 报纸风：米色纸面、衬线正文、棕黑标题。
    Theme newsprint;
    newsprint.name = QStringLiteral("newsprint");
    newsprint.label = QStringLiteral("Newsprint（报纸）");
    newsprint.dark = false;
    newsprint.windowBg = QStringLiteral("#f7f2e7");
    newsprint.editorBg = QStringLiteral("#f7f2e7");
    newsprint.editorFg = QStringLiteral("#2f2a24");
    newsprint.gutterBg = QStringLiteral("#f2ecdf");
    newsprint.gutterFg = QStringLiteral("#b9ae9a");
    newsprint.currentLine = QStringLiteral("#efe7d7");
    newsprint.selectionBg = QStringLiteral("#e2d3b8");
    newsprint.previewBg = QStringLiteral("#f7f2e7");
    newsprint.previewFg = QStringLiteral("#2f2a24");
    newsprint.muted = QStringLiteral("#7d7466");
    newsprint.accent = QStringLiteral("#8a5a2b");
    newsprint.link = QStringLiteral("#8a5a2b");
    newsprint.codeBg = QStringLiteral("#efe8d9");
    newsprint.codeFg = QStringLiteral("#3a332a");
    newsprint.border = QStringLiteral("#ded3bf");
    newsprint.quoteBar = QStringLiteral("#c9b99b");
    newsprint.headingRule = QStringLiteral("#e2d8c4");
    newsprint.bodyFont = QStringLiteral("Georgia,'Songti SC','Noto Serif CJK SC',serif");
    newsprint.monoFont = QStringLiteral("'Consolas','DejaVu Sans Mono',monospace");

    return QVector<Theme>() << github << night << pixyll << whitey << newsprint;
}

QString Theme::appStyleSheet() const
{
    return QString(R"(
QMainWindow, QWidget#central { background: %1; }
QTabWidget::pane { border: 0; background: %1; }
QTabBar::tab {
    background: %1; color: %3; padding: 5px 16px; border: 0;
    border-bottom: 2px solid transparent;
}
QTabBar::tab:selected { color: %4; border-bottom: 2px solid %4; }
QTabBar::tab:hover { color: %4; }
QPlainTextEdit {
    background: %2; color: %3; border: 0;
    selection-background-color: %6; selection-color: %3;
    padding: 10px 0px;
}
QTextBrowser {
    background: %7; color: %8; border: 0;
    selection-background-color: %6;
}
QDockWidget { background: %2; color: %8; }
QDockWidget > QWidget { background: %2; }
QDockWidget::title { background: %1; padding: 6px; border-bottom: 1px solid %10; }
QTabWidget { background: %2; }
QTabWidget::pane { border: 0; background: %2; }
QTreeWidget { background: %2; color: %8; border: 0; }
QTreeWidget::item { padding: 3px 0; }
QTreeWidget::item:selected { background: %6; color: %3; }
QTreeView { background: %2; color: %8; border: 0; alternate-background-color: %5; }
QTreeView::item { padding: 3px 2px; }
QTreeView::item:selected { background: %6; color: %3; }
QHeaderView::section { background: %2; color: %9; border: 0; }
QSplitter::handle { background: transparent; width: 0px; }
QStatusBar { background: %1; color: %9; }
QStatusBar::item { border: 0; }
QToolButton#statusIconButton {
    background: transparent; border: 0; border-radius: 4px;
    color: %9; padding: 1px 5px; margin-left: 2px;
}
QToolButton#statusIconButton:hover { color: %4; background: %5; }
QToolButton#statusIconButton:checked { color: %4; }
QToolButton#statsSpinButton {
    background: transparent; border: 0; padding: 0; margin: 0;
    color: %9; font-size: 6px;
}
QToolButton#statsSpinButton:hover { color: %4; }
QToolButton#statusWordsButton {
    background: transparent; border: 0; padding: 1px 2px;
    color: %9; font-size: 11px;
}
QToolButton#statusWordsButton:hover { color: %4; }
QFrame#statsPanel {
    background: %2;
    border: 1px solid %10;
    border-radius: 6px;
}
QFrame#statsPanel QLabel {
    background: transparent;
    color: %8;
    font-size: 11px;
    padding: 1px 0;
}
QMenuBar { background: %1; color: %8; border-bottom: 1px solid %10; padding: 1px 4px; }
QMenuBar::item { background: transparent; padding: 6px 11px; border-radius: 4px; }
QMenuBar::item:selected { background: %5; }
QMenu {
    background: %2; color: %8;
    border: 1px solid %10; border-radius: 10px;
    padding: 7px 0;
    font-size: 13px;
}
QMenu::item {
    min-width: 170px;
    padding: 7px 32px 7px 18px;
    margin: 0 7px;
    border-radius: 6px;
}
QMenu::item:selected { background: %5; color: %4; }
QMenu::item:disabled { color: %9; }
QMenu::separator { height: 1px; background: %10; margin: 6px 16px; }
QMenu::right-arrow { width: 12px; height: 12px; right: 12px; }
QToolBar { background: %1; border: 0; spacing: 4px; }
QLineEdit {
    background: %2; color: %8; border: 1px solid %10; border-radius: 4px;
    padding: 4px 8px;
}
QPushButton {
    background: %2; color: %8; border: 1px solid %10; border-radius: 4px;
    padding: 4px 12px;
}
QPushButton:hover { border-color: %4; color: %4; }
QLabel { color: %9; }
)")
        .arg(windowBg, editorBg, editorFg, accent, currentLine, selectionBg,
             previewBg, previewFg, muted, border);
}
