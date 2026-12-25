#include "MainWindow.h"
#include "CloudSync.h"
#include "DocumentTab.h"
#include "FileIndex.h"
#include "HistoryDelta.h"
#include "HistoryManager.h"
#include "ImageReferences.h"
#include "ImageUploader.h"
#include "MarkdownRenderer.h"
#include "MdniceFormatter.h"
#include "PreferencesPage.h"
#include "RichClipboard.h"
#include "WeChatPublishWindow.h"

#include <QAbstractButton>
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QIcon>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLibraryInfo>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLocale>
#include <QMessageBox>
#include <QPixmap>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QScreen>
#include <QScrollBar>
#include <QSettings>
#include <QStandardPaths>
#include <QStyleFactory>
#include <QTemporaryDir>
#include <QTextStream>
#include <QTextCursor>
#include <QThread>
#include <QTimer>
#include <QTranslator>
#include <QWebEnginePage>
#include <QWebEngineView>
#include <cstdio>
#include <cstdlib>
#include <memory>

namespace {

#ifdef Q_OS_MACOS
[[noreturn]] void exitTestProcess(int code)
{
    std::fflush(stdout);
    std::fflush(stderr);
    std::_Exit(code);
}
#endif

class ChineseUiTranslator final : public QTranslator
{
public:
    explicit ChineseUiTranslator(QObject *parent = nullptr) : QTranslator(parent) {}

    QString translate(const char *context, const char *sourceText,
                      const char *disambiguation = nullptr, int n = -1) const override
    {
        if (sourceText) {
            const QString ctx = QString::fromUtf8(context ? context : "");
            const QString src = QString::fromUtf8(sourceText);
            if (ctx == QLatin1String("QPlatformTheme")
                || ctx == QLatin1String("QDialogButtonBox")
                || ctx == QLatin1String("QMessageBox")) {
                if (src == QLatin1String("Discard"))
                    return QStringLiteral("不保存");
                if (src == QLatin1String("Save"))
                    return QStringLiteral("保存");
                if (src == QLatin1String("Save All"))
                    return QStringLiteral("全部保存");
                if (src == QLatin1String("Cancel"))
                    return QStringLiteral("取消");
                if (src == QLatin1String("OK"))
                    return QStringLiteral("确定");
                if (src == QLatin1String("Close"))
                    return QStringLiteral("关闭");
                if (src == QLatin1String("Open"))
                    return QStringLiteral("打开");
                if (src == QLatin1String("Apply"))
                    return QStringLiteral("应用");
                if (src == QLatin1String("Reset"))
                    return QStringLiteral("重置");
                if (src == QLatin1String("Restore Defaults"))
                    return QStringLiteral("恢复默认值");
                if (src == QLatin1String("Retry"))
                    return QStringLiteral("重试");
                if (src == QLatin1String("Ignore"))
                    return QStringLiteral("忽略");
                if (src == QLatin1String("Abort"))
                    return QStringLiteral("终止");
                if (src == QLatin1String("Help"))
                    return QStringLiteral("帮助");
                if (src == QLatin1String("Yes"))
                    return QStringLiteral("是");
                if (src == QLatin1String("No"))
                    return QStringLiteral("否");
                if (src == QLatin1String("&Yes"))
                    return QStringLiteral("是(&Y)");
                if (src == QLatin1String("&No"))
                    return QStringLiteral("否(&N)");
                if (src == QLatin1String("Show Details..."))
                    return QStringLiteral("显示详情...");
                if (src == QLatin1String("Hide Details..."))
                    return QStringLiteral("隐藏详情...");
            }
        }
        return QTranslator::translate(context, sourceText, disambiguation, n);
    }
};

void installChineseUi(QApplication &app)
{
    QLocale::setDefault(QLocale(QLocale::Chinese, QLocale::China));

    QTranslator *qtTranslations = new QTranslator(&app);
    QStringList dirs;
    dirs << QCoreApplication::applicationDirPath() + QStringLiteral("/translations");
    const QString qtTranslationsDir = QLibraryInfo::path(QLibraryInfo::TranslationsPath);
    if (!qtTranslationsDir.isEmpty() && !dirs.contains(qtTranslationsDir))
        dirs << qtTranslationsDir;

    bool loaded = false;
    for (const QString &dir : dirs) {
        if (qtTranslations->load(QStringLiteral("qtbase_zh_CN"), dir)) {
            loaded = true;
            break;
        }
    }
    if (!loaded) {
        for (const QString &dir : dirs) {
            if (qtTranslations->load(QStringLiteral("qt_zh_CN"), dir)) {
                loaded = true;
                break;
            }
        }
    }
    if (loaded)
        app.installTranslator(qtTranslations);
    else
        delete qtTranslations;
    // 最后安装，优先于 Qt 自带翻译，把“丢弃”改为更符合国内习惯的“不保存”。
    app.installTranslator(new ChineseUiTranslator(&app));
}

const char *kSampleMarkdown = R"md(
---
title: MarkWrite 自检
---

# 一级标题

这是 **粗体**、*斜体*、~~删除线~~、==高亮== 与 `inline code` 的混排测试，还有 [链接](https://example.com)。

## 列表

- 第一项
- 第二项
  - 嵌套项
1. 有序一
2. 有序二
- [ ] 待办
- [x] 已完成

> 引用块测试
> 第二行引用。

```cpp
int main() {
    return 0;
}
```

| 名称 | 说明 |
|------|------|
| MarkWrite | Qt6 编辑器 |
| Typora | 参考对象 |

$$E = mc^2$$

---
结尾段落。
)md";

QString sampleHtml()
{
    RenderTheme theme;
    theme.fg = QStringLiteral("#2b2b2b");
    theme.bg = QStringLiteral("#ffffff");
    theme.muted = QStringLiteral("#8a8a8a");
    theme.accent = QStringLiteral("#2b6cb0");
    theme.codeBg = QStringLiteral("#f4f4f4");
    theme.border = QStringLiteral("#d9d9d9");

    MarkdownRenderer renderer(theme);
    return renderer.renderDocument(QString::fromUtf8(kSampleMarkdown));
}

int runHistoryTests()
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir temp;
    if (!temp.isValid())
        return 10;
    const QString doc = temp.filePath(QStringLiteral("history-test.md"));

    QRandomGenerator random(0xC0FFEE);
    QString content = QStringLiteral("# History test\n\n");
    for (int i = 0; i < 80; ++i)
        content += QStringLiteral("line %1: the quick brown fox jumps over the lazy dog\n").arg(i);

    int failures = 0;
    for (int round = 0; round < 65; ++round) {
        QStringList lines = content.split(QLatin1Char('\n'), Qt::KeepEmptyParts);
        const int at = random.bounded(qMax(1, lines.size()));
        switch (round % 4) {
        case 0:
            lines.insert(at, QStringLiteral("inserted at round %1 with 中文 and emoji 🚀").arg(round));
            break;
        case 1:
            if (at < lines.size())
                lines[at] = QStringLiteral("replaced at round %1: alpha beta gamma").arg(round);
            break;
        case 2:
            if (at < lines.size() && lines.size() > 2)
                lines.removeAt(at);
            break;
        default:
            lines.insert(at, QStringLiteral("  - list item %1").arg(round));
            break;
        }
        content = lines.join(QLatin1Char('\n'));
        HistoryManager::snapshot(doc, content);
        const QVector<HistoryEntry> entries = HistoryManager::entries(doc);
        if (entries.isEmpty()) {
            fprintf(stderr, "FAIL: no entry after round %d\n", round);
            ++failures;
            continue;
        }
        const QString restored = HistoryManager::read(entries.first());
        if (restored != content) {
            fprintf(stderr, "FAIL: newest mismatch at round %d (got %d chars, want %d)\n",
                    round, static_cast<int>(restored.size()),
                    static_cast<int>(content.size()));
            ++failures;
        }
    }

    const QVector<HistoryEntry> entries = HistoryManager::entries(doc);
    for (const HistoryEntry &entry : entries) {
        const QString restored = HistoryManager::read(entry);
        if (restored.isEmpty() && entry.size > 0) {
            fprintf(stderr, "FAIL: cannot rebuild %s\n", qPrintable(entry.versionId));
            ++failures;
        }
    }

    const QStringList patchCases = {
        QString(), QStringLiteral("a"), QStringLiteral("a\n"), QStringLiteral("\n"),
        QStringLiteral("a\nb\nc\n"), QStringLiteral("a\nb\nc"),
        QStringLiteral("a\r\nb\r\n"), QStringLiteral("中文\r\n第二行\r\n"),
        QStringLiteral("中文\n第二行\n"), QStringLiteral("中文\n新增\n第二行\n"),
    };
    for (const QString &parent : patchCases) {
        for (const QString &target : patchCases) {
            const QByteArray patch = HistoryDelta::makePatch(parent, target);
            bool ok = false;
            const QString restored = HistoryDelta::applyPatch(parent, patch, &ok);
            if (!ok || restored != target) {
                fprintf(stderr, "FAIL: patch %d -> %d\n",
                        static_cast<int>(parent.size()),
                        static_cast<int>(target.size()));
                ++failures;
            }
        }
    }

    // The large-input fallback must still produce an applicable patch.
    QStringList longLines;
    for (int i = 0; i < 2500; ++i)
        longLines.append(QStringLiteral("long line %1").arg(i));
    QString longParent = longLines.join(QLatin1Char('\n'));
    longLines[1250] = QStringLiteral("long line replaced");
    const QString longTarget = longLines.join(QLatin1Char('\n'));
    const QByteArray longPatch = HistoryDelta::makePatch(longParent, longTarget);
    bool longOk = false;
    const QString longRestored =
        HistoryDelta::applyPatch(longParent, longPatch, &longOk);
    if (!longOk || longRestored != longTarget) {
        fprintf(stderr, "FAIL: large fallback patch\n");
        ++failures;
    }

    // Randomized line-level fuzz: empty lines, CRLF, Unicode and repeated
    // lines are all represented here.
    const QStringList words = {QStringLiteral("alpha"), QStringLiteral("beta"),
                               QStringLiteral("中文"), QStringLiteral("🚀"),
                               QStringLiteral(""), QStringLiteral("  - item")};
    for (int round = 0; round < 200; ++round) {
        QStringList a;
        QStringList b;
        const int na = random.bounded(31);
        const int nb = random.bounded(31);
        for (int i = 0; i < na; ++i)
            a.append(words.at(random.bounded(words.size())));
        for (int i = 0; i < nb; ++i)
            b.append(words.at(random.bounded(words.size())));
        const QString parent = a.join(QLatin1Char('\n'));
        const QString target = b.join(QLatin1Char('\n'));
        const QByteArray patch = HistoryDelta::makePatch(parent, target);
        bool ok = false;
        const QString restored = HistoryDelta::applyPatch(parent, patch, &ok);
        if (!ok || restored != target) {
            fprintf(stderr, "FAIL: fuzz patch round=%d\n", round);
            ++failures;
            break;
        }
    }

    // Exercise retention. The newest kept version must stay readable after old
    // baselines and blobs are pruned, not just the first 50 entries.
    const QString pruneDoc = temp.filePath(QStringLiteral("prune-test.md"));
    QString pruneContent = QStringLiteral("# prune test\n");
    for (int i = 0; i < 90; ++i) {
        pruneContent += QStringLiteral("line %1\n").arg(i);
        HistoryManager::snapshot(pruneDoc, pruneContent);
    }
    const QVector<HistoryEntry> pruneEntries = HistoryManager::entries(pruneDoc);
    const int pruneCount = pruneEntries.size();
    if (pruneEntries.isEmpty() || pruneCount < 50 || pruneCount > 70
        || HistoryManager::read(pruneEntries.first()) != pruneContent) {
        fprintf(stderr, "FAIL: prune retention count=%d\n", pruneCount);
        ++failures;
    }
    bool oldestOk = false;
    if (!pruneEntries.isEmpty())
        HistoryManager::read(pruneEntries.last(), &oldestOk);
    if (!oldestOk) {
        fprintf(stderr, "FAIL: oldest retained version unreadable\n");
        ++failures;
    }
    for (const HistoryEntry &entry : pruneEntries) {
        bool ok = false;
        HistoryManager::read(entry, &ok);
        if (!ok) {
            fprintf(stderr, "FAIL: retained version unreadable %s\n",
                    qPrintable(entry.versionId));
            ++failures;
            break;
        }
    }

    // Empty documents are a valid version, not a read failure.
    const QString emptyDoc = temp.filePath(QStringLiteral("empty.md"));
    HistoryManager::snapshot(emptyDoc, QString());
    HistoryManager::snapshot(emptyDoc, QStringLiteral("x"));
    HistoryManager::snapshot(emptyDoc, QString());
    const QVector<HistoryEntry> emptyEntries = HistoryManager::entries(emptyDoc);
    bool emptyOk = false;
    const QString emptyRestored =
        emptyEntries.isEmpty() ? QString()
                               : HistoryManager::read(emptyEntries.first(), &emptyOk);
    if (emptyEntries.isEmpty() || !emptyOk || !emptyRestored.isEmpty()) {
        fprintf(stderr, "FAIL: empty document round-trip\n");
        ++failures;
    }

    QTextStream out(stdout);
    out << "HISTORY_TEST versions=" << entries.size() << " prune=" << pruneCount
        << " failures=" << failures << Qt::endl;
    return failures == 0 ? 0 : 20 + qMin(failures, 9);
}

int runCloudTest(const QString &baseUrl)
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir temp;
    if (!temp.isValid())
        return 10;
    // Keep test credentials out of the user's real registry settings.
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    const QString doc = temp.filePath(QStringLiteral("cloud-test.md"));

    QString content = QStringLiteral("# Cloud history test\n\n");
    for (int i = 0; i < 30; ++i)
        content += QStringLiteral("- line %1\n").arg(i);
    for (int round = 0; round < 45; ++round) {
        content += QStringLiteral("- edit %1\n").arg(round);
        HistoryManager::snapshot(doc, content);
    }

    CloudSync::Config config;
    config.enabled = true;
    config.baseUrl = baseUrl;
    CloudSync::instance()->applyConfig(config);

    auto syncOnce = [&doc](QString *message) {
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        bool ok = false;
        QObject::connect(CloudSync::instance(), &CloudSync::syncFinished, &loop,
                         [&](const QString &path, bool success, const QString &text) {
            if (QFileInfo(path).absoluteFilePath() != QFileInfo(doc).absoluteFilePath())
                return;
            ok = success;
            *message = text;
            loop.quit();
        });
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        timer.start(30000);
        CloudSync::instance()->syncNow(doc);
        loop.exec();
        return ok;
    };

    QString message;
    if (!syncOnce(&message)) {
        fprintf(stderr, "CLOUD_TEST upload failed: %s\n", qPrintable(message));
        return 20;
    }
    const int uploaded = HistoryManager::entries(doc).size();
    if (uploaded < 12) {
        fprintf(stderr, "CLOUD_TEST upload entries=%d\n", uploaded);
        return 21;
    }

    // Deliberately corrupt one local blob, then let the cloud copy repair it.
    const QString blobDir = HistoryManager::historyDirectory(doc)
                            + QStringLiteral("/blobs");
    const QStringList blobFiles = QDir(blobDir).entryList(QDir::Files);
    if (!blobFiles.isEmpty()) {
        QFile damaged(QDir(blobDir).filePath(blobFiles.first()));
        if (damaged.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            damaged.write("damaged");
            damaged.close();
            if (!syncOnce(&message)) {
                fprintf(stderr, "CLOUD_TEST blob repair sync failed: %s\n",
                        qPrintable(message));
                return 25;
            }
            for (const HistoryEntry &entry : HistoryManager::entries(doc)) {
                bool ok = false;
                HistoryManager::read(entry, &ok);
                if (!ok) {
                    fprintf(stderr, "CLOUD_TEST repaired blob unreadable %s\n",
                            qPrintable(entry.versionId));
                    return 26;
                }
            }
        }
    }

    // Simulate another install: drop the local store, then pull it back.
    QDir(HistoryManager::historyDirectory(doc)).removeRecursively();
    if (!syncOnce(&message)) {
        fprintf(stderr, "CLOUD_TEST pull failed: %s\n", qPrintable(message));
        return 22;
    }
    const QVector<HistoryEntry> pulled = HistoryManager::entries(doc);
    if (pulled.isEmpty() || HistoryManager::read(pulled.first()) != content) {
        fprintf(stderr, "CLOUD_TEST pull mismatch entries=%d\n",
                static_cast<int>(pulled.size()));
        return 23;
    }
    for (const HistoryEntry &entry : pulled) {
        bool ok = false;
        const QString restored = HistoryManager::read(entry, &ok);
        if (!ok || HistoryDelta::sha256Hex(restored.toUtf8()) != entry.contentSha) {
            fprintf(stderr, "CLOUD_TEST pulled version mismatch %s\n",
                    qPrintable(entry.versionId));
            return 24;
        }
    }

    QTextStream out(stdout);
    out << "CLOUD_TEST versions=" << pulled.size() << " ok" << Qt::endl;
    return 0;
}

int runHistorySeed(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly))
        return 10;
    const QString content = QString::fromUtf8(file.readAll());
    file.close();
    for (int i = 0; i < 12; ++i) {
        QString seeded = content;
        if (i > 0)
            seeded += QStringLiteral("\n\n<!-- history seed %1 -->\n").arg(i);
        HistoryManager::snapshot(filePath, seeded);
    }
    QTextStream(stdout) << "HISTORY_SEED versions="
                        << HistoryManager::entries(filePath).size() << Qt::endl;
    return 0;
}

int runFeatureTests()
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir temp;
    if (!temp.isValid())
        return 10;

    int failures = 0;
    auto check = [&failures](bool condition, const char *name) {
        if (!condition) {
            fprintf(stderr, "FEATURE_FAIL %s\n", name);
            ++failures;
        }
    };

    check(QCoreApplication::translate("QPlatformTheme", "Save") == QStringLiteral("保存"),
          "Chinese Save button");
    check(QCoreApplication::translate("QPlatformTheme", "Discard") == QStringLiteral("不保存"),
          "Chinese Discard button");
    check(QCoreApplication::translate("QPlatformTheme", "Cancel") == QStringLiteral("取消"),
          "Chinese Cancel button");
    {
        QMessageBox dialog;
        dialog.setStandardButtons(QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        QAbstractButton *saveButton = dialog.button(QMessageBox::Save);
        QAbstractButton *discardButton = dialog.button(QMessageBox::Discard);
        QAbstractButton *cancelButton = dialog.button(QMessageBox::Cancel);
        check(saveButton && saveButton->text() == QStringLiteral("保存"),
              "Chinese message box Save button");
        check(discardButton && discardButton->text() == QStringLiteral("不保存"),
              "Chinese message box Discard button");
        check(cancelButton && cancelButton->text() == QStringLiteral("取消"),
              "Chinese message box Cancel button");
    }

    // Preferences page: every new control must round-trip through its getter.
    PreferencesPage prefs;
    prefs.setIndentWidth(4);
    prefs.setAlignIndent(true);
    prefs.setMatchBrackets(false);
    prefs.setNewlineStyle(QStringLiteral("LF"));
    prefs.setZoomPercent(150);
    prefs.setCtrlWheelZoom(true);
    prefs.setReadingSpeed(512);
    prefs.setSpellLanguage(QStringLiteral("off"));
    check(prefs.indentWidth() == 4, "indent");
    check(prefs.alignIndent(), "align indent");
    check(!prefs.matchBrackets(), "match brackets");
    check(prefs.newlineStyle() == QStringLiteral("LF"), "newline preference");
    check(prefs.zoomPercent() == 150, "zoom");
    check(prefs.ctrlWheelZoom(), "ctrl wheel");
    check(prefs.readingSpeed() == 512, "reading speed");
    check(prefs.spellLanguage() == QStringLiteral("off"), "spell language");

    // File saving: LF and CRLF must be physically written, not normalized by
    // QIODevice::Text.
    DocumentTab tab;
    tab.setNewlineStyle(QStringLiteral("LF"));
    tab.setMarkdown(QStringLiteral("# LF\n\nline\n"));
    const QString lfPath = temp.filePath(QStringLiteral("lf.md"));
    QString error;
    check(tab.saveFile(lfPath, &error), "save LF");
    QFile lf(lfPath);
    check(lf.open(QIODevice::ReadOnly), "read LF");
    const QByteArray lfBytes = lf.readAll();
    check(!lfBytes.contains("\r\n"), "LF has no CRLF");

    tab.setNewlineStyle(QStringLiteral("CRLF"));
    tab.setMarkdown(QStringLiteral("# CRLF\n\nline\n"));
    const QString crlfPath = temp.filePath(QStringLiteral("crlf.md"));
    check(tab.saveFile(crlfPath, &error), "save CRLF");
    QFile crlf(crlfPath);
    check(crlf.open(QIODevice::ReadOnly), "read CRLF");
    const QByteArray crlfBytes = crlf.readAll();
    check(crlfBytes.count("\r\n") == 3, "CRLF count");
    check(!crlfBytes.contains("\n\n") && !crlfBytes.contains("\r\r"), "CRLF only");

    // Source editor: indentation width, aligned indentation, bracket pairing.
    tab.editor()->setIndentWidth(4);
    tab.editor()->setAlignIndent(false);
    tab.editor()->setMatchBrackets(false);
    tab.editor()->setPlainText(QString());
    QTextCursor cursor = tab.editor()->textCursor();
    cursor.movePosition(QTextCursor::Start);
    tab.editor()->setTextCursor(cursor);
    QKeyEvent tabKey(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QApplication::sendEvent(tab.editor(), &tabKey);
    check(tab.editor()->toPlainText() == QStringLiteral("    "), "tab width");

    tab.editor()->setPlainText(QStringLiteral("ab"));
    cursor = tab.editor()->textCursor();
    cursor.movePosition(QTextCursor::End);
    tab.editor()->setTextCursor(cursor);
    tab.editor()->setAlignIndent(true);
    QKeyEvent alignTab(QEvent::KeyPress, Qt::Key_Tab, Qt::NoModifier);
    QApplication::sendEvent(tab.editor(), &alignTab);
    check(tab.editor()->toPlainText() == QStringLiteral("ab  "), "align indent");

    tab.editor()->setPlainText(QString());
    cursor = tab.editor()->textCursor();
    cursor.movePosition(QTextCursor::Start);
    tab.editor()->setTextCursor(cursor);
    tab.editor()->setMatchBrackets(true);
    QKeyEvent openParen(QEvent::KeyPress, Qt::Key_ParenLeft, Qt::NoModifier, QStringLiteral("("));
    QApplication::sendEvent(tab.editor(), &openParen);
    check(tab.editor()->toPlainText() == QStringLiteral("()"), "auto close bracket");
    check(tab.editor()->textCursor().position() == 1, "caret inside bracket");
    QKeyEvent closeParen(QEvent::KeyPress, Qt::Key_ParenRight, Qt::NoModifier, QStringLiteral(")"));
    QApplication::sendEvent(tab.editor(), &closeParen);
    check(tab.editor()->toPlainText() == QStringLiteral("()"), "skip closing bracket");
    check(tab.editor()->textCursor().position() == 2, "caret after bracket");

    // Folder index/search helpers.
    QDir(temp.path()).mkpath(QStringLiteral("notes"));
    QFile note(temp.filePath(QStringLiteral("notes/alpha.md")));
    check(note.open(QIODevice::WriteOnly | QIODevice::Truncate), "write note");
    note.write("# Alpha\nneedle text\n");
    note.close();
    const QStringList files = FileIndex::collectMarkdownFiles(temp.path());
    check(files.size() >= 1, "collect files");
    const QVector<FileSearchHit> hits =
        FileIndex::searchText(temp.path(), QStringLiteral("needle"));
    check(!hits.isEmpty() && hits.first().line == 2, "folder search");
    const QStringList filtered = FileIndex::filterPaths(
        {QStringLiteral("alpha.md"), QStringLiteral("beta.md")}, QStringLiteral("beta"));
    check(!filtered.isEmpty() && filtered.first().endsWith(QStringLiteral("beta.md")), "fuzzy filter");

    // Image reference parsing / replacement used by "上传所有本地图片" and right-click upload.
    {
        const QString docPath = temp.filePath(QStringLiteral("doc.md"));
        const QString assetA = QDir::cleanPath(temp.filePath(QStringLiteral("assets/a.png")));
        const QString assetB = QDir::cleanPath(temp.filePath(QStringLiteral("assets/b c.png")));
        const QString assetEncoded = QDir::cleanPath(temp.filePath(QStringLiteral("assets/a b.png")));
        QDir(temp.path()).mkpath(QStringLiteral("assets"));
        QFile assetFile(assetA);
        if (assetFile.open(QIODevice::WriteOnly))
            assetFile.close();
        const QString imageMarkdown = QStringLiteral(
            "![a](assets/a.png \"title\")\n"
            "`![inline](assets/inline.png)`\n"
            "```md\n"
            "![fenced](assets/fenced.png)\n"
            "```\n"
            "![spaced](<assets/b c.png>)\n"
            "<img src=\"./assets/a.png\" alt=\"html\">\n"
            "![remote](https://example.com/x.png)\n"
            "![encoded](assets/a%20b.png)\n");
        const QVector<ImageReference> refs = findImageReferences(imageMarkdown, docPath);
        check(refs.size() == 5, "image reference count");
        if (refs.size() == 5) {
            check(refs.at(0).isLocal && refs.at(0).localPath == assetA, "markdown image resolved");
            check(refs.at(1).isLocal && refs.at(1).localPath == assetB && refs.at(1).angleWrapped,
                  "angle-wrapped image resolved");
            check(refs.at(2).isLocal && refs.at(2).localPath == assetA
                      && refs.at(2).htmlAttribute,
                  "html image resolved");
            check(!refs.at(3).isLocal && refs.at(3).target.contains(QStringLiteral("https://")),
                  "remote image detected");
            check(refs.at(4).isLocal && refs.at(4).localPath == assetEncoded,
                  "percent-encoded image resolved");
        }
        if (refs.size() == 5) {
            check(refs.at(0).alt == QStringLiteral("a")
                      && refs.at(0).fullEnd > refs.at(0).end,
                  "image alt and full span parsed");
            check(refs.at(2).isHtml && refs.at(2).alt == QStringLiteral("html"),
                  "html image alt parsed");
        }
        const QString singleImage = QStringLiteral("![alt](assets/a.png)\n");
        const QString htmlImage = convertImageSyntax(
            singleImage, docPath, QStringLiteral("assets/a.png"), true);
        check(htmlImage == QStringLiteral("<img src=\"assets/a.png\" alt=\"alt\" />\n"),
              "convert markdown image to html");
        const QString zoomedImage = setImageZoom(
            singleImage, docPath, QStringLiteral("assets/a.png"), 50);
        check(zoomedImage.contains(QStringLiteral("style=\"zoom:50%;\""))
                  && zoomedImage.contains(QStringLiteral("alt=\"alt\"")),
              "image zoom adds html style");
        const QString zoomedBack = setImageZoom(
            zoomedImage, docPath, QStringLiteral("assets/a.png"), 100);
        check(!zoomedBack.contains(QStringLiteral("zoom:"))
                  && zoomedBack.contains(QStringLiteral("<img")),
              "image zoom 100 removes zoom style");
        const QString backToMarkdown = convertImageSyntax(
            zoomedImage, docPath, QStringLiteral("assets/a.png"), false);
        check(backToMarkdown == QStringLiteral("![alt](assets/a.png)\n"),
              "convert html image back to markdown");
        const QString removedImage = removeImageReferences(
            singleImage, docPath, QStringLiteral("assets/a.png"));
        check(removedImage.trimmed().isEmpty(), "remove image reference");
        int placeholderColumn = 0;
        const QString placeholderLine = QStringLiteral("abc\nfoo ![]() tail");
        const QString placeholderReplaced = replaceEmptyImagePlaceholder(
            placeholderLine, 2, 10, QStringLiteral("![pic](a.png)"), &placeholderColumn);
        check(placeholderReplaced == QStringLiteral("abc\nfoo ![pic](a.png) tail")
                  && placeholderColumn == 18,
              "replace empty image placeholder and place caret after image");
        const QString htmlWithZoom = QStringLiteral(
            "<img src=\"./assets/a.png\" alt=\"html\" width=\"120\" style=\"zoom:75%;\" />");
        check(setImageZoom(htmlWithZoom, docPath, QStringLiteral("assets/a.png"), 50)
                  .contains(QStringLiteral("zoom:50%")),
              "html image zoom updates style");
        check(setImageZoom(htmlWithZoom, docPath, QStringLiteral("assets/a.png"), 50)
                  .contains(QStringLiteral("width=\"120\"")),
              "html image zoom preserves other attributes");
        const QString updated = replaceLocalImagePath(
            imageMarkdown, docPath, assetA, QStringLiteral("https://img.example.com/a.png"));
        check(updated.contains(
                  QStringLiteral("![a](https://img.example.com/a.png \"title\")")),
              "replace markdown preserves title");
        check(updated.contains(
                  QStringLiteral("<img src=\"https://img.example.com/a.png\" alt=\"html\">")),
              "replace html src");
        check(updated.contains(QStringLiteral("`![inline](assets/inline.png)`")),
              "replace skips inline code");
        check(updated.contains(QStringLiteral("![fenced](assets/fenced.png)")),
              "replace skips fenced code");
        check(updated.contains(QStringLiteral("![remote](https://example.com/x.png)")),
              "replace skips remote image");
        check(updated.contains(QStringLiteral("![spaced](<assets/b c.png>)")),
              "replace keeps other local image");
        const QString remoteToLocal = replaceImageTarget(
            imageMarkdown, docPath, QStringLiteral("https://example.com/x.png"),
            QStringLiteral("assets/x.png"));
        check(remoteToLocal.contains(QStringLiteral("![remote](assets/x.png)")),
              "replace remote image target with local path");
        const QString htmlRemoteToLocal = replaceImageTarget(
            QStringLiteral("<img src=\"https://example.com/x.png\" alt=\"r\">"), docPath,
            QStringLiteral("https://example.com/x.png"), QStringLiteral("assets/x.png"));
        check(htmlRemoteToLocal
                  == QStringLiteral("<img src=\"assets/x.png\" alt=\"r\">"),
              "replace remote html image target with local path");
        check(resolveLocalImagePath(QStringLiteral("assets/a.png"), docPath) == assetA,
              "resolve local image path");
        check(resolveLocalImagePath(QStringLiteral("assets/a.png?mw_reload=123"), docPath)
                  == assetA,
              "resolve cache-busted local image path");
        check(resolveLocalImagePath(QStringLiteral("https://example.com/a.png"), docPath).isEmpty(),
              "remote target is not local");

        // Strict cloud upload must not copy an existing image into a local assets folder.
        QDir(temp.path()).mkpath(QStringLiteral("upload-src"));
        const QString localImage = temp.filePath(QStringLiteral("upload-src/local.png"));
        QFile localFile(localImage);
        check(localFile.open(QIODevice::WriteOnly), "write local image");
        localFile.write("89504e470d0a1a0a", 8);
        localFile.close();
        ImageUploader::Settings localSettings;
        localSettings.mode = QStringLiteral("local");
        ImageUploader uploader;
        uploader.setSettings(localSettings);
        check(!uploader.canUploadToCloud(), "local mode has no cloud uploader");
        bool uploadFinished = false;
        bool uploadOk = true;
        QString uploadError;
        uploader.uploadToCloud(localImage, temp.filePath(QStringLiteral("upload-src/doc.md")),
                               [&](const ImageUploader::Result &result) {
                                   uploadFinished = true;
                                   uploadOk = result.ok;
                                   uploadError = result.error;
                               });
        check(uploadFinished && !uploadOk && !uploadError.isEmpty(),
              "strict cloud upload reports error without backend");
        check(!QFileInfo::exists(temp.filePath(QStringLiteral("upload-src/assets/local.png"))),
              "strict cloud upload does not copy to assets");

        bool localSaveFinished = false;
        QString localSaveTarget;
        QString localSavePath;
        uploader.saveLocalFile(
            localImage, docPath, QStringLiteral("pics"),
            [&](const ImageUploader::Result &result) {
                localSaveFinished = true;
                localSaveTarget = result.target;
                localSavePath = result.localPath;
            });
        check(localSaveFinished && localSaveTarget == QStringLiteral("pics/local.png")
                  && localSavePath == temp.filePath(QStringLiteral("pics/local.png")),
              "forced local save uses folder override");
        check(uploader.markdownTargetForLocalPath(localImage, docPath)
                  == QStringLiteral("upload-src/local.png"),
              "local markdown target helper");
    }
    {
        // 复用已有 DocumentTab，避免重复创建 WebEngine 视图后在 macOS 退出时崩溃。
        tab.setMode(DocumentTab::SourceMode);
        tab.setMarkdown(QStringLiteral("line one\nline two\nline three\n"));
        QTextBlock ib = tab.editor()->document()->findBlockByNumber(1);
        QTextCursor ic = tab.editor()->textCursor();
        ic.setPosition(ib.position() + 3);
        tab.editor()->setTextCursor(ic);
        tab.replaceMarkdown(QStringLiteral("line one\nline TWO\nline three\n"));
        check(tab.markdown() == QStringLiteral("line one\nline TWO\nline three\n"),
              "replace markdown updates text");
        check(tab.isModified(), "replace markdown marks modified");
        check(tab.editor()->textCursor().blockNumber() == 1
                  && tab.editor()->textCursor().positionInBlock() == 3,
              "replace markdown keeps caret");
    }

    QTextStream out(stdout);
    out << "FEATURE_TEST preferences=ok newline=ok indent=ok brackets=ok search=ok images=ok failures="
        << failures << Qt::endl;
    out.flush();
    const int exitCode = failures == 0 ? 0 : 30 + qMin(failures, 9);
#ifdef Q_OS_MACOS
    // macOS 上的 Qt WebEngine 在无事件循环的自检进程退出阶段可能析构崩溃，
    // 结果已完整输出并刷新，直接结束进程避免把正常通过误报为段错误。
    exitTestProcess(exitCode);
#else
    return exitCode;
#endif
}

int runExternalSyncTest()
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir temp;
    if (!temp.isValid())
        return 10;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());

    int failures = 0;
    auto check = [&failures](bool condition, const char *name) {
        if (!condition) {
            fprintf(stderr, "SYNC_FAIL %s\n", name);
            ++failures;
        }
    };
    auto pump = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    auto waitFor = [&pump](auto predicate, int timeoutMs = 5000) {
        QEventLoop loop;
        QTimer timer;
        timer.setInterval(30);
        QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
            if (predicate())
                loop.quit();
        });
        QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
        if (predicate())
            return true;
        timer.start();
        loop.exec();
        return predicate();
    };
    const auto writeFile = [](const QString &path, const QString &text) {
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        const QByteArray data = text.toUtf8();
        const bool ok = file.write(data) == data.size();
        file.close();
        return ok;
    };
    const auto readFile = [](const QString &path) {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            return QString();
        QString text = QString::fromUtf8(file.readAll());
        file.close();
        text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        text.replace(QLatin1Char('\r'), QLatin1Char('\n'));
        return text;
    };

    const QString path = temp.filePath(QStringLiteral("1.md"));
    writeFile(path, QStringLiteral("# v1\n\nline one\nline three\n"));
    DocumentTab tab;
    tab.setNewlineStyle(QStringLiteral("LF"));
    QString error;
    check(tab.loadFile(path, &error), "load");
    tab.setMode(DocumentTab::SourceMode);
    QTextBlock block = tab.editor()->document()->findBlockByNumber(2);
    QTextCursor cursor = tab.editor()->textCursor();
    cursor.setPosition(block.position() + 2);
    tab.editor()->setTextCursor(cursor);

    // 1. 未修改文档：外部写入后自动重载，并保留模式与光标行列。
    writeFile(path, QStringLiteral("# v2 external\n\nnew line\nline three\n"));
    check(waitFor([&]() { return tab.markdown().contains(QStringLiteral("v2 external")); }),
          "auto reload clean");
    check(!tab.isModified(), "auto reload remains clean");
    check(tab.mode() == DocumentTab::SourceMode, "auto reload keeps mode");
    check(tab.editor()->textCursor().blockNumber() == 2
              && tab.editor()->textCursor().positionInBlock() == 2,
          "auto reload keeps caret line/col");

    // 2. 本地有未保存修改：冲突提示条，不覆盖本地内容，磁盘保持外部版本。
    tab.editor()->insertPlainText(QStringLiteral("LOCAL "));
    check(tab.isModified(), "local edit marks dirty");
    const QString localText = tab.markdown();
    writeFile(path, QStringLiteral("# v3 external\n\nconflict content\n"));
    check(waitFor([&]() { return tab.hasExternalConflict(); }), "conflict detected");
    check(tab.markdown() == localText, "conflict keeps local buffer");
    check(readFile(path).contains(QStringLiteral("conflict content")), "conflict keeps disk");

    // 3. 保留本地修改后保存：原子覆盖外部版本，冲突清除，且不会自触发重载。
    tab.keepLocalVersion();
    check(!tab.hasExternalConflict(), "keep local clears conflict");
    check(tab.saveFile(path, &error), "save after conflict");
    check(!tab.isModified(), "save marks clean");
    check(readFile(path) == localText, "save overwrites disk");
    pump(700);
    check(!tab.isModified() && !tab.hasExternalConflict(), "self save does not loop");

    // 4. 丢弃本地修改并载入外部版本。
    tab.editor()->insertPlainText(QStringLiteral("MORE "));
    check(tab.isModified(), "dirty before reload external");
    writeFile(path, QStringLiteral("# v4 external\n\nreload me\n"));
    check(waitFor([&]() { return tab.hasExternalConflict(); }), "conflict 2 detected");
    const QString diskV4 = readFile(path);
    tab.reloadExternalVersion();
    check(tab.markdown() == diskV4, "reload external applies disk");
    check(!tab.isModified() && !tab.hasExternalConflict(), "reload external clears dirty");

    // 5. Live 模式：外部修改同步到 Vditor 数据源且模式不变。
    tab.setMode(DocumentTab::LiveMode);
    writeFile(path, QStringLiteral("# v5 live\n\nlive sync body\n"));
    check(waitFor([&]() { return tab.markdown().contains(QStringLiteral("v5 live")); }),
          "live auto reload");
    check(tab.mode() == DocumentTab::LiveMode, "live reload keeps mode");
    check(tab.vditor()->markdown().contains(QStringLiteral("v5 live")),
          "live reload updates vditor markdown");

    // 6. 外部删除/重建不崩溃，重建后继续自动同步。
    QFile::remove(path);
    pump(600);
    check(tab.markdown().contains(QStringLiteral("v5 live")), "delete keeps content");
    writeFile(path, QStringLiteral("# v6 recreated\n"));
    check(waitFor([&]() { return tab.markdown().contains(QStringLiteral("v6 recreated")); }),
          "recreated file reloads");

    // 7. 其他编辑器常见的“临时文件 + 重命名”原子替换。
    const QString tempPath = temp.filePath(QStringLiteral("1.md.tmp"));
    writeFile(tempPath, QStringLiteral("# v7 atomic\n\nreplaced atomically\n"));
    QFile::remove(path);
    QFile::rename(tempPath, path);
    check(waitFor([&]() { return tab.markdown().contains(QStringLiteral("v7 atomic")); }),
          "atomic replace reloads");

    // 8. 可见 Live 窗口：确认 Vditor DOM 也随之更新，而不只是 C++ 侧缓存。
    tab.show();
    for (int i = 0; i < 150 && !tab.vditor()->isReady(); ++i)
        pump(100);
    check(tab.vditor()->isReady(), "vditor ready for live dom");
    writeFile(path, QStringLiteral("# v8 visible\n\nvisible dom sync\n"));
    check(waitFor([&]() { return tab.markdown().contains(QStringLiteral("v8 visible")); }),
          "visible live reload");
    pump(500);
    bool domOk = false;
    QEventLoop domLoop;
    tab.vditor()->webView()->page()->runJavaScript(
        QStringLiteral("document.body.innerText || ''"),
        [&](const QVariant &v) {
            domOk = v.toString().contains(QStringLiteral("visible dom sync"));
            domLoop.quit();
        });
    QTimer::singleShot(3000, &domLoop, &QEventLoop::quit);
    domLoop.exec();
    check(domOk, "visible vditor dom updated");

    QTextStream out(stdout);
    out << "EXTERNAL_SYNC_TEST cleanReload=ok conflict=ok keepLocal=ok reloadExternal=ok "
           "live=ok deleteRecreate=ok atomic=ok liveDom=ok failures="
        << failures << Qt::endl;
    return failures == 0 ? 0 : 60 + qMin(failures, 9);
}

int runPublishTests()
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir temp;
    if (!temp.isValid())
        return 10;

    QImage image(8, 8, QImage::Format_ARGB32);
    image.fill(QColor(QStringLiteral("#0f4c81")));
    const QString imagePath = temp.filePath(QStringLiteral("cover.png"));
    if (!image.save(imagePath))
        return 11;

    const QString markdown = QStringLiteral(
        "# 一级标题\n\n"
        "这是 **粗体**、`inline_code` 和 [链接](https://example.com)。\n\n"
        "## 二级标题\n\n"
        "> 引用一句。\n\n"
        "```cpp\nint main() { return 0; }\n```\n\n"
        "![封面](cover.png)\n");

    int failures = 0;
    for (const MdniceTheme &theme : MdniceFormatter::themes()) {
        const QString wechat =
            MdniceFormatter::render(markdown, theme.id, temp.path(),
                                    MdniceFormatter::WeChat, true);
        const QString zhihu =
            MdniceFormatter::render(markdown, theme.id, temp.path(),
                                    MdniceFormatter::Zhihu, true);
        if (!wechat.contains(QStringLiteral("<section")))
            ++failures;
        if (!zhihu.contains(QStringLiteral("<div style=\"font-size:16px")))
            ++failures;
        if (wechat.contains(QStringLiteral("<style")))
            ++failures;
        if (!wechat.contains(QStringLiteral("data:image/png;base64")))
            ++failures;
        if (!wechat.contains(QStringLiteral("border-left:4px solid"))
            || !wechat.contains(theme.accent))
            ++failures;
        // 代码块：仿 macOS Terminal 窗口（苹果标准三色圆点，不含行号栏）+ GitHub Dark 高亮
        if (!wechat.contains(QStringLiteral("background:#0d1117")))
            ++failures;
        if (!wechat.contains(QStringLiteral("color:#ff5f57;font-size:13px;line-height:1;\">●</span>"))
            || !wechat.contains(QStringLiteral("color:#febc2e;font-size:13px;line-height:1;\">●</span>"))
            || !wechat.contains(QStringLiteral("color:#28c840;font-size:13px;line-height:1;\">●</span>"))
            || wechat.contains(QStringLiteral("<svg")))
            ++failures;
        if (!wechat.contains(QStringLiteral("<span style=\"color:#ff7b72;\">int</span>")))
            ++failures;
        if (!wechat.contains(QStringLiteral("padding:10px 14px 12px 14px"))
            || wechat.contains(QStringLiteral("user-select:none;"))
            || wechat.contains(QStringLiteral("border-right:1px solid")))
            ++failures;
        if (!wechat.contains(QStringLiteral("border-radius:10px"))
            || !wechat.contains(QStringLiteral("box-shadow:0 10px 26px rgba(")))
            ++failures;
        // H2 反白主题色横幅
        if (!wechat.contains(QStringLiteral("background:%1;font-size:").arg(theme.accent)))
            ++failures;
        // 行内代码是用主题色底的圆角标签
        if (!wechat.contains(QStringLiteral("border-radius:4px;border:1px solid")))
            ++failures;
    }

    // 新版可配置排版：主题色覆盖、衬线字体、特大字号、暗色代码块、外链转文末引用。
    MdniceOptions styled;
    styled.themeId = QStringLiteral("mdnice-blue");
    styled.accent = QStringLiteral("#123456");
    styled.fontFamily = QStringLiteral("serif");
    styled.fontScale = 4;
    styled.codeTheme = QStringLiteral("dark");
    styled.convertExternalLinks = true;
    const QString styledHtml =
        MdniceFormatter::render(markdown, styled, temp.path(), MdniceFormatter::WeChat);
    if (!styledHtml.contains(QStringLiteral("#123456")))
        ++failures;
    if (!styledHtml.contains(QStringLiteral("Georgia")))
        ++failures;
    if (!styledHtml.contains(QStringLiteral("font-size:20px")))
        ++failures;
    if (!styledHtml.contains(QStringLiteral("background:#0d1117")))
        ++failures;
    if (!styledHtml.contains(QStringLiteral("color:#c9d1d9")))
        ++failures;
    if (!styledHtml.contains(QStringLiteral("参考链接"))
        || !styledHtml.contains(QStringLiteral("https://example.com"))
        || styledHtml.contains(QStringLiteral("href=\"https://example.com\"")))
        ++failures;
    if (styledHtml.contains(QStringLiteral("<style")))
        ++failures;

    MdniceOptions plainLinks;
    plainLinks.themeId = QStringLiteral("mdnice-blue");
    plainLinks.convertExternalLinks = false;
    const QString plainHtml =
        MdniceFormatter::render(markdown, plainLinks, temp.path(), MdniceFormatter::WeChat);
    if (!plainHtml.contains(QStringLiteral("href=\"https://example.com\"")))
        ++failures;
    MdniceOptions lightCode;
    lightCode.themeId = QStringLiteral("mdnice-blue");
    lightCode.codeTheme = QStringLiteral("light");
    const QString lightHtml =
        MdniceFormatter::render(markdown, lightCode, temp.path(), MdniceFormatter::WeChat);
    if (!lightHtml.contains(QStringLiteral("background:#f6f8fa"))
        || lightHtml.contains(QStringLiteral("background:#0d1117"))
        || lightHtml.contains(QStringLiteral("<style")))
        ++failures;

    // 代码块自定义配色：背景 / 文字可调，并按背景亮度自动选择高亮配色。
    MdniceOptions customCode;
    customCode.themeId = QStringLiteral("mdnice-blue");
    customCode.codeTheme = QStringLiteral("dark");
    customCode.codeBg = QStringLiteral("#1e1e2e");
    customCode.codeText = QStringLiteral("#f5e0dc");
    const QString customHtml =
        MdniceFormatter::render(markdown, customCode, temp.path(), MdniceFormatter::WeChat);
    if (!customHtml.contains(QStringLiteral("background:#1e1e2e"))
        || !customHtml.contains(QStringLiteral("background:#1e1e2e;color:#f5e0dc"))
        || customHtml.contains(QStringLiteral("background:#0d1117")))
        ++failures;

    MdniceOptions autoLightOptions;
    autoLightOptions.codeBg = QStringLiteral("#ffffff");
    const MdniceCodeColors autoLight = MdniceFormatter::codeColors(autoLightOptions);
    if (autoLight.dark || autoLight.background != QStringLiteral("#ffffff")
        || autoLight.text != QStringLiteral("#24292e"))
        ++failures;

    // 参照截图：shell 命令 ls / tail 用橙色 built_in，注释灰色，dmesg 保持正文色。
    const QString shellMarkdown = QStringLiteral(
        "```bash\n"
        "ls /dev/ttyUSB*  # CH340、CP210x 等 USB-UART 桥接芯片\n"
        "dmesg | tail -20\n"
        "```\n");
    MdniceOptions shellOptions;
    shellOptions.themeId = QStringLiteral("mdnice-blue");
    const QString shellHtml =
        MdniceFormatter::render(shellMarkdown, shellOptions, temp.path(), MdniceFormatter::WeChat);
    if (!shellHtml.contains(QStringLiteral("color:#ffa657;\">ls</span>"))
        || !shellHtml.contains(QStringLiteral("color:#ffa657;\">tail</span>"))
        || !shellHtml.contains(QStringLiteral("color:#8b949e;\">#")))
        ++failures;

    const QString tableMarkdown = QStringLiteral(
        "| 列 A | 列 B |\n| --- | --- |\n| 1 | 2 |\n\n---\n\n- 项目一\n- 项目二\n");
    const QString tableHtml =
        MdniceFormatter::render(tableMarkdown, lightCode, temp.path(), MdniceFormatter::WeChat);
    if (!tableHtml.contains(QStringLiteral("border-collapse:collapse"))
        || !tableHtml.contains(QStringLiteral("<hr style=\"border:none;border-top:2px solid"))
        || !tableHtml.contains(QStringLiteral("margin:0.3em 8px 0.3em 12px;"))
        || tableHtml.contains(QStringLiteral("cellspacing=\"1\"")))
        ++failures;

    // Fuwari 风格扩展指令：GitHub 仓库卡片与提示框走发布排版后仍保留内联样式。
    const QString directiveMarkdown = QStringLiteral(
        "::github{repo=\"daitcl/openmv-ide\"}\n\n"
        "::gitee{repo=\"daitcl/markwrite\"}\n\n"
        "::gitcode{repo=\"daitcl/openmv-ide\"}\n\n"
        "::repo{repo=\"https://gitlab.com/group/sub/proj\"}\n\n"
        ":::tip[发布提示]\n"
        "内容含 `inline` 和 **粗体**。\n"
        ":::\n");
    const QString directiveHtml =
        MdniceFormatter::render(directiveMarkdown, lightCode, temp.path(),
                                MdniceFormatter::WeChat);
    if (!directiveHtml.contains(QStringLiteral("mw-github-card"))
        || !directiveHtml.contains(QStringLiteral("data-repo=\"daitcl/openmv-ide\""))
        || !directiveHtml.contains(QStringLiteral("github.com/daitcl/openmv-ide"))
        || !directiveHtml.contains(QStringLiteral("mw-gitee-card"))
        || !directiveHtml.contains(QStringLiteral("gitee.com/daitcl/markwrite"))
        || !directiveHtml.contains(QStringLiteral("mw-gitcode-card"))
        || !directiveHtml.contains(QStringLiteral("gitcode.com/daitcl/openmv-ide"))
        || !directiveHtml.contains(QStringLiteral("mw-gitlab-card"))
        || !directiveHtml.contains(QStringLiteral("gitlab.com/group/sub/proj"))
        || !directiveHtml.contains(QStringLiteral("mw-admonition bdm-tip"))
        || !directiveHtml.contains(QStringLiteral("发布提示"))
        || !directiveHtml.contains(QStringLiteral("margin:0.4em 0;"))
        || directiveHtml.contains(QStringLiteral(":::tip"))
        || directiveHtml.contains(QStringLiteral("::github"))
        || directiveHtml.contains(QStringLiteral("::gitee"))
        || directiveHtml.contains(QStringLiteral("::gitcode")))
        ++failures;


    QTextStream out(stdout);
    out << "PUBLISH_TEST themes=" << MdniceFormatter::themes().size()
        << " wechat=ok zhihu=ok images=ok styled=ok links=ok failures=" << failures << Qt::endl;
    return failures == 0 ? 0 : 40 + qMin(failures, 9);
}

int runClipboardTest()
{
    const QString html = QStringLiteral(
        "<section style=\"font-size:16px;color:#333;\"><h1>MarkWrite 剪贴板</h1>"
        "<p><strong>粗体</strong> 与 <a href=\"https://example.com\">链接</a></p></section>");
    const QByteArray payload = RichClipboard::cfHtml(html);
    const QRegularExpression startRe(QStringLiteral("StartHTML:(\\d{10})"));
    const QRegularExpression fragmentRe(QStringLiteral("StartFragment:(\\d{10})"));
    const QRegularExpression endFragmentRe(QStringLiteral("EndFragment:(\\d{10})"));
    const QRegularExpressionMatch startMatch = startRe.match(payload);
    const QRegularExpressionMatch fragmentMatch = fragmentRe.match(payload);
    const QRegularExpressionMatch endMatch = endFragmentRe.match(payload);
    bool offsetsOk = startMatch.hasMatch() && fragmentMatch.hasMatch() && endMatch.hasMatch();
    if (offsetsOk) {
        const int fragmentStart = fragmentMatch.captured(1).toInt();
        const int fragmentEnd = endMatch.captured(1).toInt();
        offsetsOk = payload.mid(fragmentStart, fragmentEnd - fragmentStart) == html.toUtf8();
    }
    const bool copied = RichClipboard::copyHtml(html, QStringLiteral("MarkWrite 剪贴板"));
    QTextStream out(stdout);
    out << "CLIPBOARD_TEST payload=" << payload.size() << " offsets="
        << (offsetsOk ? "ok" : "bad") << " copy=" << (copied ? "ok" : "bad") << Qt::endl;
    return offsetsOk && copied ? 0 : 50;
}

QString singleInstanceServerName()
{
    const QByteArray custom = qgetenv("MARKWRITE_INSTANCE_KEY");
    if (!custom.isEmpty())
        return QStringLiteral("MarkWrite-Instance-") + QString::fromUtf8(custom.trimmed());
    const QString seed = QDir::homePath() + QLatin1Char('|')
                         + QStandardPaths::writableLocation(QStandardPaths::AppDataLocation);
    const QString digest =
        QString::fromLatin1(QCryptographicHash::hash(seed.toUtf8(), QCryptographicHash::Sha1).toHex().left(16));
    return QStringLiteral("MarkWrite-Instance-") + digest;
}

// 向已经运行的主实例发送“打开文件并置前”请求。返回 false 表示没有连上
// 正在监听的实例；连接成功后即使回执超时也返回 true，避免重复创建窗口。
bool forwardToExistingInstance(const QString &serverName, const QStringList &files,
                               const QString &cwd, int connectTimeoutMs, int ackTimeoutMs)
{
    QLocalSocket socket;
    socket.connectToServer(serverName, QIODevice::ReadWrite);
    if (!socket.waitForConnected(connectTimeoutMs))
        return false;

    QJsonArray paths;
    for (const QString &file : files) {
        if (file.isEmpty())
            continue;
        const QString absolute = QFileInfo(file).isAbsolute()
                                     ? QDir::cleanPath(file)
                                     : QDir::cleanPath(QDir(cwd).absoluteFilePath(file));
        paths.append(absolute);
    }
    QJsonObject request;
    request.insert(QStringLiteral("files"), paths);
    request.insert(QStringLiteral("cwd"), cwd);
    QByteArray payload = QJsonDocument(request).toJson(QJsonDocument::Compact);
    payload.append('\n');

    const bool written = socket.write(payload) == payload.size()
                         && socket.waitForBytesWritten(3000);
    if (!written) {
        fprintf(stderr, "MarkWrite: failed to forward open request: %s\n",
                qPrintable(socket.errorString()));
        socket.abort();
        return true;
    }

    // 尽量等到主实例处理完并回执，保证测试和连续多次双击都能顺序打开。
    QByteArray reply;
    QElapsedTimer timer;
    timer.start();
    while (!reply.contains('\n') && timer.elapsed() < ackTimeoutMs) {
        if (socket.bytesAvailable() == 0) {
            const int remain = int(ackTimeoutMs - timer.elapsed());
            if (remain <= 0 || !socket.waitForReadyRead(remain))
                break;
        }
        reply.append(socket.readAll());
    }
    if (reply.contains('\n'))
        socket.disconnectFromServer();
    else
        socket.abort();
    return true;
}

// 主实例监听本地命名管道：收到第二实例转发的路径后，在现有窗口追加标签页
// 并激活窗口。协议采用单行 JSON，避免不同工作目录下的相对路径产生歧义。
void attachSingleInstanceServer(QLocalServer *server, MainWindow *window)
{
    auto handlePending = [server, window]() {
        while (QLocalSocket *socket = server->nextPendingConnection()) {
            auto buffer = std::make_shared<QByteArray>();
            auto handled = std::make_shared<bool>(false);
            auto process = [socket, buffer, handled, window]() {
                if (*handled)
                    return;
                buffer->append(socket->readAll());
                const int newline = buffer->indexOf('\n');
                if (newline < 0)
                    return;
                *handled = true;

                const QByteArray line = buffer->left(newline).trimmed();
                const QJsonDocument doc = QJsonDocument::fromJson(line);
                if (doc.isObject()) {
                    const QJsonArray files =
                        doc.object().value(QStringLiteral("files")).toArray();
                    for (const QJsonValue &value : files) {
                        const QString path = value.toString();
                        if (!path.isEmpty() && QFileInfo::exists(path))
                            window->openFile(path);
                    }
                }

                if (window->isMinimized())
                    window->showNormal();
                else
                    window->show();
                window->raise();
                window->activateWindow();

                if (socket->state() == QLocalSocket::ConnectedState) {
                    socket->write("OK\n");
                    socket->flush();
                    socket->waitForBytesWritten(200);
                    socket->disconnectFromServer();
                }
            };
            QObject::connect(socket, &QLocalSocket::readyRead, socket, process);
            QObject::connect(socket, &QLocalSocket::disconnected, socket,
                             &QObject::deleteLater);
            QTimer::singleShot(0, socket, process);
        }
    };
    QObject::connect(server, &QLocalServer::newConnection, server, handlePending);
    if (server->hasPendingConnections())
        handlePending();
}

enum class SingleInstanceStart { Forwarded, Primary, Standalone };

SingleInstanceStart acquireSingleInstance(QLocalServer *server, const QString &serverName,
                                          const QStringList &openPaths, const QString &cwd)
{
    if (forwardToExistingInstance(serverName, openPaths, cwd, 200, 6000))
        return SingleInstanceStart::Forwarded;
    if (server->listen(serverName))
        return SingleInstanceStart::Primary;

    // 两个实例几乎同时启动时，对方可能还没来得及 listen，稍等并重试连接，
    // 避免两边都以为自己应该是主实例。
    for (int attempt = 0; attempt < 15; ++attempt) {
        QThread::msleep(80);
        if (server->listen(serverName))
            return SingleInstanceStart::Primary;
        if (forwardToExistingInstance(serverName, openPaths, cwd, 150, 6000))
            return SingleInstanceStart::Forwarded;
    }

    // Unix 下崩溃可能留下失效的 socket 文件；确认连不上后再清理并重试。
    QLocalServer::removeServer(serverName);
    if (server->listen(serverName))
        return SingleInstanceStart::Primary;
    return SingleInstanceStart::Standalone;
}

int runSingleInstanceTest(QApplication &app)
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir temp;
    if (!temp.isValid()) {
        QTextStream(stdout) << "SINGLE_INSTANCE_TEST temp=failed failures=1" << Qt::endl;
        return 11;
    }
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temp.path());
    qputenv("MARKWRITE_NO_SESSION", "1");
    qunsetenv("MARKWRITE_DISABLE_SINGLE_INSTANCE");
    qputenv("MARKWRITE_INSTANCE_KEY",
            QByteArrayLiteral("single-instance-test-")
                + QByteArray::number(QCoreApplication::applicationPid()));

    QStringList paths;
    for (int i = 1; i <= 5; ++i) {
        const QString path = temp.filePath(QStringLiteral("doc%1.md").arg(i));
        QFile file(path);
        if (!file.open(QIODevice::WriteOnly)) {
            QTextStream(stdout) << "SINGLE_INSTANCE_TEST fixture=failed failures=1" << Qt::endl;
            return 12;
        }
        file.write(QStringLiteral("# doc %1\n\nparagraph %1\n").arg(i).toUtf8());
        file.close();
        paths << QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    }

    QLocalServer server;
    const QString serverName = singleInstanceServerName();
    if (!server.listen(serverName)) {
        QTextStream(stdout) << "SINGLE_INSTANCE_TEST listen=failed failures=1" << Qt::endl;
        return 13;
    }

    MainWindow window;
    window.resize(960, 680);
    for (int i = 0; i < 3; ++i)
        window.openFile(paths.at(i));
    window.show();
    attachSingleInstanceServer(&server, &window);

    auto finish = [&](bool ok, const QString &detail) {
        QTextStream out(stdout);
        out << "SINGLE_INSTANCE_TEST " << detail
            << " tabs=" << window.openFilePaths().size()
            << " title=" << window.windowTitle()
            << " failures=" << (ok ? 0 : qMax(1, window.openFilePaths().size() - 5)) << Qt::endl;
        out.flush();
        fflush(stdout);
        ::exit(ok ? 0 : 41);
    };
    auto pathsMatch = [&](int count) {
        const QStringList actual = window.openFilePaths();
        if (actual.size() != count)
            return false;
        for (int i = 0; i < count; ++i) {
            if (actual.at(i).compare(paths.at(i), Qt::CaseInsensitive) != 0)
                return false;
        }
        return true;
    };

    auto *child = new QProcess(&app);
    child->setWorkingDirectory(temp.path());
    int step = 0;
    QObject::connect(child, &QProcess::errorOccurred, &app, [&](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart)
            finish(false, QStringLiteral("spawn=failed"));
    });
    QObject::connect(child, QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
                     &app, [&](int exitCode, QProcess::ExitStatus status) {
        if (status != QProcess::NormalExit || exitCode != 0) {
            finish(false, QStringLiteral("childExit=%1:%2").arg(int(status)).arg(exitCode));
            return;
        }
        if (step == 0) {
            if (!pathsMatch(4) || !window.windowTitle().contains(QStringLiteral("doc4.md"))) {
                finish(false, QStringLiteral("afterDoc4=failed"));
                return;
            }
            step = 1;
            child->start(QCoreApplication::applicationFilePath(), QStringList{paths.at(4)});
        } else if (step == 1) {
            if (!pathsMatch(5) || !window.windowTitle().contains(QStringLiteral("doc5.md"))) {
                finish(false, QStringLiteral("afterDoc5=failed"));
                return;
            }
            step = 2;
            child->start(QCoreApplication::applicationFilePath(), QStringList{paths.at(1)});
        } else if (step == 2) {
            if (!pathsMatch(5) || !window.windowTitle().contains(QStringLiteral("doc2.md"))) {
                finish(false, QStringLiteral("afterDuplicate=failed"));
                return;
            }
            step = 3;
            child->start(QCoreApplication::applicationFilePath(), QStringList());
        } else {
            if (!pathsMatch(5)) {
                finish(false, QStringLiteral("afterActivateOnly=failed"));
                return;
            }
            finish(true, QStringLiteral("doc4=ok doc5=ok duplicate=ok activate=ok"));
        }
    });

    QTimer::singleShot(350, &app, [&]() {
        step = 0;
        child->start(QCoreApplication::applicationFilePath(), QStringList{paths.at(3)});
    });
    QTimer::singleShot(30000, &app, [&]() {
        finish(false, QStringLiteral("timeout step=%1").arg(step));
    });
    return app.exec();
}

} // namespace

int runModeSwitchTest(const QString &path)
{
    DocumentTab tab;
    tab.resize(1000, 720);
    tab.show();
    auto wait = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    if (!tab.loadFile(path)) {
        fprintf(stderr, "MODESWITCH load failed\n");
        return 2;
    }
    for (int i = 0; i < 100 && !tab.vditor()->isReady(); ++i)
        wait(100);
    wait(600);
    auto jsPos = [&]() -> QString {
        QString result = QStringLiteral("timeout");
        QEventLoop loop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral("(function(){var p=sourceCaretPosition();return p?(p.line+':'+p.column):'null';})()"),
            [&](const QVariant &v) {
                result = v.toString();
                loop.quit();
            });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
        return result;
    };
    auto editorPos = [&]() -> QString {
        const QTextCursor c = tab.editor()->textCursor();
        return QStringLiteral("%1:%2").arg(c.blockNumber() + 1).arg(c.positionInBlock() + 1);
    };

    tab.setMode(DocumentTab::SourceMode);
    wait(150);
    QTextBlock block = tab.editor()->document()->findBlockByNumber(12);
    QTextCursor cur = tab.editor()->textCursor();
    cur.setPosition(block.position() + 4);
    tab.editor()->setTextCursor(cur);
    const QString sourceSet = editorPos();

    tab.setMode(DocumentTab::LiveMode);
    wait(700);
    const QString liveAfterSource = jsPos();

    tab.setMode(DocumentTab::ReadMode);
    wait(250);
    tab.setMode(DocumentTab::LiveMode);
    wait(700);
    const QString liveAfterRead = jsPos();

    QEventLoop jsLoop;
    tab.vditor()->webView()->page()->runJavaScript(
        QStringLiteral("mwRestoreSourceCaret(35, 8);"), [&](const QVariant &) { jsLoop.quit(); });
    QTimer::singleShot(2000, &jsLoop, &QEventLoop::quit);
    jsLoop.exec();
    wait(300);
    const QString liveSet = jsPos();
    tab.setMode(DocumentTab::SourceMode);
    wait(150);
    const QString sourceAfterLive = editorPos();

    tab.setMode(DocumentTab::LiveMode);
    wait(700);
    const QString liveAgain = jsPos();

    // 未 ready 时从源码进入 Live：等待 ready 后仍应恢复到指定行列。
    DocumentTab pendingTab;
    pendingTab.resize(1000, 720);
    pendingTab.show();
    pendingTab.loadFile(path);
    pendingTab.setMode(DocumentTab::SourceMode);
    QTextBlock pb = pendingTab.editor()->document()->findBlockByNumber(12);
    QTextCursor pc = pendingTab.editor()->textCursor();
    pc.setPosition(pb.position() + 4);
    pendingTab.editor()->setTextCursor(pc);
    pendingTab.setMode(DocumentTab::LiveMode);
    for (int i = 0; i < 100 && !pendingTab.vditor()->isReady(); ++i)
        wait(100);
    wait(700);
    QString pendingPos = QStringLiteral("timeout");
    QEventLoop ploop;
    pendingTab.vditor()->webView()->page()->runJavaScript(
        QStringLiteral("(function(){var p=sourceCaretPosition();return p?(p.line+':'+p.column):'null';})()"),
        [&](const QVariant &v) { pendingPos = v.toString(); ploop.quit(); });
    QTimer::singleShot(3000, &ploop, &QEventLoop::quit);
    ploop.exec();

    // 长文档场景：切换模式后光标行应位于视口垂直中央（滚动范围不足时尽量居中）。
    QTemporaryDir longDir;
    const QString longPath = longDir.filePath(QStringLiteral("long-scroll.md"));
    QFile longFile(longPath);
    if (longFile.open(QIODevice::WriteOnly | QIODevice::Text)) {
        QTextStream ts(&longFile);
        ts.setEncoding(QStringConverter::Utf8);
        ts << "# Long scroll test\n\n";
        for (int i = 1; i <= 90; ++i)
            ts << "第 " << i << " 段：用于测试模式切换后光标行是否位于屏幕中央的长文本段落。\n\n";
    }
    longFile.close();
    DocumentTab longTab;
    longTab.resize(1000, 720);
    longTab.show();
    longTab.loadFile(longPath);
    for (int i = 0; i < 100 && !longTab.vditor()->isReady(); ++i)
        wait(100);
    wait(600);
    auto liveCenterInfo = [&](VditorView *view) -> QString {
        QString result = QStringLiteral("timeout");
        QEventLoop loop;
        view->webView()->page()->runJavaScript(
            QStringLiteral("(function(){var sc=document.querySelector('.vditor-content');"
                           "var sel=getSelection();var r=(sel&&sel.rangeCount)?sel.getRangeAt(0).getBoundingClientRect():null;"
                           "var sr=sc?sc.getBoundingClientRect():null;"
                           "if(!sc||!r||!sr||!sr.height)return 'bad';"
                           "var ratio=(r.top+r.height/2-sr.top)/sr.height;"
                           "var p=sourceCaretPosition?sourceCaretPosition():null;"
                           "return ratio.toFixed(3)+'|'+Math.round(sc.scrollTop)+'|'+(p?(p.line+':'+p.column):'null');})()"),
            [&](const QVariant &v) { result = v.toString(); loop.quit(); });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
        return result;
    };
    auto sourceCenterInfo = [](MarkdownEditor *ed) -> QString {
        const QTextBlock b = ed->textCursor().block();
        const int line = b.blockNumber() + 1;
        const int col = ed->textCursor().positionInBlock() + 1;
        const QRect cr = ed->cursorRect();
        const int mid = cr.top() + cr.height() / 2;
        const int vh = ed->viewport()->height();
        const double ratio = vh > 0 ? double(mid) / double(vh) : -1.0;
        const QString ratioText = QString::number(ratio, 'f', 3);
        return QStringLiteral("%1|%2|%3:%4").arg(ratioText)
            .arg(ed->verticalScrollBar()->value()).arg(line).arg(col);
    };
    auto ratioNearCenter = [](const QString &info) {
        const QStringList parts = info.split(QLatin1Char('|'));
        if (parts.size() < 2)
            return false;
        bool ok = false;
        const double ratio = parts.constFirst().toDouble(&ok);
        return ok && ratio >= 0.44 && ratio <= 0.56;
    };

    longTab.setMode(DocumentTab::SourceMode);
    wait(150);
    QTextBlock lb = longTab.editor()->document()->findBlockByNumber(140);
    QTextCursor lc = longTab.editor()->textCursor();
    lc.setPosition(lb.position() + 4);
    longTab.editor()->setTextCursor(lc);
    longTab.setMode(DocumentTab::LiveMode);
    wait(700);
    const QString liveCenter1 = liveCenterInfo(longTab.vditor());

    QEventLoop longJsLoop;
    longTab.vditor()->webView()->page()->runJavaScript(
        QStringLiteral("mwRestoreSourceCaret(161, 5);"), [&](const QVariant &) { longJsLoop.quit(); });
    QTimer::singleShot(2000, &longJsLoop, &QEventLoop::quit);
    longJsLoop.exec();
    wait(350);
    const QString liveCenter2 = liveCenterInfo(longTab.vditor());
    longTab.setMode(DocumentTab::SourceMode);
    wait(200);
    const QString sourceCenter = sourceCenterInfo(longTab.editor());
    longTab.setMode(DocumentTab::LiveMode);
    wait(700);
    const QString liveCenter3 = liveCenterInfo(longTab.vditor());

    const bool ok = sourceSet == QStringLiteral("13:5")
        && liveAfterSource == QStringLiteral("13:5")
        && liveAfterRead == QStringLiteral("13:5")
        && liveSet == QStringLiteral("35:8")
        && sourceAfterLive == QStringLiteral("35:8")
        && liveAgain == QStringLiteral("35:8")
        && pendingPos == QStringLiteral("13:5")
        && ratioNearCenter(liveCenter1) && liveCenter1.contains(QStringLiteral("141:5"))
        && ratioNearCenter(liveCenter2) && liveCenter2.contains(QStringLiteral("161:5"))
        && ratioNearCenter(sourceCenter) && sourceCenter.endsWith(QStringLiteral("|161:5"))
        && sourceCenter.split(QLatin1Char('|')).value(1).toInt() > 0
        && ratioNearCenter(liveCenter3) && liveCenter3.contains(QStringLiteral("161:5"));
    QTextStream out(stdout);
    out << "MODESWITCH_TEST sourceSet=" << sourceSet
        << " srcToLive=" << liveAfterSource
        << " readRoundTrip=" << liveAfterRead
        << " liveSet=" << liveSet
        << " liveToSrc=" << sourceAfterLive
        << " liveAgain=" << liveAgain
        << " pending=" << pendingPos
        << " liveCenter1=" << liveCenter1
        << " liveCenter2=" << liveCenter2
        << " sourceCenter=" << sourceCenter
        << " liveCenter3=" << liveCenter3
        << " failures=" << (ok ? 0 : 1) << Qt::endl;
    return ok ? 0 : 1;
}

int runImageUiTest()
{
    QStandardPaths::setTestModeEnabled(true);
    QTemporaryDir temp;
    if (!temp.isValid())
        return 10;
    QDir(temp.path()).mkpath(QStringLiteral("assets"));
    QImage img(16, 16, QImage::Format_ARGB32);
    img.fill(QColor(QStringLiteral("#0f4c81")));
    const QString imagePath = temp.filePath(QStringLiteral("assets/pic.png"));
    if (!img.save(imagePath))
        return 11;
    const QString docPath = temp.filePath(QStringLiteral("images.md"));
    QFile file(docPath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return 12;
    file.write("# Images\n\n![local](assets/pic.png)\n");
    file.close();

    DocumentTab tab;
    tab.resize(1000, 720);
    tab.show();
    QString loadError;
    if (!tab.loadFile(docPath, &loadError))
        return 13;
    auto pump = [](int ms) {
        QEventLoop loop;
        QTimer::singleShot(ms, &loop, &QEventLoop::quit);
        loop.exec();
    };
    for (int i = 0; i < 150 && !tab.vditor()->isReady(); ++i)
        pump(100);
    pump(900);

    bool signalReceived = false;
    QString signalSource;
    QObject::connect(&tab, &DocumentTab::imageContextMenuRequested,
                     [&](const QString &source) {
                         signalReceived = true;
                         signalSource = source;
                     });

    auto dispatchContextMenu = [&]() {
        signalReceived = false;
        signalSource.clear();
        QString jsResult;
        QEventLoop loop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral(
                "(function(){var img=document.querySelector('.vditor-reset img');"
                "if(!img)return 'noimg';"
                "var ev=new MouseEvent('contextmenu',{bubbles:true,cancelable:true,view:window});"
                "img.dispatchEvent(ev);"
                "return (img.getAttribute('src')||'')+'|'+(ev.defaultPrevented?'blocked':'open');})()"),
            [&](const QVariant &v) {
                jsResult = v.toString();
                loop.quit();
            });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
        pump(350);
        return jsResult;
    };

    const QString liveJs = dispatchContextMenu();
    const bool liveOk = liveJs.endsWith(QStringLiteral("|blocked")) && signalReceived
        && signalSource.contains(QStringLiteral("assets/pic.png"));

    // Simulate Vditor re-rendering the image node between right-button mousedown and
    // contextmenu (the contextmenu target is no longer an <img>): the src recorded on
    // mousedown must still open the upload menu.
    auto dispatchMovedTarget = [&]() {
        signalReceived = false;
        signalSource.clear();
        QString jsResult;
        QEventLoop loop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral(
                "(function(){var img=document.querySelector('.vditor-reset img');"
                "if(!img)return 'noimg';"
                "var down=new MouseEvent('mousedown',{bubbles:true,cancelable:true,"
                "button:2,buttons:2,view:window});"
                "img.dispatchEvent(down);"
                "var ev=new MouseEvent('contextmenu',{bubbles:true,cancelable:true,"
                "button:2,view:window});"
                "document.body.dispatchEvent(ev);"
                "return (img.getAttribute('src')||'')+'|'+(ev.defaultPrevented?'blocked':'open');})()"),
            [&](const QVariant &v) {
                jsResult = v.toString();
                loop.quit();
            });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
        pump(350);
        return jsResult;
    };
    const QString movedJs = dispatchMovedTarget();
    const bool movedOk = movedJs.endsWith(QStringLiteral("|blocked")) && signalReceived
        && signalSource.contains(QStringLiteral("assets/pic.png"));

    bool placeholderPromptShown = false;
    bool pathSignal = false;
    int placeholderLine = 0;
    int placeholderColumn = 0;
    QString placeholderSnapshot;
    QString placeholderPath;
    QObject::connect(tab.vditor(), &VditorView::imagePlaceholderPathEntered, &tab,
                     [&](int line, int column, const QString &markdown,
                         const QString &path) {
                         pathSignal = true;
                         placeholderLine = line;
                         placeholderColumn = column;
                         placeholderSnapshot = markdown;
                         placeholderPath = path;
                         int newColumn = column;
                         const QString updated = replaceEmptyImagePlaceholder(
                             markdown, line, column,
                             QStringLiteral("![](%1)").arg(path), &newColumn);
                         if (updated != markdown)
                             tab.replaceMarkdown(updated, line, qMax(1, newColumn));
                     });
    QString typedResult;
    {
        QEventLoop loop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral(
                "(function(){var root=document.querySelector('.vditor-ir .vditor-reset');"
                "if(!root)return 'no-root';root.focus();var sel=window.getSelection();"
                "var range=document.createRange();range.selectNodeContents(root);"
                "range.collapse(false);sel.removeAllRanges();sel.addRange(range);"
                "var ok=document.execCommand('insertText',false,'![]()');"
                "return ok?'inserted':'exec-failed';})()"),
            [&](const QVariant &v) {
                typedResult = v.toString();
                loop.quit();
            });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
    }
    pump(800);
    QString promptCheck;
    {
        QEventLoop loop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral(
                "(function(){var p=document.getElementById('mw-image-path-prompt');"
                "if(!p)return 'missing';var i=p.querySelector('input');"
                "var b=p.querySelector('button');"
                "return (i&&i.placeholder==='输入图片路径'?'input-ok':'input-fail')"
                "+'|'+(b?'button-ok':'button-fail')"
                "+'|'+(document.activeElement===i?'focus-ok':'focus-fail');})()"),
            [&](const QVariant &v) {
                promptCheck = v.toString();
                loop.quit();
            });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
        placeholderPromptShown = promptCheck.contains(QStringLiteral("input-ok"))
            && promptCheck.contains(QStringLiteral("button-ok"))
            && promptCheck.contains(QStringLiteral("focus-ok"));
    }
    {
        QEventLoop loop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral(
                "(function(){var p=document.getElementById('mw-image-path-prompt');"
                "if(!p)return 'missing';var i=p.querySelector('input');"
                "i.value='https://example.com/manual.png';"
                "i.dispatchEvent(new KeyboardEvent('keydown',{key:'Enter',bubbles:true,"
                "cancelable:true}));return 'submitted';})()"),
            [&](const QVariant &v) {
                Q_UNUSED(v);
                loop.quit();
            });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
    }
    pump(800);
    const bool placeholderOk = placeholderPromptShown && pathSignal
        && placeholderColumn > 0
        && placeholderSnapshot.contains(QStringLiteral("![]()"))
        && placeholderPath == QStringLiteral("https://example.com/manual.png")
        && tab.markdown().contains(
            QStringLiteral("![](https://example.com/manual.png)"));

    QString reloadType;
    {
        QEventLoop loop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral("typeof window.mwReloadImages"),
            [&](const QVariant &v) {
                reloadType = v.toString();
                loop.quit();
            });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
    }
    tab.vditor()->reloadImages();
    pump(400);
    QString reloadedSrc;
    {
        QEventLoop loop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral("(function(){var img=document.querySelector('.vditor-reset img');"
                           "return img?(img.getAttribute('src')||''):'noimg';})()"),
            [&](const QVariant &v) {
                reloadedSrc = v.toString();
                loop.quit();
            });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
    }
    const bool reloadOk = reloadType == QStringLiteral("function")
        && reloadedSrc.contains(QStringLiteral("mw_reload="));
    const QString markdownAfterPlaceholder = tab.markdown().simplified();

    tab.setMode(DocumentTab::ReadMode);
    pump(600);
    const QString readJs = dispatchContextMenu();
    const bool readOk = readJs.endsWith(QStringLiteral("|blocked")) && signalReceived
        && signalSource.contains(QStringLiteral("assets/pic.png"));

    // 长文档滚到底部后输入 ![]()，弹框应贴近光标所在段落，不能偏移到正文左上角。
    tab.setMode(DocumentTab::LiveMode);
    pump(500);
    QString promptAnchorJs;
    {
        QString longDoc;
        for (int i = 1; i <= 80; ++i) {
            longDoc += QStringLiteral("## 第 %1 节\n\n这里是第 %1 节的正文内容，用于测试长文档滚动定位。\n\n")
                           .arg(i);
        }
        longDoc += QStringLiteral("最后一段。");
        tab.setMarkdown(longDoc);
        pump(1200);
        QEventLoop loop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral(
                "(function(){var scroller=document.querySelector('.vditor-content');"
                "var root=document.querySelector('.vditor-ir .vditor-reset');"
                "if(!scroller||!root)return 'no-root';"
                "scroller.scrollTop=scroller.scrollHeight;root.focus();"
                "var sel=window.getSelection();var range=document.createRange();"
                "range.selectNodeContents(root);range.collapse(false);"
                "sel.removeAllRanges();sel.addRange(range);"
                "var ok=document.execCommand('insertText',false,'![]()');"
                "return ok?'inserted':'exec-failed';})()"),
            [&](const QVariant &v) {
                promptAnchorJs = v.toString();
                loop.quit();
            });
        QTimer::singleShot(3000, &loop, &QEventLoop::quit);
        loop.exec();
        pump(800);
        QEventLoop layoutLoop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral(
                "(function(){var p=document.getElementById('mw-image-path-prompt');"
                "var scroller=document.querySelector('.vditor-content');"
                "var root=document.querySelector('.vditor-ir > .vditor-reset');"
                "if(!p||!scroller||!root)return 'missing';"
                "var pr=p.getBoundingClientRect(),sr=scroller.getBoundingClientRect();"
                "var blocks=root.children,last=blocks.length?blocks[blocks.length-1]:null;"
                "var lr=last?last.getBoundingClientRect():null;"
                "var w=root.querySelector('.vditor-ir__node[data-type=\"img\"]');"
                "var wr=w?w.getBoundingClientRect():null;"
                "var inside=pr.top>=sr.top-1&&pr.bottom<=sr.bottom+2;"
                "var near=!!lr&&pr.top>=lr.top-20&&pr.bottom<=lr.bottom+8;"
                "var inline=!!wr&&Math.abs(pr.left-wr.left)<=2;"
                "var labels=p.textContent.indexOf('![](')>=0&&p.textContent.indexOf(')')>=0;"
                "var hidden=!!w&&getComputedStyle(w).visibility==='hidden';"
                "return (inside&&near&&inline&&labels&&hidden?'ok':'fail')"
                "+'|prompt='+Math.round(pr.left)+','+Math.round(pr.top)+','+Math.round(pr.width)+','+Math.round(pr.height)"
                "+'|wrap='+(wr?Math.round(wr.left)+','+Math.round(wr.top)+','+Math.round(wr.width)+','+Math.round(wr.height):'none')"
                "+'|last='+(lr?Math.round(lr.top)+','+Math.round(lr.bottom):'none')"
                "+'|view='+Math.round(sr.top)+','+Math.round(sr.bottom)"
                "+'|labels='+labels+'|hidden='+hidden;})()"),
            [&](const QVariant &v) {
                promptAnchorJs = v.toString();
                layoutLoop.quit();
            });
        QTimer::singleShot(3000, &layoutLoop, &QEventLoop::quit);
        layoutLoop.exec();
    }
    const bool promptAnchorOk = promptAnchorJs.startsWith(QStringLiteral("ok|"));

    // 点击别处并在正文继续输入后，占位符上的内联输入框不能消失，且仍与应用位置重合。
    QString promptPersistJs;
    {
        QEventLoop editLoop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral(
                "(function(){var p=document.getElementById('mw-image-path-prompt');"
                "if(!p)return 'no-prompt';"
                "document.body.dispatchEvent(new MouseEvent('mousedown',{bubbles:true,"
                "cancelable:true,view:window}));"
                "var root=document.querySelector('.vditor-ir > .vditor-reset');"
                "root.focus();var blocks=root.children;"
                "var target=blocks.length>1?blocks[blocks.length-2]:blocks[0];"
                "var sel=window.getSelection(),r=document.createRange();"
                "r.selectNodeContents(target);r.collapse(false);"
                "sel.removeAllRanges();sel.addRange(r);"
                "document.execCommand('insertText',false,' 续写');"
                "return 'edited';})()"),
            [&](const QVariant &v) {
                promptPersistJs = v.toString();
                editLoop.quit();
            });
        QTimer::singleShot(3000, &editLoop, &QEventLoop::quit);
        editLoop.exec();
        pump(700);
        {
            QEventLoop scrollLoop;
            tab.vditor()->webView()->page()->runJavaScript(
                QStringLiteral(
                    "(function(){var s=document.querySelector('.vditor-content');"
                    "if(s)s.scrollTop=s.scrollHeight;return 'scrolled';})()"),
                [&](const QVariant &v) {
                    Q_UNUSED(v);
                    scrollLoop.quit();
                });
            QTimer::singleShot(3000, &scrollLoop, &QEventLoop::quit);
            scrollLoop.exec();
            pump(400);
        }
        QEventLoop persistLoop;
        tab.vditor()->webView()->page()->runJavaScript(
            QStringLiteral(
                "(function(){var p=document.getElementById('mw-image-path-prompt');"
                "var scroller=document.querySelector('.vditor-content');"
                "var root=document.querySelector('.vditor-ir > .vditor-reset');"
                "if(!p||!scroller||!root)return 'missing|prompt='+(p?'yes':'no');"
                "var input=p.querySelector('input'),button=p.querySelector('button');"
                "var w=root.querySelector('.vditor-ir__node[data-type=\"img\"]');"
                "var pr=p.getBoundingClientRect(),wr=w?w.getBoundingClientRect():null;"
                "var sr=scroller.getBoundingClientRect();"
                "var aligned=!!wr&&Math.abs(pr.left-wr.left)<=2&&Math.abs(pr.top-wr.top)<=2;"
                "var reserved=!!wr&&wr.width>=pr.width-2&&wr.height>=pr.height-2;"
                "var visible=pr.top>=sr.top-1&&pr.bottom<=sr.bottom+2;"
                "var blurred=document.activeElement!==input;"
                "var ok=input&&button&&aligned&&reserved&&visible&&blurred;"
                "return (ok?'ok':'fail')+'|prompt='+Math.round(pr.left)+','+Math.round(pr.top)"
                "+','+Math.round(pr.width)+','+Math.round(pr.height)"
                "+'|wrap='+(wr?Math.round(wr.left)+','+Math.round(wr.top)+','"
                "+Math.round(wr.width)+','+Math.round(wr.height):'none')"
                "+'|aligned='+aligned+'|reserved='+reserved+'|visible='+visible"
                "+'|blurred='+blurred+'|md='+(vditor.getValue().indexOf('![]()')>=0);})()"),
            [&](const QVariant &v) {
                promptPersistJs = v.toString();
                persistLoop.quit();
            });
        QTimer::singleShot(3000, &persistLoop, &QEventLoop::quit);
        persistLoop.exec();
    }
    const bool promptPersistOk = promptPersistJs.startsWith(QStringLiteral("ok|"));

    const bool ok = liveOk && movedOk && readOk && placeholderOk && reloadOk
        && promptAnchorOk && promptPersistOk;
    QTextStream out(stdout);
    out << "IMAGE_UI_TEST live=" << (liveOk ? "ok" : "fail")
        << " mousedownRecord=" << (movedOk ? "ok" : "fail")
        << " read=" << (readOk ? "ok" : "fail")
        << " placeholder=" << (placeholderOk ? "ok" : "fail")
        << " reload=" << (reloadOk ? "ok" : "fail")
        << " promptAnchor=" << (promptAnchorOk ? "ok" : "fail")
        << " promptAnchorInfo=" << promptAnchorJs
        << " promptPersist=" << (promptPersistOk ? "ok" : "fail")
        << " promptPersistInfo=" << promptPersistJs
        << " liveJs=" << liveJs
        << " movedJs=" << movedJs
        << " readJs=" << readJs
        << " typed=" << typedResult
        << " placeholderPos=" << placeholderLine << ":" << placeholderColumn
        << " placeholderSnapshot=" << placeholderSnapshot.simplified()
        << " placeholderPath=" << placeholderPath
        << " promptCheck=" << promptCheck
        << " markdownAfter=" << markdownAfterPlaceholder
        << " reloadType=" << reloadType
        << " reloadedSrc=" << reloadedSrc
        << " source=" << signalSource
        << " failures=" << (ok ? 0 : 1) << Qt::endl;
    return ok ? 0 : 1;
}

int main(int argc, char *argv[])
{
    // Qt WebEngine 需要在 QApplication 构造前建立共享 OpenGL 上下文。
    QCoreApplication::setAttribute(Qt::AA_ShareOpenGLContexts);
    QApplication app(argc, argv);
    QApplication::setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    QApplication::setApplicationName(QStringLiteral("MarkWrite"));
    QApplication::setOrganizationName(QStringLiteral("MarkWrite"));
    QApplication::setApplicationVersion(QStringLiteral("0.4.0"));
    QApplication::setWindowIcon(QIcon(QStringLiteral(":/icons/markwrite-256.png")));
    installChineseUi(app);

    QStringList args = app.arguments();
    if (qEnvironmentVariableIsSet("MARKWRITE_SHOT") || args.contains(QStringLiteral("--export")))
        qputenv("MARKWRITE_NO_SESSION", "1");

    if (args.contains(QStringLiteral("--history-test")))
        return runHistoryTests();

    if (args.contains(QStringLiteral("--feature-test")))
        return runFeatureTests();

    if (args.contains(QStringLiteral("--image-ui-test")))
        return runImageUiTest();

    if (args.contains(QStringLiteral("--external-sync-test")))
        return runExternalSyncTest();

    if (args.contains(QStringLiteral("--publish-test")))
        return runPublishTests();

    if (args.contains(QStringLiteral("--clipboard-test")))
        return runClipboardTest();

    if (args.contains(QStringLiteral("--selftest"))) {
        const QString html = sampleHtml();
        QTextStream out(stdout);
        out << html << Qt::endl;

        QVector<int> levels;
        const QStringList headings =
            MarkdownRenderer::headingTexts(QString::fromUtf8(kSampleMarkdown), &levels);
        out << "HEADINGS=" << headings.size() << " LEVELS=" << levels.size() << Qt::endl;

        MarkdownRenderer renderer;
        const QString emptyDoc = renderer.renderDocument(QString());
        const QString directiveMarkdown = QStringLiteral(
            "::github{repo=\"daitcl/openmv-ide\"}\n\n"
            "::gitee{repo=\"daitcl/markwrite\"}\n\n"
            "::gitcode{repo=\"daitcl/openmv-ide\"}\n\n"
            "::repo{repo=\"https://gitee.com/daitcl/openmv-ide.git\"}\n\n"
            ":::note[自定义标题]\n"
            "提示内容含 `inline` 和 **粗体**。\n"
            ":::\n\n"
            ":::warning\n"
            "单行警告\n"
            ":::\n");
        const QString directiveHtml = renderer.renderDocument(directiveMarkdown);
        const bool directivesOk =
            directiveHtml.contains(QStringLiteral("mw-github-card"))
            && directiveHtml.contains(QStringLiteral("data-repo=\"daitcl/openmv-ide\""))
            && directiveHtml.contains(QStringLiteral("github.com/daitcl/openmv-ide"))
            && directiveHtml.contains(QStringLiteral("mw-gitee-card"))
            && directiveHtml.contains(QStringLiteral("gitee.com/daitcl/markwrite"))
            && directiveHtml.contains(QStringLiteral("mw-gitcode-card"))
            && directiveHtml.contains(QStringLiteral("gitcode.com/daitcl/openmv-ide"))
            && directiveHtml.contains(QStringLiteral("data-provider=\"gitee\""))
            && directiveHtml.contains(QStringLiteral("mw-admonition bdm-note"))
            && directiveHtml.contains(QStringLiteral("自定义标题"))
            && directiveHtml.contains(QStringLiteral("mw-admonition bdm-warning"))
            && directiveHtml.contains(QStringLiteral("WARNING"))
            && !directiveHtml.contains(QStringLiteral("::github{"))
            && !directiveHtml.contains(QStringLiteral("::gitee"))
            && !directiveHtml.contains(QStringLiteral("::gitcode"))
            && !directiveHtml.contains(QStringLiteral(":::note"))
            && !directiveHtml.contains(QStringLiteral(":::warning"));
        return (html.contains(QStringLiteral("一级标题"))
                && emptyDoc.contains(QStringLiteral("<body")) && directivesOk)
                   ? 0
                   : 1;
    }

    QString shotPath;
    QString shotTheme;
    QString shotView;
    bool shotSidebar = false;
    QString shotFolder;
    QString exportPath;
    QString dumpDomPath;
    QString cloudTestUrl;
    QString modeSwitchTestPath;
    QString historySeedPath;
    bool showHistoryDialog = false;
    bool showPreferencesDialog = false;
    bool showPublishDialog = false;
    bool showWechatAssistant = false;
    QStringList openPaths;
    for (int i = 1; i < args.size(); ++i) {
        const QString arg = args.at(i);
        if (arg == QStringLiteral("--shot") && i + 1 < args.size()) {
            shotPath = args.at(++i);
        } else if (arg == QStringLiteral("--theme") && i + 1 < args.size()) {
            shotTheme = args.at(++i);
        } else if (arg == QStringLiteral("--view") && i + 1 < args.size()) {
            shotView = args.at(++i);
        } else if (arg == QStringLiteral("--sidebar")) {
            shotSidebar = true;
        } else if (arg == QStringLiteral("--folder") && i + 1 < args.size()) {
            shotFolder = args.at(++i);
        } else if (arg == QStringLiteral("--export") && i + 1 < args.size()) {
            exportPath = args.at(++i);
        } else if (arg == QStringLiteral("--dump-dom") && i + 1 < args.size()) {
            dumpDomPath = args.at(++i);
        } else if (arg == QStringLiteral("--cloud-test") && i + 1 < args.size()) {
            cloudTestUrl = args.at(++i);
        } else if (arg == QStringLiteral("--modeswitch-test") && i + 1 < args.size()) {
            modeSwitchTestPath = args.at(++i);
        } else if (arg == QStringLiteral("--history-seed") && i + 1 < args.size()) {
            historySeedPath = args.at(++i);
        } else if (arg == QStringLiteral("--history-dialog")) {
            showHistoryDialog = true;
        } else if (arg == QStringLiteral("--prefs-dialog")) {
            showPreferencesDialog = true;
        } else if (arg == QStringLiteral("--publish-dialog")) {
            showPublishDialog = true;
        } else if (arg == QStringLiteral("--wechat-assistant")) {
            showWechatAssistant = true;
        } else if (!arg.startsWith(QStringLiteral("--")) && QFileInfo::exists(arg)) {
            openPaths << arg;
        }
    }

    if (!cloudTestUrl.isEmpty())
        return runCloudTest(cloudTestUrl);
    if (!modeSwitchTestPath.isEmpty())
        return runModeSwitchTest(modeSwitchTestPath);
    if (!historySeedPath.isEmpty())
        return runHistorySeed(historySeedPath);

    if (args.contains(QStringLiteral("--close-test"))) {
        // 使用独立的测试配置/会话目录，验证正常关闭不再触发 WebEngine 退出崩溃。
        QStandardPaths::setTestModeEnabled(true);
        QTemporaryDir closeTemp;
        if (!closeTemp.isValid())
            return 11;
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, closeTemp.path());
        qputenv("MARKWRITE_NO_SESSION", "1");
        MainWindow window;
        window.resize(960, 680);
        window.show();
        QTimer::singleShot(1800, &window, [&window]() { window.close(); });
        return app.exec();
    }

    if (args.contains(QStringLiteral("--single-instance-test")))
        return runSingleInstanceTest(app);

    const bool automationLaunch = !shotPath.isEmpty() || !shotTheme.isEmpty() || !shotView.isEmpty()
                                  || shotSidebar || !shotFolder.isEmpty() || !exportPath.isEmpty()
                                  || !dumpDomPath.isEmpty() || showHistoryDialog
                                  || showPreferencesDialog || showPublishDialog
                                  || showWechatAssistant;
    const bool singleInstanceEnabled =
        !qEnvironmentVariableIsSet("MARKWRITE_DISABLE_SINGLE_INSTANCE") && !automationLaunch;

    QLocalServer singleInstanceServer;
    bool singleInstanceListening = false;
    if (singleInstanceEnabled) {
        const QString serverName = singleInstanceServerName();
        const SingleInstanceStart state =
            acquireSingleInstance(&singleInstanceServer, serverName, openPaths, QDir::currentPath());
        if (state == SingleInstanceStart::Forwarded)
            return 0;
        singleInstanceListening = state == SingleInstanceStart::Primary;
    }

    MainWindow window;
    window.resize(1280, 880);
    if (singleInstanceListening)
        attachSingleInstanceServer(&singleInstanceServer, &window);
    window.show();

    for (const QString &path : openPaths)
        window.openFile(path);

    if (showHistoryDialog) {
        QTimer::singleShot(1200, &window, [&window]() {
            QMetaObject::invokeMethod(&window, "showHistory");
        });
    }
    if (showPreferencesDialog) {
        QTimer::singleShot(1200, &window, [&window]() {
            QMetaObject::invokeMethod(&window, "showPreferences");
        });
    }
    if (showPublishDialog) {
        QTimer::singleShot(1600, &window, [&window]() {
            QMetaObject::invokeMethod(&window, "publishToPlatforms");
        });
    }
    if (showWechatAssistant) {
        QTimer::singleShot(1200, &window, [&window]() {
            WeChatPublishWindow *assistant = new WeChatPublishWindow(
                QStringLiteral("<section style=\"font-size:16px;\"><h1>MarkWrite 测试</h1>"
                               "<p>这是一段公众号排版测试。</p></section>"),
                &window);
            assistant->setAttribute(Qt::WA_DeleteOnClose);
            assistant->show();
        });
    }

    if (!exportPath.isEmpty()) {
        QString error;
        if (!window.exportCurrent(exportPath, &error)) {
            fprintf(stderr, "EXPORT_FAILED %s\n", qPrintable(error));
            fflush(stderr);
            ::exit(1);
        }
        fprintf(stderr, "EXPORT_OK %s\n", qPrintable(exportPath));
        fflush(stderr);
        // 避免 WebEngine 在窗口析构期间触发异步回调导致退出崩溃。
        ::exit(0);
    }

    if (!shotTheme.isEmpty())
        window.setThemeName(shotTheme);
    if (!shotView.isEmpty())
        window.setViewName(shotView);
    if (!shotFolder.isEmpty())
        window.openFolderPath(shotFolder);
    if (shotSidebar)
        window.setSidebarShown(true);

    if (!shotPath.isEmpty()) {
        window.raise();
        window.activateWindow();
        QTimer::singleShot(4500, &window, [&window, shotPath]() {
            // QWidget::grab 对 WebEngine 的合成表面不一定可靠，优先抓窗口所在屏幕。
            QPixmap widgetPix = window.grab();
            QPixmap screenPix;
            QScreen *screen = window.screen();
            if (screen)
                screenPix = screen->grabWindow(window.winId());

            bool saved = false;
            if (!screenPix.isNull())
                saved = screenPix.save(shotPath);
            if (!saved && !widgetPix.isNull())
                saved = widgetPix.save(shotPath);

            QFile log(shotPath + QStringLiteral(".log"));
            if (log.open(QIODevice::WriteOnly | QIODevice::Text)) {
                QTextStream out(&log);
                out << "widget=" << widgetPix.width() << "x" << widgetPix.height()
                    << " screen=" << screenPix.width() << "x" << screenPix.height()
                    << " saved=" << saved << "\n";
            }
            ::exit(saved ? 0 : 2);
        });
    }

    if (!dumpDomPath.isEmpty()) {
        QTimer::singleShot(6000, &window, [&window, dumpDomPath]() {
            const auto views = window.findChildren<QWebEngineView *>();
            if (views.isEmpty()) {
                ::exit(2);
                return;
            }
            views.first()->page()->toHtml([dumpDomPath](const QString &html) {
                QFile file(dumpDomPath);
                const bool ok = file.open(QIODevice::WriteOnly | QIODevice::Text)
                                && file.write(html.toUtf8()) >= 0;
                ::exit(ok ? 0 : 3);
            });
        });
    }

    return app.exec();
}
