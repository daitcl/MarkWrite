#ifndef PREFERENCESPAGE_H
#define PREFERENCESPAGE_H

#include <QWidget>
#include <QList>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QFontComboBox;
class QFrame;
class QGridLayout;
class QLabel;
class QLineEdit;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QStackedWidget;
class QVBoxLayout;

// Typora-style in-app preferences page. It lives inside MainWindow instead of
// opening a separate top-level dialog, and every control applies immediately.
class PreferencesPage : public QWidget
{
    Q_OBJECT

public:
    explicit PreferencesPage(QWidget *parent = nullptr);

    void setFontFamily(const QString &family);
    void setFontSize(int size);
    void setLineNumbers(bool enabled);
    void setAutosaveMinutes(int minutes);
    void setRestoreSession(bool enabled);
    void setRememberRecent(bool enabled);
    void setShowStatusBar(bool enabled);
    void setSpellCheck(bool enabled);
    void setSpellLanguage(const QString &language);
    void setWritingModes(bool typewriter, bool focusMode);
    void setIndentWidth(int spaces);
    void setAlignIndent(bool enabled);
    void setMatchBrackets(bool enabled);
    void setNewlineStyle(const QString &style);
    void setZoomPercent(int percent);
    void setCtrlWheelZoom(bool enabled);
    void setReadingSpeed(int wordsPerMinute);
    void setThemeName(const QString &name);
    void setImageSettings(const QString &mode, const QString &localFolder,
                          const QString &cliPath, const QString &appPath);
    void setImageSyntaxSettings(bool preferRelative, bool addDotSlash, bool escapeUrl);
    void setCloudSettings(bool enabled, const QString &url, const QString &username,
                          const QString &password);
    void selectImagePage();

    QString fontFamily() const;
    int fontSize() const;
    bool lineNumbers() const;
    int autosaveMinutes() const;
    bool restoreSession() const;
    bool rememberRecent() const;
    bool showStatusBar() const;
    bool spellCheck() const;
    QString spellLanguage() const;
    bool typewriterMode() const;
    bool focusMode() const;
    int indentWidth() const;
    bool alignIndent() const;
    bool matchBrackets() const;
    QString newlineStyle() const;
    int zoomPercent() const;
    bool ctrlWheelZoom() const;
    int readingSpeed() const;
    QString themeName() const;
    QString imageUploaderMode() const;
    QString imageLocalFolder() const;
    QString picgoCliPath() const;
    QString picgoAppPath() const;
    bool imagePreferRelativePath() const;
    bool imageAddDotSlash() const;
    bool imageEscapeImageUrl() const;
    bool cloudEnabled() const;
    QString cloudUrl() const;
    QString cloudUsername() const;
    QString cloudPassword() const;

signals:
    void closeRequested();
    void settingsChanged();
    void exportHtmlRequested();
    void exportPdfRequested();
    void showAboutRequested();
    void clearRecentRequested();
    void checkUpdatesRequested();
    void shortcutsRequested();

private:
    QWidget *makePage(const QString &title, QGridLayout **formOut,
                      QVBoxLayout **layoutOut = nullptr);
    QScrollArea *wrapPage(QWidget *page);
    void addRow(QGridLayout *form, int &row, const QString &label,
                QWidget *field, const QString &note = QString());
    QLabel *makeSectionTitle(const QString &text, QWidget *parent);
    QFrame *makeSectionLine(QWidget *parent);
    void addNavigationPage(QWidget *page, const QString &label);

    QWidget *buildFilePage();
    QWidget *buildEditorPage();
    QWidget *buildImagePage();
    QWidget *buildMarkdownPage();
    QWidget *buildExportPage();
    QWidget *buildAppearancePage();
    QWidget *buildGeneralPage();
    QWidget *buildCloudPage();

    void filterNavigation(const QString &query);
    void emitChanged();
    void resetToDefaults();
    void fillDetectedImagePaths();
    void syncImageControls();
    void validateImageUpload();
    void openPicgoConfig();
    void showImageUploadHelp();

    bool m_loading = false;

    QLineEdit *m_search = nullptr;
    QVBoxLayout *m_navLayout = nullptr;
    QButtonGroup *m_navGroup = nullptr;
    QList<QPushButton *> m_navButtons;
    QStackedWidget *m_pages = nullptr;

    QFontComboBox *m_font = nullptr;
    QSpinBox *m_size = nullptr;
    QCheckBox *m_lineNumbers = nullptr;
    QComboBox *m_indent = nullptr;
    QCheckBox *m_alignIndent = nullptr;
    QCheckBox *m_matchBrackets = nullptr;
    QComboBox *m_spellLanguage = nullptr;
    QButtonGroup *m_newlineGroup = nullptr;
    QComboBox *m_theme = nullptr;
    QCheckBox *m_showStatusBar = nullptr;
    QComboBox *m_zoom = nullptr;
    QCheckBox *m_ctrlWheelZoom = nullptr;
    QSpinBox *m_readingSpeed = nullptr;
    QCheckBox *m_typewriter = nullptr;
    QCheckBox *m_focusMode = nullptr;

    QCheckBox *m_autosaveEnabled = nullptr;
    QSpinBox *m_autosave = nullptr;
    QCheckBox *m_restore = nullptr;
    QCheckBox *m_rememberRecent = nullptr;

    QComboBox *m_imageMode = nullptr;
    QComboBox *m_imageService = nullptr;
    QLineEdit *m_imageLocalFolder = nullptr;
    QLineEdit *m_imageCliPath = nullptr;
    QLineEdit *m_imageAppPath = nullptr;
    QCheckBox *m_imagePreferRelative = nullptr;
    QCheckBox *m_imageAddDotSlash = nullptr;
    QCheckBox *m_imageEscapeUrl = nullptr;
    QPushButton *m_imageValidate = nullptr;
    QLabel *m_imageStatus = nullptr;

    QCheckBox *m_cloudEnabled = nullptr;
    QLineEdit *m_cloudUrl = nullptr;
    QLineEdit *m_cloudUsername = nullptr;
    QLineEdit *m_cloudPassword = nullptr;
    QPushButton *m_cloudTest = nullptr;
    QLabel *m_cloudStatus = nullptr;

    QLabel *m_versionLabel = nullptr;
};

#endif // PREFERENCESPAGE_H
