#include "MdniceFormatter.h"

#include "MarkdownRenderer.h"

#include <QByteArray>
#include <QColor>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QUrl>

#include <functional>

namespace {

QString regexReplace(const QString &input, const QRegularExpression &re,
                     const std::function<QString(const QRegularExpressionMatch &)> &fn)
{
    QString out;
    int last = 0;
    QRegularExpressionMatchIterator it = re.globalMatch(input);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += input.mid(last, m.capturedStart() - last);
        out += fn(m);
        last = m.capturedEnd();
    }
    out += input.mid(last);
    return out;
}

QString fontFamilyFor(const QString &kind)
{
    if (kind == QStringLiteral("serif")) {
        return QStringLiteral("Georgia,'Times New Roman','Songti SC','SimSun',serif");
    }
    if (kind == QStringLiteral("mono")) {
        return QStringLiteral("'SFMono-Regular',Consolas,'Liberation Mono',Menlo,monospace");
    }
    return QStringLiteral(
        "-apple-system-font,BlinkMacSystemFont,'Helvetica Neue','PingFang SC',"
        "'Hiragino Sans GB','Microsoft YaHei UI','Microsoft YaHei',Arial,sans-serif");
}

int fontSizeForScale(int scale)
{
    static const int sizes[] = {14, 15, 16, 18, 20};
    return sizes[qBound(0, scale, 4)];
}

// 公众号只接受内联样式，也没有 color-mix()，所以混色在 C++ 里算好再输出。
QString blendColor(const QString &background, const QString &foreground, double alpha)
{
    const QColor bg(background);
    const QColor fg(foreground);
    if (!bg.isValid() || !fg.isValid())
        return background;
    const auto mix = [alpha](int a, int b) {
        return qBound(0, qRound(a * (1.0 - alpha) + b * alpha), 255);
    };
    return QStringLiteral("#%1%2%3")
        .arg(mix(bg.red(), fg.red()), 2, 16, QLatin1Char('0'))
        .arg(mix(bg.green(), fg.green()), 2, 16, QLatin1Char('0'))
        .arg(mix(bg.blue(), fg.blue()), 2, 16, QLatin1Char('0'));
}

// 主题色底上的文字：深色主题用白字，浅色主题用深色字。
QString contrastText(const QString &background)
{
    const QColor color(background);
    if (!color.isValid())
        return QStringLiteral("#ffffff");
    const double luma = 0.299 * color.red() + 0.587 * color.green() + 0.114 * color.blue();
    return luma > 150.0 ? QStringLiteral("#1f2328") : QStringLiteral("#ffffff");
}

QString htmlUnescape(const QString &text)
{
    QString out = text;
    out.replace(QStringLiteral("&lt;"), QStringLiteral("<"));
    out.replace(QStringLiteral("&gt;"), QStringLiteral(">"));
    out.replace(QStringLiteral("&quot;"), QStringLiteral("\""));
    out.replace(QStringLiteral("&#39;"), QStringLiteral("'"));
    out.replace(QStringLiteral("&#x27;"), QStringLiteral("'"));
    out.replace(QStringLiteral("&amp;"), QStringLiteral("&"));
    return out;
}

QString htmlEscape(const QString &text)
{
    QString out = text;
    out.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
    out.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
    out.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
    out.replace(QLatin1Char('\"'), QStringLiteral("&quot;"));
    return out;
}

QString localImageDataUri(const QString &source, const QString &baseDir)
{
    if (source.isEmpty() || source.startsWith(QStringLiteral("data:"))
        || source.startsWith(QStringLiteral("http://"))
        || source.startsWith(QStringLiteral("https://"))
        || source.startsWith(QStringLiteral("//"))) {
        return QString();
    }

    QString path = QUrl::fromPercentEncoding(source.toUtf8());
    if (path.startsWith(QStringLiteral("file://")))
        path = QUrl(path).toLocalFile();
    if (!QFileInfo(path).isAbsolute())
        path = QDir(baseDir).absoluteFilePath(path);
    if (!QFileInfo::exists(path))
        return QString();

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return QString();
    const QByteArray bytes = file.readAll();
    if (bytes.isEmpty())
        return QString();

    QMimeDatabase mimeDb;
    QString mime = mimeDb.mimeTypeForFile(path).name();
    if (!mime.startsWith(QStringLiteral("image/")))
        return QString();
    return QStringLiteral("data:%1;base64,%2")
        .arg(mime, QString::fromLatin1(bytes.toBase64()));
}

// ---------------------------------------------------------------------------
// 轻量语法高亮：只覆盖公众号文章常见的语言族，输出内联 span。
// 布局参照参考文章：深色底 #0d1117、GitHub Dark 配色、macOS 三点标题栏。
// ---------------------------------------------------------------------------

struct CodePalette
{
    QString background;
    QString text;
    QString comment;
    QString keyword;
    QString string;
    QString number;
    QString function;
    QString type;
    QString tag;
    QString attr;
};

CodePalette codePalette(bool dark)
{
    if (!dark) {
        return {QStringLiteral("#f6f8fa"), QStringLiteral("#24292e"),
                QStringLiteral("#6a737d"), QStringLiteral("#d73a49"),
                QStringLiteral("#032f62"), QStringLiteral("#005cc5"),
                QStringLiteral("#6f42c1"), QStringLiteral("#e36209"),
                QStringLiteral("#22863a"), QStringLiteral("#005cc5")};
    }
    return {QStringLiteral("#0d1117"), QStringLiteral("#c9d1d9"),
            QStringLiteral("#8b949e"), QStringLiteral("#ff7b72"),
            QStringLiteral("#a5d6ff"), QStringLiteral("#79c0ff"),
            QStringLiteral("#d2a8ff"), QStringLiteral("#ffa657"),
            QStringLiteral("#7ee787"), QStringLiteral("#79c0ff")};
}

QString spanColor(const QString &color, const QString &content)
{
    return QStringLiteral("<span style=\"color:%1;\">%2</span>").arg(color, content);
}

enum class LangFamily { Clike, Shell, Python, Json, Markup, Sql, Plain };

LangFamily langFamily(const QString &lang)
{
    const QString l = lang.toLower();
    if (l == QStringLiteral("sh") || l == QStringLiteral("bash") || l == QStringLiteral("shell")
        || l == QStringLiteral("zsh") || l == QStringLiteral("console") || l == QStringLiteral("powershell")
        || l == QStringLiteral("ps1") || l == QStringLiteral("bat") || l == QStringLiteral("cmd")) {
        return LangFamily::Shell;
    }
    if (l == QStringLiteral("python") || l == QStringLiteral("py")
        || l == QStringLiteral("pycon") || l == QStringLiteral("python3")) {
        return LangFamily::Python;
    }
    if (l == QStringLiteral("json") || l == QStringLiteral("jsonc")
        || l == QStringLiteral("yaml") || l == QStringLiteral("yml")
        || l == QStringLiteral("toml") || l == QStringLiteral("ini")) {
        return LangFamily::Json;
    }
    if (l == QStringLiteral("html") || l == QStringLiteral("xml") || l == QStringLiteral("svg")
        || l == QStringLiteral("vue") || l == QStringLiteral("xhtml")) {
        return LangFamily::Markup;
    }
    if (l == QStringLiteral("sql")) {
        return LangFamily::Sql;
    }
    if (l == QStringLiteral("cpp") || l == QStringLiteral("c++") || l == QStringLiteral("c")
        || l == QStringLiteral("h") || l == QStringLiteral("hpp") || l == QStringLiteral("cs")
        || l == QStringLiteral("java") || l == QStringLiteral("js") || l == QStringLiteral("javascript")
        || l == QStringLiteral("ts") || l == QStringLiteral("typescript") || l == QStringLiteral("go")
        || l == QStringLiteral("rust") || l == QStringLiteral("rs") || l == QStringLiteral("swift")
        || l == QStringLiteral("kotlin") || l == QStringLiteral("kt") || l == QStringLiteral("objc")
        || l == QStringLiteral("scala") || l == QStringLiteral("php") || l == QStringLiteral("dart")
        || l == QStringLiteral("css") || l == QStringLiteral("scss") || l == QStringLiteral("less")) {
        return LangFamily::Clike;
    }
    return LangFamily::Plain;
}

bool isLangKeyword(const QString &word, LangFamily family)
{
    static const QSet<QString> common = {
        QStringLiteral("if"), QStringLiteral("else"), QStringLiteral("for"), QStringLiteral("while"),
        QStringLiteral("do"), QStringLiteral("switch"), QStringLiteral("case"), QStringLiteral("default"),
        QStringLiteral("break"), QStringLiteral("continue"), QStringLiteral("return"), QStringLiteral("goto"),
        QStringLiteral("try"), QStringLiteral("catch"), QStringLiteral("finally"), QStringLiteral("throw"),
        QStringLiteral("new"), QStringLiteral("delete"), QStringLiteral("this"), QStringLiteral("sizeof"),
        QStringLiteral("const"), QStringLiteral("static"), QStringLiteral("struct"), QStringLiteral("class"),
        QStringLiteral("template"), QStringLiteral("typename"), QStringLiteral("typedef"), QStringLiteral("enum"),
        QStringLiteral("public"), QStringLiteral("private"), QStringLiteral("protected"), QStringLiteral("virtual"),
        QStringLiteral("override"), QStringLiteral("inline"), QStringLiteral("extern"), QStringLiteral("namespace"),
        QStringLiteral("using"), QStringLiteral("operator"), QStringLiteral("friend"), QStringLiteral("constexpr"),
        QStringLiteral("volatile"), QStringLiteral("mutable"), QStringLiteral("explicit"), QStringLiteral("auto"),
        QStringLiteral("void"), QStringLiteral("int"), QStringLiteral("char"), QStringLiteral("bool"),
        QStringLiteral("float"), QStringLiteral("double"), QStringLiteral("long"), QStringLiteral("short"),
        QStringLiteral("unsigned"), QStringLiteral("signed"), QStringLiteral("let"), QStringLiteral("var"),
        QStringLiteral("function"), QStringLiteral("async"), QStringLiteral("await"), QStringLiteral("yield"),
        QStringLiteral("import"), QStringLiteral("export"), QStringLiteral("from"), QStringLiteral("as"),
        QStringLiteral("interface"), QStringLiteral("type"), QStringLiteral("extends"), QStringLiteral("implements"),
        QStringLiteral("package"), QStringLiteral("func"), QStringLiteral("defer"), QStringLiteral("go"),
        QStringLiteral("range"), QStringLiteral("select"), QStringLiteral("chan"), QStringLiteral("map"),
        QStringLiteral("fn"), QStringLiteral("match"), QStringLiteral("mod"), QStringLiteral("pub"), QStringLiteral("impl"),
        QStringLiteral("trait"), QStringLiteral("mut"), QStringLiteral("ref"), QStringLiteral("where"),
        QStringLiteral("val"), QStringLiteral("fun"), QStringLiteral("object"), QStringLiteral("when"),
        QStringLiteral("in"), QStringLiteral("is"), QStringLiteral("out"), QStringLiteral("instanceof"),
        QStringLiteral("typeof"), QStringLiteral("super"), QStringLiteral("throws"), QStringLiteral("true"),
        QStringLiteral("false"), QStringLiteral("null"), QStringLiteral("nullptr"), QStringLiteral("nil"),
        QStringLiteral("True"), QStringLiteral("False"), QStringLiteral("None"), QStringLiteral("undefined")};
    static const QSet<QString> python = {
        QStringLiteral("def"), QStringLiteral("elif"), QStringLiteral("lambda"), QStringLiteral("with"),
        QStringLiteral("pass"), QStringLiteral("raise"), QStringLiteral("except"), QStringLiteral("global"),
        QStringLiteral("nonlocal"), QStringLiteral("assert"), QStringLiteral("del"), QStringLiteral("and"),
        QStringLiteral("or"), QStringLiteral("not"), QStringLiteral("class"), QStringLiteral("yield")};
    static const QSet<QString> shellKeywords = {
        QStringLiteral("if"), QStringLiteral("then"), QStringLiteral("else"), QStringLiteral("elif"),
        QStringLiteral("fi"), QStringLiteral("for"), QStringLiteral("while"), QStringLiteral("until"),
        QStringLiteral("do"), QStringLiteral("done"), QStringLiteral("case"), QStringLiteral("esac"),
        QStringLiteral("in"), QStringLiteral("select"), QStringLiteral("time"), QStringLiteral("function")};
    static const QSet<QString> sql = {
        QStringLiteral("SELECT"), QStringLiteral("FROM"), QStringLiteral("WHERE"), QStringLiteral("INSERT"),
        QStringLiteral("INTO"), QStringLiteral("VALUES"), QStringLiteral("UPDATE"), QStringLiteral("SET"),
        QStringLiteral("DELETE"), QStringLiteral("CREATE"), QStringLiteral("TABLE"), QStringLiteral("DROP"),
        QStringLiteral("ALTER"), QStringLiteral("JOIN"), QStringLiteral("LEFT"), QStringLiteral("RIGHT"),
        QStringLiteral("INNER"), QStringLiteral("OUTER"), QStringLiteral("ON"), QStringLiteral("GROUP"),
        QStringLiteral("BY"), QStringLiteral("ORDER"), QStringLiteral("LIMIT"), QStringLiteral("OFFSET"),
        QStringLiteral("AND"), QStringLiteral("OR"), QStringLiteral("NOT"), QStringLiteral("NULL"),
        QStringLiteral("AS"), QStringLiteral("DISTINCT"), QStringLiteral("COUNT"), QStringLiteral("SUM"),
        QStringLiteral("select"), QStringLiteral("from"), QStringLiteral("where"), QStringLiteral("insert"),
        QStringLiteral("into"), QStringLiteral("values"), QStringLiteral("update"), QStringLiteral("set"),
        QStringLiteral("delete"), QStringLiteral("create"), QStringLiteral("table"), QStringLiteral("join"),
        QStringLiteral("on"), QStringLiteral("group"), QStringLiteral("order"), QStringLiteral("limit"),
        QStringLiteral("and"), QStringLiteral("or"), QStringLiteral("not"), QStringLiteral("null"), QStringLiteral("as")};
    if (family == LangFamily::Python) {
        if (python.contains(word))
            return true;
    } else if (family == LangFamily::Shell) {
        if (shellKeywords.contains(word))
            return true;
    } else if (family == LangFamily::Sql) {
        if (sql.contains(word))
            return true;
    } else if (family == LangFamily::Json) {
        if (word == QStringLiteral("true") || word == QStringLiteral("false")
            || word == QStringLiteral("null")) {
            return true;
        }
    }
    return common.contains(word) && family != LangFamily::Shell && family != LangFamily::Markup;
}

// Shell 命令 / 内建命令按参考图的橙色（GitHub Dark built_in）显示。
bool isShellCommand(const QString &word)
{
    static const QSet<QString> commands = {
        QStringLiteral("local"), QStringLiteral("export"), QStringLiteral("source"),
        QStringLiteral("cd"), QStringLiteral("echo"), QStringLiteral("printf"), QStringLiteral("pwd"),
        QStringLiteral("sudo"), QStringLiteral("apt"), QStringLiteral("apt-get"), QStringLiteral("npm"),
        QStringLiteral("npx"), QStringLiteral("node"), QStringLiteral("python"), QStringLiteral("pip"),
        QStringLiteral("git"), QStringLiteral("mkdir"), QStringLiteral("rm"), QStringLiteral("cp"),
        QStringLiteral("mv"), QStringLiteral("ls"), QStringLiteral("cat"), QStringLiteral("grep"),
        QStringLiteral("sed"), QStringLiteral("awk"), QStringLiteral("tail"), QStringLiteral("head"),
        QStringLiteral("find"), QStringLiteral("tar"), QStringLiteral("ssh"), QStringLiteral("scp"),
        QStringLiteral("curl"), QStringLiteral("wget"), QStringLiteral("chmod"), QStringLiteral("chown"),
        QStringLiteral("mount"), QStringLiteral("umount"), QStringLiteral("lsusb"), QStringLiteral("docker"),
        QStringLiteral("cmake"), QStringLiteral("make"), QStringLiteral("build"), QStringLiteral("set"),
        QStringLiteral("unset"), QStringLiteral("return"), QStringLiteral("exit"), QStringLiteral("usbipd"),
        QStringLiteral("wsl"), QStringLiteral("powershell"), QStringLiteral("cmd")};
    return commands.contains(word);
}

bool isIdentStart(QChar c)
{
    return c.isLetter() || c == QLatin1Char('_');
}

bool isIdentPart(QChar c)
{
    return c.isLetterOrNumber() || c == QLatin1Char('_');
}

// 逐字符扫描一行并输出 span；处理注释、字符串、数字和关键字。
QString highlightLine(const QString &line, LangFamily family, const CodePalette &pal,
                      bool *inBlockComment, bool *inTripleString)
{
    if (family == LangFamily::Plain || line.isEmpty())
        return htmlEscape(line);

    QString out;
    const int n = line.size();
    int i = 0;

    // HTML/XML：逐段处理标签、属性和文本
    if (family == LangFamily::Markup) {
        while (i < n) {
            if (line.at(i) == QLatin1Char('<')) {
                int end = line.indexOf(QLatin1Char('>'), i);
                if (end < 0)
                    end = n - 1;
                const QString tag = line.mid(i, end - i + 1);
                out += spanColor(pal.tag, htmlEscape(tag));
                i = end + 1;
            } else {
                int next = line.indexOf(QLatin1Char('<'), i);
                if (next < 0)
                    next = n;
                out += htmlEscape(line.mid(i, next - i));
                i = next;
            }
        }
        return out;
    }

    if (*inBlockComment) {
        const int end = line.indexOf(QStringLiteral("*/"));
        if (end < 0) {
            out += spanColor(pal.comment, htmlEscape(line));
            return out;
        }
        out += spanColor(pal.comment, htmlEscape(line.left(end + 2)));
        i = end + 2;
        *inBlockComment = false;
    }

    if (*inTripleString) {
        const int end = line.indexOf(QStringLiteral("\"\"\""), i);
        if (end < 0) {
            out += spanColor(pal.string, htmlEscape(line));
            return out;
        }
        out += spanColor(pal.string, htmlEscape(line.left(end + 3)));
        i = end + 3;
        *inTripleString = false;
    }

    while (i < n) {
        const QChar c = line.at(i);

        // 行注释
        if ((c == QLatin1Char('/') && i + 1 < n && line.at(i + 1) == QLatin1Char('/')
             && (family == LangFamily::Clike))
            || ((c == QLatin1Char('#') || c == QLatin1Char(';'))
                && (family == LangFamily::Shell || family == LangFamily::Python
                    || family == LangFamily::Json))
            || (c == QLatin1Char('-') && i + 1 < n && line.at(i + 1) == QLatin1Char('-')
                && family == LangFamily::Sql)) {
            // shell 的 # 只有在词首或空白后才算注释
            if (family == LangFamily::Shell && c == QLatin1Char('#') && i > 0
                && !line.at(i - 1).isSpace()) {
                out += htmlEscape(c);
                ++i;
                continue;
            }
            out += spanColor(pal.comment, htmlEscape(line.mid(i)));
            break;
        }

        // 块注释
        if (c == QLatin1Char('/') && i + 1 < n && line.at(i + 1) == QLatin1Char('*')) {
            const int end = line.indexOf(QStringLiteral("*/"), i + 2);
            if (end < 0) {
                out += spanColor(pal.comment, htmlEscape(line.mid(i)));
                *inBlockComment = true;
                break;
            }
            out += spanColor(pal.comment, htmlEscape(line.mid(i, end + 2 - i)));
            i = end + 2;
            continue;
        }

        // 三引号字符串（Python）
        if (family == LangFamily::Python && c == QLatin1Char('\"') && i + 2 < n
            && line.at(i + 1) == QLatin1Char('\"') && line.at(i + 2) == QLatin1Char('\"')) {
            const int end = line.indexOf(QStringLiteral("\"\"\""), i + 3);
            if (end < 0) {
                out += spanColor(pal.string, htmlEscape(line.mid(i)));
                *inTripleString = true;
                break;
            }
            out += spanColor(pal.string, htmlEscape(line.mid(i, end + 3 - i)));
            i = end + 3;
            continue;
        }

        // 字符串
        if (c == QLatin1Char('\"') || c == QLatin1Char('\'')
            || (c == QLatin1Char('`') && family == LangFamily::Clike)) {
            const QChar quote = c;
            int j = i + 1;
            while (j < n) {
                if (line.at(j) == QLatin1Char('\\') && j + 1 < n) {
                    j += 2;
                    continue;
                }
                if (line.at(j) == quote)
                    break;
                ++j;
            }
            if (j < n)
                ++j;
            out += spanColor(pal.string, htmlEscape(line.mid(i, j - i)));
            i = j;
            continue;
        }

        // Shell 命令行参数 --flag / -f
        if (family == LangFamily::Shell && c == QLatin1Char('-') && i + 1 < n
            && line.at(i + 1).isLetter()) {
            int j = i + 1;
            while (j < n && (isIdentPart(line.at(j)) || line.at(j) == QLatin1Char('-')))
                ++j;
            out += spanColor(pal.function, htmlEscape(line.mid(i, j - i)));
            i = j;
            continue;
        }

        // Shell 变量 $WORD / ${WORD}
        if (family == LangFamily::Shell && c == QLatin1Char('$')) {
            int j = i + 1;
            if (j < n && line.at(j) == QLatin1Char('{')) {
                const int end = line.indexOf(QLatin1Char('}'), j);
                j = end < 0 ? n : end + 1;
            } else {
                while (j < n && (isIdentPart(line.at(j)) || line.at(j) == QLatin1Char('?')))
                    ++j;
            }
            if (j == i + 1)
                ++j;
            out += spanColor(pal.number, htmlEscape(line.mid(i, j - i)));
            i = j;
            continue;
        }

        // 数字（含 0x / 小数 / 单位）
        if (c.isDigit() && (i == 0 || !isIdentPart(line.at(i - 1))
                            || line.at(i - 1) == QLatin1Char('-'))) {
            int j = i;
            if (line.mid(j, 2).compare(QStringLiteral("0x"), Qt::CaseInsensitive) == 0) {
                j += 2;
                while (j < n && (line.at(j).isDigit()
                                 || (line.at(j).toLower() >= QLatin1Char('a')
                                     && line.at(j).toLower() <= QLatin1Char('f')))) {
                    ++j;
                }
            } else {
                while (j < n && (line.at(j).isDigit() || line.at(j) == QLatin1Char('.')))
                    ++j;
            }
            out += spanColor(pal.number, htmlEscape(line.mid(i, j - i)));
            i = j;
            continue;
        }

        // CSS 十六进制颜色（#0d1117 这类）整体按数字色处理
        if (c == QLatin1Char('#') && i + 1 < n && line.at(i + 1).isLetterOrNumber()
            && family == LangFamily::Clike) {
            int j = i + 1;
            while (j < n && line.at(j).isLetterOrNumber())
                ++j;
            out += spanColor(pal.number, htmlEscape(line.mid(i, j - i)));
            i = j;
            continue;
        }

        // 标识符 / 关键字 / 函数名
        if (isIdentStart(c)) {
            int j = i + 1;
            while (j < n && isIdentPart(line.at(j)))
                ++j;
            const QString word = line.mid(i, j - i);
            // 函数调用：后面紧跟 ( 或 :: 后紧跟 (
            bool isCall = false;
            int k = j;
            while (k < n && line.at(k).isSpace())
                ++k;
            if (k < n && line.at(k) == QLatin1Char('('))
                isCall = true;
            if (word == QStringLiteral("if") || word == QStringLiteral("for")
                || word == QStringLiteral("while") || word == QStringLiteral("switch")
                || word == QStringLiteral("catch") || word == QStringLiteral("return")
                || word == QStringLiteral("else") || word == QStringLiteral("do")
                || word == QStringLiteral("sizeof") || word == QStringLiteral("typeof")) {
                isCall = false;
            }
            // 调色板里 function 是紫色（GitHub 函数调用），shell 命令用橙色槽位（type）。
            if (family == LangFamily::Shell && isShellCommand(word)) {
                out += spanColor(pal.type, htmlEscape(word));
            } else if (isLangKeyword(word, family)) {
                out += spanColor(pal.keyword, htmlEscape(word));
            } else if (isCall) {
                out += spanColor(pal.function, htmlEscape(word));
            } else if (!word.isEmpty() && word.at(0).isUpper() && word.size() > 1
                       && family == LangFamily::Clike) {
                out += spanColor(pal.type, htmlEscape(word));
            } else {
                out += htmlEscape(word);
            }
            i = j;
            continue;
        }

        out += htmlEscape(c);
        ++i;
    }
    return out;
}

// 只把标签之外的源码空格换成 &nbsp;，避免破坏 span 属性。
QString nbspOutsideTags(const QString &html)
{
    QString out;
    int i = 0;
    const int n = html.size();
    while (i < n) {
        if (html.at(i) == QLatin1Char('<')) {
            const int end = html.indexOf(QLatin1Char('>'), i);
            if (end < 0) {
                out += html.mid(i);
                break;
            }
            out += html.mid(i, end - i + 1);
            i = end + 1;
        } else {
            int next = html.indexOf(QLatin1Char('<'), i);
            if (next < 0)
                next = n;
            QString text = html.mid(i, next - i);
            text.replace(QLatin1Char(' '), QStringLiteral("&nbsp;"));
            out += text;
            i = next;
        }
    }
    return out;
}

QString highlightCodeLines(const QString &code, const QString &lang, const CodePalette &pal)
{
    const LangFamily family = langFamily(lang);
    QStringList lines = code.split(QLatin1Char('\n'));
    if (!lines.isEmpty() && lines.last().isEmpty())
        lines.removeLast();
    bool inBlockComment = false;
    bool inTripleString = false;
    QString out;
    for (int i = 0; i < lines.size(); ++i) {
        QString line = lines.at(i);
        line.replace(QLatin1Char('\t'), QStringLiteral("    "));
        QString rendered = highlightLine(line, family, pal, &inBlockComment, &inTripleString);
        rendered = nbspOutsideTags(rendered);
        out += QStringLiteral("<span style=\"display:block;\">%1<br/></span>").arg(rendered);
    }
    return out;
}

// 仿 macOS Terminal / 参考公众号截图：圆角代码窗口 + 顶部红黄绿三点标题栏
// + 轻量语法高亮（不显示行号）；背景/文字色跟随 options 的代码块配色。
QString codeBlockHtml(const QString &code, const QString &lang, const MdniceOptions &options,
                      const CodePalette &pal)
{
    const QString mono = fontFamilyFor(QStringLiteral("mono"));
    const int codePx = qMax(12, fontSizeForScale(options.fontScale) - 2);
    const QString lineHeight = QStringLiteral("1.5");
    const QString border = blendColor(pal.background, pal.text, 0.16);
    const QString titleBg = blendColor(pal.background, pal.text, 0.04);

    // 公众号会剥离内联 SVG，Qt 预览也不渲染 <svg>；改用字符圆点 + 表格标题栏，
    // 保证在发布中心预览、复制出的 HTML 和公众号编辑器里都能看到三个圆圈。
    const QString dots = QStringLiteral(
        "<span style=\"color:#ff5f57;font-size:13px;line-height:1;\">●</span>&nbsp;"
        "<span style=\"color:#febc2e;font-size:13px;line-height:1;\">●</span>&nbsp;"
        "<span style=\"color:#28c840;font-size:13px;line-height:1;\">●</span>");
    QString langCell;
    if (!lang.trimmed().isEmpty()) {
        langCell = QStringLiteral(
            "<td align=\"right\" valign=\"middle\" style=\"padding:10px 14px 8px 0;text-align:right;"
            "vertical-align:middle;font-family:%1;font-size:11px;line-height:1;color:%2;\">%3</td>")
            .arg(mono, pal.comment, htmlEscape(lang.trimmed()));
    }
    const QString header = QStringLiteral(
        "<section style=\"background:%1;border-bottom:1px solid %2;\">"
        "<table width=\"100%\" border=\"0\" cellspacing=\"0\" cellpadding=\"0\" "
        "style=\"width:100%;border-collapse:collapse;background:%1;\"><tr>"
        "<td valign=\"middle\" style=\"padding:10px 0 8px 14px;vertical-align:middle;line-height:1;\">%3</td>"
        "%4</tr></table></section>")
        .arg(titleBg, border, dots, langCell);

    QString highlighted = highlightCodeLines(code, lang, pal);
    if (highlighted.isEmpty())
        highlighted = QStringLiteral("<span style=\"display:block;\"><br/></span>");

    const QString codeHtml = QStringLiteral(
        "<pre style=\"margin:0;padding:0;background:%1;color:%2;font-size:%3px;line-height:%4;"
        "overflow-x:auto;border-radius:0;\">"
        "<code style=\"display:block;margin:0;padding:10px 14px 12px 14px;overflow-x:auto;"
        "text-indent:0;color:inherit;background:none;white-space:nowrap;font-family:%5;"
        "font-size:%3px;line-height:%4;\">%6</code></pre>")
        .arg(pal.background, pal.text, QString::number(codePx), lineHeight, mono,
             highlighted);

    // 悬浮卡片效果：圆角 + 1px 边框 + 外阴影；阴影颜色随代码块深浅调整。
    const bool darkCard = QColor(pal.background).lightness() < 128;
    const QString shadow = darkCard ? QStringLiteral("0 10px 26px rgba(0,0,0,0.26)")
                                    : QStringLiteral("0 10px 26px rgba(31,35,40,0.14)");
    return QStringLiteral(
        "<section style=\"margin:16px 8px;background:%1;border:1px solid %2;border-radius:10px;"
        "box-shadow:%5;overflow:hidden;\">%3%4</section>")
        .arg(pal.background, border, header, codeHtml, shadow);
}

} // namespace

QList<MdniceTheme> MdniceFormatter::themes()
{
    return {
        {QStringLiteral("mdnice-blue"), QStringLiteral("mdnice 经典蓝"),
         QStringLiteral("清爽蓝，适合技术、产品和职场长文"),
         QStringLiteral("#0f4c81"), QStringLiteral("#576b95"),
         QStringLiteral("#333333"), QStringLiteral("#888888"),
         QStringLiteral("#ffffff"), QStringLiteral("#f6f8fa"),
         QStringLiteral("#24292e"), QStringLiteral("#f8fafc"),
         QStringLiteral("#e5e7eb")},
        {QStringLiteral("mdnice-red"), QStringLiteral("红白 · 热点"),
         QStringLiteral("红白对比，适合观点、热点和品牌内容"),
         QStringLiteral("#d94a4a"), QStringLiteral("#c53030"),
         QStringLiteral("#333333"), QStringLiteral("#8a8a8a"),
         QStringLiteral("#ffffff"), QStringLiteral("#faf5f5"),
         QStringLiteral("#3b2a2a"), QStringLiteral("#fdf2f2"),
         QStringLiteral("#f0dada")},
        {QStringLiteral("mdnice-black"), QStringLiteral("极简黑"),
         QStringLiteral("黑白极简，适合深度阅读和人物稿"),
         QStringLiteral("#111111"), QStringLiteral("#333333"),
         QStringLiteral("#222222"), QStringLiteral("#777777"),
         QStringLiteral("#ffffff"), QStringLiteral("#f7f7f7"),
         QStringLiteral("#222222"), QStringLiteral("#f5f5f5"),
         QStringLiteral("#e5e5e5")},
        {QStringLiteral("mdnice-green"), QStringLiteral("墨绿 · 长文"),
         QStringLiteral("低饱和墨绿，适合读书、生活方式和访谈"),
         QStringLiteral("#2f6b4f"), QStringLiteral("#2f6b4f"),
         QStringLiteral("#303733"), QStringLiteral("#7f8b84"),
         QStringLiteral("#ffffff"), QStringLiteral("#f4f8f5"),
         QStringLiteral("#243b2e"), QStringLiteral("#f2f8f4"),
         QStringLiteral("#dce8df")},
        {QStringLiteral("mdnice-orange"), QStringLiteral("暖橙 · 生活"),
         QStringLiteral("温暖橙色，适合旅行、美食和日常记录"),
         QStringLiteral("#d97706"), QStringLiteral("#b45309"),
         QStringLiteral("#3d332b"), QStringLiteral("#8a7b6d"),
         QStringLiteral("#ffffff"), QStringLiteral("#fffaf2"),
         QStringLiteral("#4a3320"), QStringLiteral("#fff7ed"),
         QStringLiteral("#f5e0c3")}
    };
}

MdniceTheme MdniceFormatter::themeById(const QString &id)
{
    const QList<MdniceTheme> list = themes();
    for (const MdniceTheme &theme : list) {
        if (theme.id == id)
            return theme;
    }
    return list.first();
}

QString MdniceFormatter::defaultThemeId()
{
    return QStringLiteral("mdnice-blue");
}

QStringList MdniceFormatter::codeThemes()
{
    return {QStringLiteral("light"), QStringLiteral("dark")};
}

MdniceCodeColors MdniceFormatter::codeColors(const MdniceOptions &options)
{
    const bool presetDark = options.codeTheme != QStringLiteral("light");
    QString background = presetDark ? QStringLiteral("#0d1117") : QStringLiteral("#f6f8fa");
    if (QColor(options.codeBg).isValid())
        background = QColor(options.codeBg).name();

    const QColor bg(background);
    const double luma = 0.299 * bg.red() + 0.587 * bg.green() + 0.114 * bg.blue();
    const bool dark = luma < 140.0;

    QString text = dark ? QStringLiteral("#c9d1d9") : QStringLiteral("#24292e");
    if (QColor(options.codeText).isValid())
        text = QColor(options.codeText).name();

    MdniceCodeColors colors;
    colors.background = background;
    colors.text = text;
    colors.dark = dark;
    return colors;
}

QString MdniceFormatter::headingStyle(int level, const MdniceTheme &theme, int fontPx)
{
    // 参照参考文章：H1 居中大标题，H2 反白主题色横幅（居中胶囊），
    // H3 左侧主题色竖线，H4 主题色文字，H5/H6 弱化。
    const int h1 = fontPx + 8;
    const int h2 = fontPx + 3;
    const int h3 = fontPx + 1;
    const int h4 = qMax(12, fontPx - 1);
    const int h5 = qMax(12, fontPx - 2);
    const QString onAccent = contrastText(theme.accent);
    switch (level) {
    case 1:
        return QStringLiteral("margin:1.2em 0 0.8em;font-size:%1px;line-height:1.4;"
                              "font-weight:700;color:%2;text-align:center;letter-spacing:0.5px;")
            .arg(QString::number(h1), theme.accent);
    case 2:
        return QStringLiteral("display:block;padding:0.25em 0.9em;margin:2.2em auto 1.4em;"
                              "color:%1;background:%2;font-size:%3px;font-weight:700;"
                              "text-align:center;width:fit-content;max-width:100%;"
                              "border-radius:4px;line-height:1.5;")
            .arg(onAccent, theme.accent, QString::number(h2));
    case 3:
        return QStringLiteral("padding-left:8px;border-left:3px solid %1;"
                              "margin:2em 8px 0.75em 0;color:%2;font-size:%3px;"
                              "font-weight:700;line-height:1.3;")
            .arg(theme.accent, theme.text, QString::number(h3));
    case 4:
        return QStringLiteral("margin:1.8em 8px 0.5em;color:%1;font-size:%2px;"
                              "font-weight:700;line-height:1.4;")
            .arg(theme.accent, QString::number(h4));
    default:
        return QStringLiteral("margin:1.5em 8px 0.4em;color:%1;font-size:%2px;"
                              "font-weight:700;line-height:1.4;")
            .arg(theme.muted, QString::number(h5));
    }
}

QString MdniceFormatter::renderBody(const QString &markdown, const MdniceTheme &theme,
                                    const MdniceOptions &options, const QString &baseDir)
{
    const int fontPx = fontSizeForScale(options.fontScale);
    RenderTheme renderTheme;
    renderTheme.fg = theme.text;
    renderTheme.bg = theme.background;
    renderTheme.muted = theme.muted;
    renderTheme.accent = theme.accent;
    renderTheme.link = theme.link;
    renderTheme.codeBg = theme.codeBg;
    renderTheme.codeFg = theme.codeText;
    renderTheme.border = theme.border;
    renderTheme.quoteBar = theme.accent;
    renderTheme.headingRule = theme.accent;
    renderTheme.bodyFont = fontFamilyFor(options.fontFamily);
    renderTheme.monoFont = fontFamilyFor(QStringLiteral("mono"));

    MarkdownRenderer renderer(renderTheme);
    // 发布走浏览器代码块形态（<pre><code class="language-x">），再由本文件重新高亮。
    renderer.setBrowserCodeBlocks(true);
    QString full = renderer.renderDocument(markdown, baseDir, false);

    // renderDocument 是一份完整 HTML；公众号只需要 body 内部的片段。
    QString body = full;
    static const QRegularExpression bodyRe(QStringLiteral("<body[^>]*>([\\s\\S]*)</body>"));
    const QRegularExpressionMatch bodyMatch = bodyRe.match(full);
    if (bodyMatch.hasMatch())
        body = bodyMatch.captured(1);

    // 去掉 Qt 预览用的 86% 居中表格，改成公众号里更自然的整宽 section。
    const QString outerStart =
        QStringLiteral("<table width=\"86%\" align=\"center\" border=\"0\" cellspacing=\"0\" "
                       "cellpadding=\"0\"><tr><td>");
    if (body.startsWith(outerStart))
        body.remove(0, outerStart.size());
    const QString outerEnd = QStringLiteral("</td></tr></table>");
    if (body.endsWith(outerEnd))
        body.chop(outerEnd.size());

    // 代码块：截图/替换要在其它全局修饰之前做，因为替换后仍有 span 样式。
    const MdniceCodeColors codeColorsResolved = codeColors(options);
    CodePalette palette = codePalette(codeColorsResolved.dark);
    palette.background = codeColorsResolved.background;
    palette.text = codeColorsResolved.text;
    static const QRegularExpression codeTableRe(
        QStringLiteral("<table border=\"0\" cellspacing=\"0\" cellpadding=\"10\" width=\"100%\" "
                       "style=\"background-color:[^\"]*; margin:12px 0;\"><tr><td>"
                       "<pre[^>]*>(?:<span[^>]*>[^<]*</span>\\n)?"
                       "<code class=\"language-([^\"]*)\">([\\s\\S]*?)</code></pre>"
                       "</td></tr></table>"));
    body = regexReplace(body, codeTableRe,
                        [&options, &palette](const QRegularExpressionMatch &m) {
        const QString lang = m.captured(1);
        const QString code = htmlUnescape(m.captured(2));
        return codeBlockHtml(code, lang == QStringLiteral("text") ? QString() : lang,
                             options, palette);
    });

    // 标题下方那条 1px 分隔线是 Qt 预览强调标题用的；公众号里用标题
    // 自带的留白/底色即可，不需要额外表格。
    body.remove(QRegularExpression(
        QStringLiteral("<table width=\"100%\" border=\"0\" cellspacing=\"0\" cellpadding=\"0\" "
                       "style=\"margin-bottom:14px;\"><tr><td height=\"1\" "
                       "style=\"font-size:1px; line-height:1px; background-color:[^\"]+;\">"
                       "&nbsp;</td></tr></table>")));
    body.remove(QRegularExpression(QStringLiteral("<a name=\"h-[0-9]+\"></a>")));

    for (int level = 1; level <= 6; ++level) {
        const QRegularExpression re(
            QStringLiteral("<h%1 style=\"[^\"]*\">").arg(level));
        body.replace(re, QStringLiteral("<h%1 style=\"%2\">")
                             .arg(level)
                             .arg(headingStyle(level, theme, fontPx)));
    }

    // 正文段落：公众号正文字号用 px，行高和字距参照参考文章。
    const QString mono = fontFamilyFor(QStringLiteral("mono"));
    const QString bodyStyle =
        QStringLiteral("font-size:%1px;line-height:1.75;letter-spacing:0.1em;color:%2;")
            .arg(QString::number(fontPx), theme.text);
    body.replace(QStringLiteral("<p style=\"margin:0 0 18px 0; line-height:165%;\">"),
                 QStringLiteral("<p style=\"%1margin:1.25em 8px;\">").arg(bodyStyle));
    // Fuwari 风格提示框（:::note / :::tip 等）内的正文段落走 compact 样式，
    // 直接落成公众号可用的内联 px 样式，避免在提示框里再套 8px 外边距。
    body.replace(QStringLiteral("<p style=\"margin:0 0 10px 0; line-height:165%;\">"),
                 QStringLiteral("<p style=\"font-size:%1px;line-height:1.7;letter-spacing:0.05em;"
                                "color:%2;margin:0.4em 0;\">")
                     .arg(QString::number(qMax(12, fontPx - 1)), theme.text));

    // 列表项保留原来的缩进/悬挂缩进，字号比正文小一号。
    body = regexReplace(body,
                        QRegularExpression(QStringLiteral(
                            "<p style=\"margin:3px 0 3px ([0-9]+)px; text-indent:-14px; "
                            "padding-left:14px;\">")),
                        [fontPx, &theme](const QRegularExpressionMatch &m) {
        return QStringLiteral("<p style=\"font-size:%1px;line-height:1.75;"
                              "letter-spacing:0.05em;color:%2;margin:0.3em 8px 0.3em %3px;"
                              "text-indent:-14px;padding-left:14px;\">")
            .arg(QString::number(qMax(12, fontPx - 1)), theme.text, m.captured(1));
    });

    // 引用块：参照参考文章做成 callout（主题色左边框 + 浅灰底 + 圆角）。
    const QString calloutBg = blendColor(theme.background, QStringLiteral("#8c8c8c"), 0.07);
    body.replace(QRegularExpression(
                     QStringLiteral("<td width=\"3\" style=\"background-color:[^\"]*;\"></td>"
                                    "<td style=\"padding-left:12px; color:[^\"]+;\">")),
                 QStringLiteral("<td style=\"padding:1em;border-left:4px solid %1;"
                                "border-radius:6px;color:%2;background:%3;font-size:%4px;"
                                "line-height:1.75;\">")
                     .arg(theme.accent, theme.text, calloutBg,
                          QString::number(qMax(12, fontPx - 1))));
    // callout 里的段落去掉外侧边距，避免引用内出现大片留白。
    body = regexReplace(body,
                        QRegularExpression(QStringLiteral(
                            "(<td style=\"padding:1em;border-left:4px solid [^\"]+\">)"
                            "([\\s\\S]*?)(</td></tr></table>)")),
                        [](const QRegularExpressionMatch &m) {
        QString inner = m.captured(2);
        inner.replace(QStringLiteral("margin:1.25em 8px;"), QStringLiteral("margin:0.25em 0;"));
        return m.captured(1) + inner + m.captured(3);
    });

    // 分隔线：1px 表格线换成 hr 观感的 2px 浅灰线。
    body = regexReplace(body,
                        QRegularExpression(QStringLiteral(
                            "<table border=\"0\" cellspacing=\"0\" cellpadding=\"0\" width=\"100%\" "
                            "style=\"margin:16px 0;\"><tr><td height=\"1\" style=\"font-size:1px; "
                            "line-height:1px; background-color:[^\"]+;\">&nbsp;</td></tr></table>")),
                        [](const QRegularExpressionMatch &) {
        return QStringLiteral("<hr style=\"border:none;border-top:2px solid rgba(0,0,0,0.1);"
                              "margin:1.5em 8px;\"/>");
    });

    // 表格：Qt 预览用 1px cellspacing 模拟边框，公众号里改成内联边框。
    const QString headerBg = blendColor(theme.background, theme.accent, 0.05);
    const QString cellBorder = blendColor(theme.background, theme.accent, 0.18);
    const QString rendererHeaderBg = renderTheme.codeBg.toLower();
    body = regexReplace(body,
                        QRegularExpression(QStringLiteral(
                            "<table border=\"0\" cellspacing=\"1\" cellpadding=\"6\" width=\"100%\" "
                            "style=\"margin-top:10px; margin-bottom:14px;\" bgcolor=\"[^\"]+\">")),
                        [](const QRegularExpressionMatch &) {
        return QStringLiteral("<table style=\"border-collapse:collapse;min-width:100%;"
                              "margin:1em 8px;width:calc(100% - 16px);\">");
    });
    body = regexReplace(body,
                        QRegularExpression(QStringLiteral(
                            "<td width=\"[0-9]+%\" bgcolor=\"([^\"]+)\">")),
                        [&headerBg, &cellBorder, &theme, &rendererHeaderBg,
                         fontPx](const QRegularExpressionMatch &m) {
        const bool isHeader = m.captured(1).toLower() == rendererHeaderBg;
        return QStringLiteral("<td style=\"border:1px solid %1;padding:0.35em 0.7em;"
                              "color:%2;background:%3;font-size:%4px;line-height:1.7;"
                              "word-break:keep-all;text-align:left;\">")
            .arg(cellBorder, theme.text, isHeader ? headerBg : theme.background,
                 QString::number(qMax(12, fontPx - 1)));
    });

    // 行内代码：主题色文字 + 8% 主题色底 + 20% 主题色边框的圆角小标签。
    const QString inlineBg = blendColor(theme.background, theme.accent, 0.08);
    const QString inlineBorder = blendColor(theme.background, theme.accent, 0.2);
    const QString inlineFg = theme.accent;
    body = regexReplace(body,
                        QRegularExpression(QStringLiteral(
                            "<span style=\"font-family:[^\"]+; background-color:[^\"]+; "
                            "color:[^\"]+;\">&nbsp;([\\s\\S]*?)&nbsp;</span>")),
                        [&inlineBg, &inlineBorder, &inlineFg, fontPx,
                         &mono](const QRegularExpressionMatch &m) {
        return QStringLiteral("<code style=\"font-family:%1;font-size:%2px;color:%3;"
                              "background:%4;padding:3px 5px;border-radius:4px;"
                              "border:1px solid %5;\">%6</code>")
            .arg(mono, QString::number(qMax(11, fontPx - 2)), inlineFg, inlineBg,
                 inlineBorder, m.captured(1));
    });

    // 加粗：主题色文字，与参考文章一致。
    body.replace(QStringLiteral("<b>"), QStringLiteral("<b style=\"color:%1;\">").arg(theme.accent));

    // 图片：统一限制宽度并居中；需要时把本地图片嵌入为 data URI。
    const QRegularExpression imageRe(
        QStringLiteral("<img\\s+src=\"([^\"]+)\"([^>]*)>"));
    body = regexReplace(body, imageRe,
                        [&baseDir, &options](const QRegularExpressionMatch &m) {
        const QString original = m.captured(1);
        QString source = original;
        QString rest = m.captured(2);
        if (options.embedLocalImages) {
            const QString data = localImageDataUri(original, baseDir);
            if (!data.isEmpty())
                source = data;
        }
        if (!rest.contains(QStringLiteral("style=")))
            rest.prepend(QStringLiteral(" style=\"display:block;max-width:100%;"
                                        "height:auto;margin:1.2em auto 0.8em;"
                                        "border-radius:4px;\""));
        return QStringLiteral("<img src=\"%1\"%2>").arg(source, rest);
    });

    // 代码块内部已经带完整的内联样式，无需再做全局字号替换。
    return body;
}

QString MdniceFormatter::convertExternalLinks(const QString &body, const MdniceTheme &theme,
                                             int fontPx)
{
    QStringList urls;
    const QRegularExpression linkRe(
        QStringLiteral("<a href=\"([^\"]+)\"([^>]*)>([\\s\\S]*?)</a>"));
    QString result = regexReplace(body, linkRe,
                                  [&urls, &theme](const QRegularExpressionMatch &m) {
        const QString href = m.captured(1);
        if (!href.startsWith(QStringLiteral("http://"))
            && !href.startsWith(QStringLiteral("https://"))) {
            return m.captured(0);
        }
        if (href.contains(QStringLiteral("mp.weixin.qq.com"))
            || href.contains(QStringLiteral("weixin.qq.com"))) {
            return m.captured(0);
        }
        int index = urls.indexOf(href);
        if (index < 0) {
            urls.append(href);
            index = urls.size() - 1;
        }
        return QStringLiteral("<span style=\"color:%1;\">%2</span>"
                              "<sup style=\"color:%1;font-size:12px;\">[%3]</sup>")
            .arg(theme.link, m.captured(3), QString::number(index + 1));
    });

    if (urls.isEmpty())
        return result;

    result += QStringLiteral("<div style=\"margin:28px 8px 0;padding-top:12px;"
                             "border-top:1px solid %1;\">"
                             "<p style=\"font-size:%2px;font-weight:700;color:%3;"
                             "line-height:1.6;margin:0 0 8px;\">参考链接</p>")
                  .arg(theme.border, QString::number(fontPx), theme.text);
    for (int i = 0; i < urls.size(); ++i) {
        result += QStringLiteral("<p style=\"font-size:%1px;line-height:1.7;color:%2;"
                                 "word-break:break-all;margin:4px 0;\">[%3] %4</p>")
                      .arg(QString::number(qMax(12, fontPx - 2)), theme.muted,
                           QString::number(i + 1), urls.at(i));
    }
    result += QStringLiteral("</div>");
    return result;
}

QString MdniceFormatter::render(const QString &markdown, const QString &themeId,
                                const QString &baseDir, Target target,
                                bool embedLocalImages)
{
    MdniceOptions options;
    options.themeId = themeId;
    options.embedLocalImages = embedLocalImages;
    return render(markdown, options, baseDir, target);
}

QString MdniceFormatter::render(const QString &markdown, const MdniceOptions &options,
                                const QString &baseDir, Target target)
{
    MdniceTheme theme = themeById(options.themeId);
    if (!options.accent.isEmpty() && QColor(options.accent).isValid()) {
        theme.accent = options.accent;
        theme.link = options.accent;
    }

    const int fontPx = fontSizeForScale(options.fontScale);
    const QString fontFamily = fontFamilyFor(options.fontFamily);
    QString body = renderBody(markdown, theme, options, baseDir);
    if (target == WeChat && options.convertExternalLinks)
        body = convertExternalLinks(body, theme, fontPx);

    if (target == WeChat) {
        return QStringLiteral(
            "<section style=\"font-size:%1px;line-height:1.75;letter-spacing:0.1em;"
            "color:%2;background-color:%3;font-family:%4;word-wrap:break-word;padding:0 4px;\">"
            "%5</section>")
            .arg(QString::number(fontPx), theme.text, theme.background,
                 fontFamily, body);
    }
    if (target == Zhihu) {
        return QStringLiteral(
            "<div style=\"font-size:%1px;line-height:1.75;color:%2;background-color:%3;"
            "font-family:%4;word-wrap:break-word;\">%5</div>")
            .arg(QString::number(fontPx), theme.text, theme.background,
                 fontFamily, body);
    }
    return QStringLiteral(
        "<div style=\"font-size:%1px;line-height:1.75;color:%2;background-color:%3;"
        "font-family:%4;\">%5</div>")
        .arg(QString::number(fontPx), theme.text, theme.background, fontFamily, body);
}
