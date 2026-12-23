#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include "Theme.h"

#include <QMainWindow>
#include <QStringList>

#include <functional>

class DocumentTab;
class MarkdownEditor;
class ImageUploader;
struct ImageReference;
class QImage;
class QAction;
class FindBar;
class QTabWidget;
class QTreeWidget;
class QTreeWidgetItem;
class QLabel;
class QDockWidget;
class QActionGroup;
class QFileSystemModel;
class QTreeView;
class QTimer;
class QToolButton;
class QMenu;
class QFrame;
class PreferencesPage;
class QResizeEvent;

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    explicit MainWindow(QWidget *parent = nullptr);

    void openFile(const QString &path);
    QStringList openFilePaths() const;
    void openFolderPath(const QString &path);
    bool exportCurrent(const QString &path, QString *error = nullptr);

    // Automation helpers used by the headless screenshot mode (--shot).
    void setThemeName(const QString &name);
    void setViewName(const QString &name);
    void setSidebarShown(bool visible);

protected:
    void closeEvent(QCloseEvent *event) override;
    void dragEnterEvent(QDragEnterEvent *event) override;
    void dropEvent(QDropEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;

private slots:
    void newDocument();
    void openDocument();
    bool saveDocument();
    bool saveDocumentAs();
    void exportHtml();
    void exportPdf();
    void showHistory();
    void printDocument();
    void closeTab(int index);
    void onTabChanged(int index);
    void rebuildOutline();
    void onOutlineItemClicked(QTreeWidgetItem *item, int column);
    void showFind();
    void showReplace();
    void findNext(const QString &text, bool backward, bool caseSensitive);
    void replaceOne(const QString &text, const QString &replacement, bool caseSensitive);
    void replaceAll(const QString &text, const QString &replacement, bool caseSensitive);
    void updateStatus();
    void updateWindowTitle();
    void toggleTypewriter(bool enabled);
    void toggleFocusMode(bool enabled);
    void setSourceMode(bool enabled);
    void setSplitMode(bool enabled);
    void setLiveMode(bool enabled);
    void showAbout();
    void openFolder();
    void showPreferences();
    void showShortcuts();
    void checkUpdates();
    void quickOpen();
    void folderSearch();
    void reloadDocument();
    void copyAsHtml();
    void copyForWechat();
    void copyForZhihu();
    void publishToPlatforms();
    void toggleSidebar(bool visible);
    void toggleFullScreen(bool enabled);
    void insertToc();
    void insertFootnote();
    void insertHighlight();
    void insertSuperscript();
    void insertSubscript();
    void insertComment();
    void autosave();

private:
    DocumentTab *currentTab() const;
    QString currentBrowseRoot() const;
    DocumentTab *createTab(const QString &path = QString());
    bool maybeSave(DocumentTab *tab);
    void applyTheme();
    void applyThemeByName(const QString &name);
    void loadSettings();
    void saveSettings();
    void saveSession();
    bool restoreSession();
    void addRecentFile(const QString &path);
    void rebuildRecentMenu();
    void applyEditorPreferences();
    void applyImageSettings();
    void closePreferences();
    void applyPreferencesFromPage(bool persist);
    void insertImageFile(const QString &path);
    void insertLocalImageFile(const QString &path);
    void prepareLocalImageTarget(const QString &path, DocumentTab *tab,
                                 std::function<void(const QString &target, const QString &localPath)> callback);
    void insertImageMarkdown(const QString &target, const QString &alt, DocumentTab *tab);
    void onImagePlaceholderBrowse(DocumentTab *tab, int line, int column,
                                  const QString &markdown);
    void insertImageAtPlaceholderPath(DocumentTab *tab, int line, int column,
                                      const QString &path, const QString &markdown);
    void insertLocalImageAtPlaceholder(DocumentTab *tab, int line, int column,
                                       const QString &path, const QString &markdown);
    void replacePlaceholderWithImage(DocumentTab *tab, int line, int column,
                                     const QString &target, const QString &alt,
                                     const QString &localPath, const QString &markdown);
    void populateImageMenu(QMenu *menu);
    QString imageSourceForAction(DocumentTab *tab) const;
    QString resolvedPathForImage(const ImageReference &ref, const QString &documentPath) const;
    void setImageInsertPolicy(const QString &policy);
    void syncImageInsertPolicyActions();
    void openImageLocation(const QString &source);
    void copyImageFile(const QString &source);
    void copyImageTo(const QString &source);
    void moveImageTo(const QString &source);
    void deleteImageFile(const QString &source);
    void applyImageZoom(const QString &source, int percent);
    void applyImageSyntaxConversion(const QString &source, bool toHtml);
    void copyAllImages();
    void moveAllImages();
    void setImageRootFolder();
    void showImagePreferences();
    void insertClipboardImage(const QImage &image, DocumentTab *tab);
    void uploadAllLocalImages();
    void uploadNextLocalImage(DocumentTab *tab, const QStringList &paths, int index,
                              int succeeded, int failed, const QString &firstError);
    void uploadImageSource(DocumentTab *tab, const QString &source);
    void showImageContextMenu(DocumentTab *tab, const QString &source);
    void showStatisticsMenu();
    void updateSidebarRoot(const QString &path);
    void applyMode(int mode);
    void syncModeActions(int mode);
    void updateModeButton();

    // Paragraph / format actions operate on the current tab's editor.
    MarkdownEditor *activeEditor();
    void applyHeading(int level);
    void toggleQuote();
    void insertCodeBlock();
    void insertMathBlock();
    void applyList(int mode); // 0 = bullet, 1 = ordered, 2 = task
    void insertTable();
    void insertHorizontalRule();
    void insertFrontMatter();
    void wrapSelection(const QString &left, const QString &right);
    void insertSnippet(const QString &text);

    QTabWidget *m_tabs = nullptr;
    QTreeWidget *m_outline = nullptr;
    QDockWidget *m_outlineDock = nullptr;
    QTabWidget *m_sideTabs = nullptr;
    QFileSystemModel *m_fileModel = nullptr;
    QTreeView *m_fileTree = nullptr;
    FindBar *m_findBar = nullptr;
    QMenu *m_recentMenu = nullptr;
    QAction *m_readAction = nullptr;
    QAction *m_sourceModeAction = nullptr;
    QAction *m_splitAction = nullptr;
    QAction *m_liveAction = nullptr;
    QAction *m_sidebarAction = nullptr;
    QAction *m_focusAction = nullptr;
    QAction *m_typewriterAction = nullptr;
    QActionGroup *m_themeGroup = nullptr;
    QToolButton *m_modeButton = nullptr;
    QToolButton *m_sidebarToggle = nullptr;

    QLabel *m_positionLabel = nullptr;
    QToolButton *m_wordsLabel = nullptr;
    QWidget *m_statsBox = nullptr;
    QToolButton *m_spellButton = nullptr;
    QFrame *m_statsPanel = nullptr;
    QLabel *m_statsLines = nullptr;
    QLabel *m_statsWords = nullptr;
    QLabel *m_statsChars = nullptr;
    QLabel *m_statsMinutes = nullptr;
    QTimer *m_statsHideTimer = nullptr;
    int m_lastChars = 0;
    int m_lastWords = 0;
    int m_lastLines = 1;
    int m_lastMinutes = 1;

    QTimer *m_autosaveTimer = nullptr;
    ImageUploader *m_imageService = nullptr;

    PreferencesPage *m_preferencesPage = nullptr;
    bool m_prefsOpen = false;
    bool m_prefsSidebarWasVisible = false;
    bool m_prefsFindWasVisible = false;

    Theme m_theme;
    bool m_typewriter = false;
    bool m_focusMode = false;
    bool m_sourceMode = false;
    bool m_showStatusBar = true;
    bool m_rememberRecent = true;
    QStringList m_recentFiles;

    QString m_fontFamily;
    int m_fontSize = 12;
    bool m_lineNumbers = false;
    int m_autosaveMinutes = 5;
    bool m_restoreSession = true;
    int m_indentWidth = 2;
    bool m_alignIndent = false;
    bool m_matchBrackets = true;
    QString m_newlineStyle = QStringLiteral("CRLF");
    QString m_spellLanguage = QStringLiteral("auto");
    int m_zoomPercent = 100;
    bool m_ctrlWheelZoom = false;
    int m_readingSpeed = 382;

    QString m_imageUploaderMode = QStringLiteral("auto");
    QString m_imageLocalFolder;
    QString m_picgoCliPath;
    QString m_picgoAppPath;
    bool m_imagePreferRelative = true;
    bool m_imageAddDotSlash = false;
    bool m_imageEscapeUrl = false;
    bool m_imageUploadBusy = false;
    QString m_imageInsertPolicy = QStringLiteral("folder");
    QString m_imageRootFolder;
    QAction *m_imageInsertCopyAction = nullptr;
    QAction *m_imageInsertOriginalAction = nullptr;
    QMenu *m_imageMenu = nullptr;
    QString m_actionImageSource;
    bool m_imagePlaceholderDialogOpen = false;
};

#endif // MAINWINDOW_H
