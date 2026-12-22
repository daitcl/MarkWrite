#include "MarkdownRenderer.h"
#include "MermaidRenderer.h"

#include <QDir>
#include <QHash>
#include <QRegularExpression>
#include <QRegularExpressionMatch>
#include <QSet>
#include <QStringList>
#include <QUrl>
#include <functional>

namespace {

QString escapeHtml(const QString &in)
{
    QString out = in;
    out.replace(QLatin1Char('&'), QStringLiteral("&amp;"));
    out.replace(QLatin1Char('<'), QStringLiteral("&lt;"));
    out.replace(QLatin1Char('>'), QStringLiteral("&gt;"));
    out.replace(QLatin1Char('"'), QStringLiteral("&quot;"));
    return out;
}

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

bool isHorizontalRule(const QString &line)
{
    const QString t = line.trimmed();
    return (t == QLatin1String("---") || t == QLatin1String("***") || t == QLatin1String("___"));
}

bool isTableSeparator(const QString &line)
{
    static const QRegularExpression re(
        QStringLiteral("^\\|?\\s*:?-{3,}:?\\s*(\\|\\s*:?-{3,}:?\\s*)+\\|?$"));
    return re.match(line.trimmed()).hasMatch();
}

bool isListItem(const QString &line, int *depth, bool *ordered, QString *content)
{
    static const QRegularExpression re(
        QStringLiteral("^(\\s*)([-*+]|\\d{1,3}[.)])\\s+(.*)$"));
    const QRegularExpressionMatch m = re.match(line);
    if (!m.hasMatch())
        return false;
    const QString indent = m.captured(1);
    int spaces = 0;
    for (const QChar &c : indent)
        spaces += (c == QLatin1Char('\t')) ? 4 : 1;
    if (depth)
        *depth = qMin(3, spaces / 2);
    const QString marker = m.captured(2);
    if (ordered)
        *ordered = marker.at(0).isDigit();
    if (content)
        *content = m.captured(3).trimmed();
    return true;
}

// Block-level HTML tags GitHub READMEs rely on (<h2 align="center">,
// <div align="center">, <a><img></a> badge rows, ...). Inline tags are handled
// separately by sanitizeInlineTag(); only these start a raw HTML block.
bool isBlockHtmlTag(const QString &name)
{
    static const QSet<QString> tags = {
        QStringLiteral("h1"), QStringLiteral("h2"), QStringLiteral("h3"),
        QStringLiteral("h4"), QStringLiteral("h5"), QStringLiteral("h6"),
        QStringLiteral("div"), QStringLiteral("p"), QStringLiteral("center"),
        QStringLiteral("table"), QStringLiteral("thead"), QStringLiteral("tbody"),
        QStringLiteral("tfoot"), QStringLiteral("tr"), QStringLiteral("td"),
        QStringLiteral("th"), QStringLiteral("ul"), QStringLiteral("ol"),
        QStringLiteral("li"), QStringLiteral("dl"), QStringLiteral("dt"),
        QStringLiteral("dd"), QStringLiteral("blockquote"), QStringLiteral("pre"),
        QStringLiteral("hr"), QStringLiteral("img"), QStringLiteral("section"),
        QStringLiteral("article"), QStringLiteral("aside"), QStringLiteral("header"),
        QStringLiteral("footer"), QStringLiteral("details"), QStringLiteral("summary"),
        QStringLiteral("figure"), QStringLiteral("figcaption"), QStringLiteral("font"),
        QStringLiteral("picture")
    };
    return tags.contains(name.toLower());
}

bool isRawHtmlBlockStart(const QString &line)
{
    static const QRegularExpression re(
        QStringLiteral("^<\\s*/?\\s*([A-Za-z][A-Za-z0-9]*)(\\s[^>]*)?/?>"));
    const QRegularExpressionMatch m = re.match(line.trimmed());
    return m.hasMatch() && isBlockHtmlTag(m.captured(1));
}

// Raw HTML blocks are passed through so Qt's rich-text engine can render the
// headings, alignment and images instead of showing the markup as literal text.
// Scripts, styles, comments and event handlers are stripped; the Qt parser
// silently ignores anything else it does not understand.
QString sanitizeHtmlBlock(const QString &raw)
{
    QString html = raw;
    static const QRegularExpression reScript(QStringLiteral("<script\\b[\\s\\S]*?</script\\s*>"),
                                             QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression reStyle(QStringLiteral("<style\\b[\\s\\S]*?</style\\s*>"),
                                            QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression reComment(QStringLiteral("<!--[\\s\\S]*?-->"));
    html.remove(reScript);
    html.remove(reStyle);
    html.remove(reComment);
    static const QRegularExpression reEvent(
        QStringLiteral("\\son[A-Za-z0-9_-]+\\s*=\\s*(\"[^\"]*\"|'[^']*'|[^\\s>]+)"),
        QRegularExpression::CaseInsensitiveOption);
    html.remove(reEvent);
    static const QRegularExpression reJs(
        QStringLiteral("(href|src)\\s*=\\s*([\"'])\\s*javascript:[^\"']*\\2"),
        QRegularExpression::CaseInsensitiveOption);
    html.remove(reJs);
    return html;
}

// Fuwari/remark-directive style extensions:
//   ::github{repo="owner/repo"} / ::gitee{...} / ::gitcode{...}
//   ::gitlab{...} / ::bitbucket{...} / ::codeberg{...}
//   ::repo{repo="https://gitee.com/owner/repo"} / ::repo{provider="gitee" repo="owner/repo"}
//   :::note[optional label]
//   ...
//   :::
// Only these known directives are recognised; anything else stays literal text.
struct RepoProviderInfo
{
    const char *key;
    const char *name;
    const char *host;
    bool nested;
};

const RepoProviderInfo *repoProviders()
{
    static const RepoProviderInfo kProviders[] = {
        { "github", "GitHub", "github.com", false },
        { "gitee", "Gitee", "gitee.com", false },
        { "gitcode", "GitCode", "gitcode.com", false },
        { "gitlab", "GitLab", "gitlab.com", true },
        { "bitbucket", "Bitbucket", "bitbucket.org", false },
        { "codeberg", "Codeberg", "codeberg.org", false },
        { nullptr, nullptr, nullptr, false }
    };
    return kProviders;
}

const RepoProviderInfo *findRepoProvider(const QString &key)
{
    const QString k = key.trimmed().toLower();
    for (const RepoProviderInfo *p = repoProviders(); p->key; ++p) {
        if (k == QLatin1String(p->key))
            return p;
    }
    return nullptr;
}

const RepoProviderInfo *findRepoProviderByHost(const QString &host)
{
    const QString h = host.trimmed().toLower();
    for (const RepoProviderInfo *p = repoProviders(); p->key; ++p) {
        if (h == QLatin1String(p->host))
            return p;
    }
    return nullptr;
}

QString repoDirectiveAttr(const QString &attrs, const QString &name)
{
    const QRegularExpression re(QStringLiteral(
        "(?:^|\\s)%1\\s*=\\s*(?:\"([^\"]+)\"|'([^']+)'|([^\\s}]+))")
        .arg(QRegularExpression::escape(name)));
    const QRegularExpressionMatch m = re.match(attrs);
    if (!m.hasMatch())
        return QString();
    QString value = m.captured(1);
    if (value.isEmpty())
        value = m.captured(2);
    if (value.isEmpty())
        value = m.captured(3);
    return value.trimmed();
}

bool parseRepoDirective(const QString &line, QString *provider, QString *repo, QString *host)
{
    static const QRegularExpression re(QStringLiteral("^::([A-Za-z][A-Za-z0-9]*)\\s*\\{([\\s\\S]*)\\}$"));
    const QRegularExpressionMatch m = re.match(line.trimmed());
    if (!m.hasMatch())
        return false;
    const QString directive = m.captured(1).toLower();
    static const QSet<QString> allowed = {
        QStringLiteral("github"), QStringLiteral("gitee"), QStringLiteral("gitcode"),
        QStringLiteral("gitlab"), QStringLiteral("bitbucket"), QStringLiteral("codeberg"),
        QStringLiteral("repo")
    };
    if (!allowed.contains(directive))
        return false;

    const QString attrs = m.captured(2);
    QString raw = repoDirectiveAttr(attrs, QStringLiteral("repo"));
    if (raw.isEmpty())
        raw = repoDirectiveAttr(attrs, QStringLiteral("url"));
    if (raw.isEmpty())
        return false;

    QString rawHost;
    QString rawPath;
    const QString lower = raw.toLower();
    if (lower.startsWith(QLatin1String("git@"))) {
        static const QRegularExpression gitRe(QStringLiteral("^git@([^/:]+)[/:](.+)$"));
        const QRegularExpressionMatch gm = gitRe.match(raw);
        if (!gm.hasMatch())
            return false;
        rawHost = gm.captured(1).toLower();
        rawPath = gm.captured(2);
    } else if (lower.startsWith(QLatin1String("http://"))
               || lower.startsWith(QLatin1String("https://"))) {
        QUrl url(raw);
        if (!url.isValid() || url.host().isEmpty())
            return false;
        rawHost = url.host().toLower();
        if (rawHost.startsWith(QLatin1String("www.")))
            rawHost.remove(0, 4);
        rawPath = url.path();
    } else {
        const int slash = raw.indexOf(QLatin1Char('/'));
        if (slash > 0 && findRepoProviderByHost(raw.left(slash))) {
            rawHost = raw.left(slash).toLower();
            rawPath = raw.mid(slash + 1);
        } else {
            rawPath = raw;
        }
    }
    while (rawPath.startsWith(QLatin1Char('/')))
        rawPath.remove(0, 1);
    while (rawPath.endsWith(QLatin1Char('/')))
        rawPath.chop(1);
    if (rawPath.endsWith(QLatin1String(".git"), Qt::CaseInsensitive))
        rawPath.chop(4);
    if (rawPath.isEmpty())
        return false;

    const QStringList segments = rawPath.split(QLatin1Char('/'), Qt::SkipEmptyParts);
    if (segments.size() < 2)
        return false;
    static const QRegularExpression segRe(QStringLiteral("^[A-Za-z0-9_.-]+$"));
    for (const QString &seg : segments) {
        if (seg == QLatin1String(".") || seg == QLatin1String("..") || !segRe.match(seg).hasMatch())
            return false;
    }

    QString providerKey;
    QString hostValue = rawHost;
    const RepoProviderInfo *meta = nullptr;
    if (!rawHost.isEmpty()) {
        meta = findRepoProviderByHost(rawHost);
        if (meta) {
            providerKey = QLatin1String(meta->key);
        } else {
            providerKey = QStringLiteral("git");
            hostValue = rawHost;
        }
    } else {
        const QString explicitProvider = repoDirectiveAttr(attrs, QStringLiteral("provider"));
        const QString explicitHost = repoDirectiveAttr(attrs, QStringLiteral("host"));
        const QString hint = !explicitProvider.isEmpty() ? explicitProvider : explicitHost;
        if (!hint.isEmpty()) {
            meta = findRepoProvider(hint);
            if (!meta)
                meta = findRepoProviderByHost(hint);
            if (meta) {
                providerKey = QLatin1String(meta->key);
            } else if (hint.contains(QLatin1Char('.'))) {
                providerKey = QStringLiteral("git");
                hostValue = hint.toLower();
            }
        }
        if (providerKey.isEmpty()) {
            if (directive != QLatin1String("repo"))
                providerKey = directive;
            else
                providerKey = QStringLiteral("github");
            meta = findRepoProvider(providerKey);
        }
    }
    if (providerKey != QLatin1String("git")) {
        if (!meta)
            meta = findRepoProvider(providerKey);
        const bool nested = meta ? meta->nested : false;
        if (!nested && segments.size() != 2)
            return false;
        if (hostValue.isEmpty() && meta)
            hostValue = QLatin1String(meta->host);
    } else if (hostValue.isEmpty()) {
        return false;
    }

    if (provider)
        *provider = providerKey;
    if (repo)
        *repo = segments.join(QLatin1Char('/'));
    if (host)
        *host = hostValue;
    return true;
}

bool parseAdmonitionOpener(const QString &line, QString *type, QString *label)
{
    const QString t = line.trimmed();
    if (!t.startsWith(QLatin1String(":::")) || t.startsWith(QLatin1String("::::")))
        return false;
    QString rest = t.mid(3).trimmed();
    static const QRegularExpression typeRe(QStringLiteral("^([A-Za-z]+)"));
    const QRegularExpressionMatch tm = typeRe.match(rest);
    if (!tm.hasMatch())
        return false;
    const QString kind = tm.captured(1).toLower();
    static const QSet<QString> allowed = {
        QStringLiteral("note"), QStringLiteral("tip"), QStringLiteral("important"),
        QStringLiteral("warning"), QStringLiteral("caution")
    };
    if (!allowed.contains(kind))
        return false;
    rest = rest.mid(tm.capturedLength()).trimmed();

    QString text;
    while (!rest.isEmpty()) {
        if (rest.startsWith(QLatin1Char('['))) {
            const int end = rest.indexOf(QLatin1Char(']'));
            if (end < 0)
                return false;
            if (text.isEmpty())
                text = rest.mid(1, end - 1).trimmed();
            rest = rest.mid(end + 1).trimmed();
        } else if (rest.startsWith(QLatin1Char('{'))) {
            const int end = rest.indexOf(QLatin1Char('}'));
            if (end < 0)
                return false;
            rest = rest.mid(end + 1).trimmed();
        } else {
            return false;
        }
    }
    if (type)
        *type = kind;
    if (label)
        *label = text;
    return true;
}

QString admonitionColor(const QString &type)
{
    if (type == QLatin1String("tip")) return QStringLiteral("#14b8a6");
    if (type == QLatin1String("important")) return QStringLiteral("#a855f7");
    if (type == QLatin1String("warning")) return QStringLiteral("#d97706");
    if (type == QLatin1String("caution")) return QStringLiteral("#dc2626");
    return QStringLiteral("#3b82f6"); // note
}

QString admonitionIcon(const QString &type)
{
    if (type == QLatin1String("tip")) return QStringLiteral("💡");
    if (type == QLatin1String("important")) return QStringLiteral("❗");
    if (type == QLatin1String("warning")) return QStringLiteral("⚠️");
    if (type == QLatin1String("caution")) return QStringLiteral("🛑");
    return QStringLiteral("ℹ️");
}

bool parseHexColor(const QString &s, int *r, int *g, int *b)
{
    QString hex = s.trimmed();
    if (hex.startsWith(QLatin1Char('#')))
        hex.remove(0, 1);
    if (hex.size() == 3) {
        hex = QStringLiteral("%1%1%2%2%3%3")
                  .arg(hex.at(0)).arg(hex.at(1)).arg(hex.at(2));
    }
    if (hex.size() != 6)
        return false;
    bool ok = false;
    const int value = hex.toInt(&ok, 16);
    if (!ok)
        return false;
    *r = (value >> 16) & 0xff;
    *g = (value >> 8) & 0xff;
    *b = value & 0xff;
    return true;
}

QString mixHexColor(const QString &top, const QString &bottom, double alpha,
                    const QString &fallback)
{
    int tr, tg, tb, br, bg, bb;
    if (!parseHexColor(top, &tr, &tg, &tb) || !parseHexColor(bottom, &br, &bg, &bb))
        return fallback;
    const auto channel = [alpha](int a, int b) {
        return qBound(0, qRound(a * alpha + b * (1.0 - alpha)), 255);
    };
    return QStringLiteral("#%1%2%3")
        .arg(QString::number(channel(tr, br), 16).rightJustified(2, QLatin1Char('0')),
             QString::number(channel(tg, bg), 16).rightJustified(2, QLatin1Char('0')),
             QString::number(channel(tb, bb), 16).rightJustified(2, QLatin1Char('0')));
}

bool startsNewBlock(const QString &raw)
{
    const QString t = raw.trimmed();
    if (t.isEmpty())
        return true;
    if (t.startsWith(QLatin1String("```")))
        return true;
    if (t.startsWith(QLatin1Char('#')))
        return true;
    if (isHorizontalRule(t))
        return true;
    if (t.startsWith(QLatin1Char('>')))
        return true;
    if (parseRepoDirective(t, nullptr, nullptr, nullptr) || parseAdmonitionOpener(t, nullptr, nullptr))
        return true;
    int d;
    bool ordered;
    QString content;
    if (isListItem(raw, &d, &ordered, &content))
        return true;
    if (isRawHtmlBlockStart(t))
        return true;
    return false;
}

QStringList splitRow(const QString &line)
{
    QString t = line.trimmed();
    if (t.startsWith(QLatin1Char('|')))
        t.remove(0, 1);
    if (t.endsWith(QLatin1Char('|')))
        t.chop(1);
    QStringList cells = t.split(QLatin1Char('|'));
    for (QString &c : cells)
        c = c.trimmed();
    return cells;
}

QString buildToc(const QStringList &lines, const RenderTheme &theme)
{
    static const QRegularExpression reHeading(QStringLiteral("^(#{1,6})\\s+(.+)$"));
    QString out;
    int index = 0;
    bool inFence = false;
    for (const QString &line : lines) {
        const QString trimmed = line.trimmed();
        if (trimmed.startsWith(QLatin1String("```"))) {
            inFence = !inFence;
            continue;
        }
        if (inFence)
            continue;
        const QRegularExpressionMatch m = reHeading.match(trimmed);
        if (!m.hasMatch())
            continue;
        ++index;
        const int level = m.captured(1).size();
        QString title = m.captured(2).trimmed();
        title.remove(QRegularExpression(QStringLiteral("\\s*#+\\s*$")));
        out += QStringLiteral("<p style=\"margin:2px 0 2px %1px;\">"
                              "<a href=\"#h-%2\" style=\"color:%3; text-decoration:none;\">%4</a></p>")
                   .arg(QString::number((level - 1) * 18), QString::number(index),
                        theme.fg, escapeHtml(title));
    }
    return out;
}

QString texReadGroup(const QString &src, int &pos);

QString texReadArgument(const QString &src, int &pos)
{
    while (pos < src.size() && src.at(pos).isSpace())
        ++pos;
    if (pos >= src.size())
        return QString();
    if (src.at(pos) == QLatin1Char('{'))
        return texReadGroup(src, pos);
    if (src.at(pos) == QLatin1Char('\\')) {
        int start = pos++;
        while (pos < src.size() && src.at(pos).isLetter())
            ++pos;
        const QString command = src.mid(start, pos - start);
        return command;
    }
    return QString(src.at(pos++));
}

QString texReadGroup(const QString &src, int &pos)
{
    if (pos >= src.size() || src.at(pos) != QLatin1Char('{'))
        return texReadArgument(src, pos);
    ++pos;
    int depth = 1;
    int start = pos;
    while (pos < src.size() && depth > 0) {
        if (src.at(pos) == QLatin1Char('{'))
            ++depth;
        else if (src.at(pos) == QLatin1Char('}'))
            --depth;
        if (depth > 0)
            ++pos;
    }
    const QString inner = src.mid(start, pos - start);
    ++pos; // closing brace
    return inner;
}

QString texSymbol(const QString &command)
{
    static const QHash<QString, QString> symbols = {
        {QStringLiteral("alpha"), QStringLiteral("α")}, {QStringLiteral("beta"), QStringLiteral("β")},
        {QStringLiteral("gamma"), QStringLiteral("γ")}, {QStringLiteral("delta"), QStringLiteral("δ")},
        {QStringLiteral("epsilon"), QStringLiteral("ε")}, {QStringLiteral("varepsilon"), QStringLiteral("ε")},
        {QStringLiteral("zeta"), QStringLiteral("ζ")}, {QStringLiteral("eta"), QStringLiteral("η")},
        {QStringLiteral("theta"), QStringLiteral("θ")}, {QStringLiteral("lambda"), QStringLiteral("λ")},
        {QStringLiteral("mu"), QStringLiteral("μ")}, {QStringLiteral("nu"), QStringLiteral("ν")},
        {QStringLiteral("xi"), QStringLiteral("ξ")}, {QStringLiteral("pi"), QStringLiteral("π")},
        {QStringLiteral("rho"), QStringLiteral("ρ")}, {QStringLiteral("sigma"), QStringLiteral("σ")},
        {QStringLiteral("tau"), QStringLiteral("τ")}, {QStringLiteral("phi"), QStringLiteral("φ")},
        {QStringLiteral("varphi"), QStringLiteral("φ")}, {QStringLiteral("chi"), QStringLiteral("χ")},
        {QStringLiteral("psi"), QStringLiteral("ψ")}, {QStringLiteral("omega"), QStringLiteral("ω")},
        {QStringLiteral("Gamma"), QStringLiteral("Γ")}, {QStringLiteral("Delta"), QStringLiteral("Δ")},
        {QStringLiteral("Theta"), QStringLiteral("Θ")}, {QStringLiteral("Lambda"), QStringLiteral("Λ")},
        {QStringLiteral("Pi"), QStringLiteral("Π")}, {QStringLiteral("Sigma"), QStringLiteral("Σ")},
        {QStringLiteral("Phi"), QStringLiteral("Φ")}, {QStringLiteral("Psi"), QStringLiteral("Ψ")},
        {QStringLiteral("Omega"), QStringLiteral("Ω")}, {QStringLiteral("pm"), QStringLiteral("±")},
        {QStringLiteral("mp"), QStringLiteral("∓")}, {QStringLiteral("times"), QStringLiteral("×")},
        {QStringLiteral("div"), QStringLiteral("÷")}, {QStringLiteral("cdot"), QStringLiteral("·")},
        {QStringLiteral("leq"), QStringLiteral("≤")}, {QStringLiteral("le"), QStringLiteral("≤")},
        {QStringLiteral("geq"), QStringLiteral("≥")}, {QStringLiteral("ge"), QStringLiteral("≥")},
        {QStringLiteral("neq"), QStringLiteral("≠")}, {QStringLiteral("approx"), QStringLiteral("≈")},
        {QStringLiteral("equiv"), QStringLiteral("≡")}, {QStringLiteral("infty"), QStringLiteral("∞")},
        {QStringLiteral("sum"), QStringLiteral("∑")}, {QStringLiteral("prod"), QStringLiteral("∏")},
        {QStringLiteral("int"), QStringLiteral("∫")}, {QStringLiteral("oint"), QStringLiteral("∮")},
        {QStringLiteral("partial"), QStringLiteral("∂")}, {QStringLiteral("nabla"), QStringLiteral("∇")},
        {QStringLiteral("forall"), QStringLiteral("∀")}, {QStringLiteral("exists"), QStringLiteral("∃")},
        {QStringLiteral("in"), QStringLiteral("∈")}, {QStringLiteral("notin"), QStringLiteral("∉")},
        {QStringLiteral("subset"), QStringLiteral("⊂")}, {QStringLiteral("supset"), QStringLiteral("⊃")},
        {QStringLiteral("cup"), QStringLiteral("∪")}, {QStringLiteral("cap"), QStringLiteral("∩")},
        {QStringLiteral("to"), QStringLiteral("→")}, {QStringLiteral("rightarrow"), QStringLiteral("→")},
        {QStringLiteral("leftarrow"), QStringLiteral("←")}, {QStringLiteral("Rightarrow"), QStringLiteral("⇒")},
        {QStringLiteral("Leftarrow"), QStringLiteral("⇐")}, {QStringLiteral("leftrightarrow"), QStringLiteral("↔")},
        {QStringLiteral("ldots"), QStringLiteral("…")}, {QStringLiteral("cdots"), QStringLiteral("⋯")},
        {QStringLiteral("degree"), QStringLiteral("°")}, {QStringLiteral("prime"), QStringLiteral("′")},
        {QStringLiteral("perp"), QStringLiteral("⊥")}, {QStringLiteral("parallel"), QStringLiteral("∥")},
        {QStringLiteral("angle"), QStringLiteral("∠")}, {QStringLiteral("triangle"), QStringLiteral("△")},
        {QStringLiteral("circ"), QStringLiteral("∘")}, {QStringLiteral("star"), QStringLiteral("★")},
        {QStringLiteral("hbar"), QStringLiteral("ℏ")}, {QStringLiteral("ell"), QStringLiteral("ℓ")},
        {QStringLiteral("Re"), QStringLiteral("ℜ")}, {QStringLiteral("Im"), QStringLiteral("ℑ")},
        {QStringLiteral("aleph"), QStringLiteral("ℵ")}, {QStringLiteral("emptyset"), QStringLiteral("∅")},
        {QStringLiteral("varnothing"), QStringLiteral("∅")}, {QStringLiteral("neg"), QStringLiteral("¬")},
        {QStringLiteral("land"), QStringLiteral("∧")}, {QStringLiteral("lor"), QStringLiteral("∨")},
    };
    return symbols.value(command);
}

QString texToHtml(const QString &src);

QString texCommand(const QString &name, const QString &src, int &pos)
{
    if (name == QLatin1String("frac") || name == QLatin1String("dfrac") || name == QLatin1String("tfrac")) {
        const QString a = texToHtml(texReadArgument(src, pos));
        const QString b = texToHtml(texReadArgument(src, pos));
        return QStringLiteral("<span style=\"white-space:nowrap;\">%1⁄%2</span>")
            .arg(a.size() > 1 ? QStringLiteral("(%1)").arg(a) : a,
                 b.size() > 1 ? QStringLiteral("(%1)").arg(b) : b);
    }
    if (name == QLatin1String("sqrt")) {
        const QString raw = texReadArgument(src, pos);
        QString body = texToHtml(raw);
        if (raw.contains(QLatin1Char(' ')) || raw.contains(QLatin1Char('+')) || raw.contains(QLatin1Char('-'))
            || raw.contains(QLatin1Char('/')) || raw.contains(QLatin1Char('*'))
            || raw.contains(QLatin1Char('=')) || raw.contains(QLatin1Char(',')))
            body = QStringLiteral("(%1)").arg(body);
        return QStringLiteral("√<span style=\"text-decoration:overline;\">%1</span>").arg(body);
    }
    if (name == QLatin1String("text") || name == QLatin1String("textrm") || name == QLatin1String("mbox")) {
        QString raw = texReadArgument(src, pos);
        return escapeHtml(raw);
    }
    if (name == QLatin1String("mathbf") || name == QLatin1String("textbf"))
        return QStringLiteral("<b>%1</b>").arg(texToHtml(texReadArgument(src, pos)));
    if (name == QLatin1String("mathrm") || name == QLatin1String("operatorname"))
        return texToHtml(texReadArgument(src, pos));
    if (name == QLatin1String("mathit"))
        return QStringLiteral("<i>%1</i>").arg(texToHtml(texReadArgument(src, pos)));
    if (name == QLatin1String("overline") || name == QLatin1String("bar"))
        return QStringLiteral("<span style=\"text-decoration:overline;\">%1</span>")
            .arg(texToHtml(texReadArgument(src, pos)));
    if (name == QLatin1String("underline"))
        return QStringLiteral("<u>%1</u>").arg(texToHtml(texReadArgument(src, pos)));
    if (name == QLatin1String("hat") || name == QLatin1String("vec") || name == QLatin1String("tilde")) {
        const QString base = texToHtml(texReadArgument(src, pos));
        const QString mark = name == QLatin1String("hat") ? QStringLiteral("^")
                             : name == QLatin1String("vec") ? QStringLiteral("→")
                                                            : QStringLiteral("~");
        return QStringLiteral("%1<span style=\"font-size:70%;\">%2</span>").arg(base, mark);
    }
    if (name == QLatin1String("left") || name == QLatin1String("right")) {
        while (pos < src.size() && src.at(pos).isSpace())
            ++pos;
        if (pos < src.size() && src.at(pos) == QLatin1Char('\\')) {
            int start = pos++;
            if (pos < src.size() && src.at(pos).isLetter()) {
                while (pos < src.size() && src.at(pos).isLetter())
                    ++pos;
            } else if (pos < src.size()) {
                ++pos;
            }
            const QString delim = src.mid(start, pos - start);
            if (delim == QLatin1String("\\langle")) return QStringLiteral("⟨");
            if (delim == QLatin1String("\\rangle")) return QStringLiteral("⟩");
            if (delim == QLatin1String("\\lvert")) return QStringLiteral("|");
            if (delim == QLatin1String("\\rvert")) return QStringLiteral("|");
            if (delim == QLatin1String("\\{")) return QStringLiteral("{");
            if (delim == QLatin1String("\\}")) return QStringLiteral("}");
            if (delim == QLatin1String("\\|")) return QStringLiteral("‖");
            return QString();
        }
        if (pos < src.size()) {
            const QChar c = src.at(pos++);
            if (c == QLatin1Char('.')) return QString();
            if (c == QLatin1Char('{')) return QStringLiteral("{");
            if (c == QLatin1Char('}')) return QStringLiteral("}");
            return escapeHtml(QString(c));
        }
        return QString();
    }
    if (name == QLatin1String("begin") || name == QLatin1String("end")) {
        texReadArgument(src, pos);
        return QString();
    }
    if (name == QLatin1String("quad")) return QStringLiteral("&nbsp;&nbsp;");
    if (name == QLatin1String("qquad")) return QStringLiteral("&nbsp;&nbsp;&nbsp;&nbsp;");
    if (name == QLatin1String(",") || name == QLatin1String(";") || name == QLatin1String(":")
        || name == QLatin1String("!") || name == QLatin1String(" "))
        return QStringLiteral("&nbsp;");
    if (name == QLatin1String("sin") || name == QLatin1String("cos") || name == QLatin1String("tan")
        || name == QLatin1String("cot") || name == QLatin1String("sec") || name == QLatin1String("csc")
        || name == QLatin1String("log") || name == QLatin1String("ln") || name == QLatin1String("lim")
        || name == QLatin1String("max") || name == QLatin1String("min") || name == QLatin1String("arg"))
        return QStringLiteral("<span style=\"font-family:serif;\">%1</span>").arg(name);
    if (name == QLatin1String("mathbb")) {
        QString a = texReadArgument(src, pos);
        if (a == QLatin1String("R")) return QStringLiteral("ℝ");
        if (a == QLatin1String("N")) return QStringLiteral("ℕ");
        if (a == QLatin1String("Z")) return QStringLiteral("ℤ");
        if (a == QLatin1String("Q")) return QStringLiteral("ℚ");
        if (a == QLatin1String("C")) return QStringLiteral("ℂ");
        return texToHtml(a);
    }
    const QString symbol = texSymbol(name);
    if (!symbol.isEmpty())
        return symbol;
    return QStringLiteral("<span style=\"color:#888;font-size:80%;\">\\%1</span>").arg(escapeHtml(name));
}

QString texToHtml(const QString &src)
{
    QString out;
    int pos = 0;
    while (pos < src.size()) {
        const QChar c = src.at(pos);
        if (c == QLatin1Char('\\')) {
            ++pos;
            if (pos < src.size() && src.at(pos) == QLatin1Char('\\')) {
                out += QStringLiteral("<br/>");
                ++pos;
                continue;
            }
            int start = pos;
            if (pos < src.size() && src.at(pos).isLetter()) {
                while (pos < src.size() && src.at(pos).isLetter())
                    ++pos;
            } else if (pos < src.size()) {
                ++pos; // single-character command such as \, \! \{ \}
            }
            const QString name = src.mid(start, pos - start);
            if (name.isEmpty()) {
                if (pos < src.size())
                    out += escapeHtml(QString(src.at(pos++)));
                continue;
            }
            out += texCommand(name, src, pos);
            continue;
        }
        if (c == QLatin1Char('^') || c == QLatin1Char('_')) {
            ++pos;
            const QString a = texToHtml(texReadArgument(src, pos));
            out += c == QLatin1Char('^') ? QStringLiteral("<sup>%1</sup>").arg(a)
                                         : QStringLiteral("<sub>%1</sub>").arg(a);
            continue;
        }
        if (c == QLatin1Char('{')) {
            const QString group = texReadGroup(src, pos);
            out += texToHtml(group);
            continue;
        }
        if (c == QLatin1Char('}')) {
            ++pos;
            continue;
        }
        if (c == QLatin1Char('&')) {
            out += QStringLiteral("&nbsp;");
            ++pos;
            continue;
        }
        if (c == QLatin1Char('~')) {
            out += QStringLiteral("&nbsp;");
            ++pos;
            continue;
        }
        if (c == QLatin1Char('$')) {
            ++pos;
            continue;
        }
        out += escapeHtml(QString(c));
        ++pos;
    }
    return out;
}

QString sanitizeInlineTag(const QString &tag)
{
    static const QRegularExpression reTag(
        QStringLiteral("^<\\s*(/?)\\s*([A-Za-z][A-Za-z0-9]*)([^>]*)>$"));
    const QRegularExpressionMatch m = reTag.match(tag.trimmed());
    if (!m.hasMatch())
        return QString();
    QString name = m.captured(2).toLower();
    const bool closing = m.captured(1) == QLatin1String("/");
    if (name == QLatin1String("strong")) name = QStringLiteral("b");
    if (name == QLatin1String("em")) name = QStringLiteral("i");
    if (name == QLatin1String("strike") || name == QLatin1String("del")) name = QStringLiteral("s");

    const QStringList simple = {QStringLiteral("b"), QStringLiteral("i"), QStringLiteral("u"),
                                QStringLiteral("s"), QStringLiteral("mark"), QStringLiteral("code"),
                                QStringLiteral("kbd"), QStringLiteral("sub"), QStringLiteral("sup"),
                                QStringLiteral("small")};
    if (simple.contains(name)) {
        if (closing)
            return name == QLatin1String("sub") || name == QLatin1String("sup")
                ? QStringLiteral("</%1>").arg(name)
                : QStringLiteral("</span>");
        if (name == QLatin1String("b"))
            return QStringLiteral("<span style=\"font-weight:bold;\">");
        if (name == QLatin1String("i"))
            return QStringLiteral("<span style=\"font-style:italic;\">");
        if (name == QLatin1String("u"))
            return QStringLiteral("<span style=\"text-decoration:underline;\">");
        if (name == QLatin1String("s"))
            return QStringLiteral("<span style=\"text-decoration:line-through;\">");
        if (name == QLatin1String("mark"))
            return QStringLiteral("<span style=\"background-color:#fff2a8;\">");
        if (name == QLatin1String("code") || name == QLatin1String("kbd"))
            return QStringLiteral("<span style=\"font-family:Consolas,'DejaVu Sans Mono',monospace;"
                                  "background-color:#f6f8fa;\">");
        if (name == QLatin1String("small"))
            return QStringLiteral("<span style=\"font-size:85%;\">");
        return QStringLiteral("<%1>").arg(name);
    }

    if (name == QLatin1String("br"))
        return QStringLiteral("<br/>");

    if (name == QLatin1String("span")) {
        if (closing)
            return QStringLiteral("</span>");
        const QString attrs = m.captured(3);
        static const QRegularExpression reStyle(
            QStringLiteral("style\\s*=\\s*([\"'])(.*?)\\1"),
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch sm = reStyle.match(attrs);
        QStringList safe;
        if (sm.hasMatch()) {
            const QStringList decls = sm.captured(2).split(QLatin1Char(';'), Qt::SkipEmptyParts);
            static const QRegularExpression reDecl(
                QStringLiteral("^\\s*(color|background-color)\\s*:\\s*(#[0-9a-fA-F]{3,8}|rgba?\\([^)]*\\)|[A-Za-z]+)\\s*$"),
                QRegularExpression::CaseInsensitiveOption);
            for (const QString &decl : decls) {
                const QRegularExpressionMatch dm = reDecl.match(decl);
                if (dm.hasMatch()) {
                    const QString value = dm.captured(2);
                    if (!value.contains(QStringLiteral("url"))
                        && !value.contains(QStringLiteral("expression")))
                        safe << QStringLiteral("%1:%2").arg(dm.captured(1).toLower(), value);
                }
            }
        }
        return safe.isEmpty() ? QStringLiteral("<span>")
                              : QStringLiteral("<span style=\"%1\">").arg(safe.join(QLatin1Char(';')));
    }

    if (name == QLatin1String("a")) {
        if (closing)
            return QStringLiteral("</a>");
        static const QRegularExpression reHref(
            QStringLiteral("href\\s*=\\s*([\"'])(.*?)\\1"),
            QRegularExpression::CaseInsensitiveOption);
        const QRegularExpressionMatch hm = reHref.match(m.captured(3));
        if (!hm.hasMatch())
            return QString();
        const QString href = hm.captured(2).trimmed();
        const QString lower = href.toLower();
        if (!(lower.startsWith(QLatin1String("http://")) || lower.startsWith(QLatin1String("https://"))
              || lower.startsWith(QLatin1String("mailto:")) || lower.startsWith(QLatin1Char('#'))
              || lower.startsWith(QLatin1String("../")) || lower.startsWith(QLatin1String("./"))))
            return QString();
        return QStringLiteral("<a href=\"%1\">").arg(escapeHtml(href));
    }
    return QString();
}

QString mathBlockHtml(const QString &tex, const RenderTheme &theme)
{
    const QString body = texToHtml(tex);
    return QStringLiteral("<div align=\"center\" style=\"margin:14px 0; font-family:Cambria Math,"
                          "'Times New Roman','Noto Serif CJK SC',serif; font-size:14pt; color:%1;\">%2</div>")
        .arg(theme.fg, body);
}

QString renderMermaid(const QString &code, const RenderTheme &theme)
{
    return MermaidRenderer::renderToHtml(code, theme);
}

} // namespace

MarkdownRenderer::MarkdownRenderer(const RenderTheme &theme)
    : m_theme(theme)
{
}

QString MarkdownRenderer::renderDocument(const QString &markdown, const QString &baseDir,
                                         bool printLayout) const
{
    QStringList lines = markdown.split(QLatin1Char('\n'));
    m_footnotes.clear();
    m_footnoteOrder.clear();
    static const QRegularExpression reFootnoteDef(
        QStringLiteral("^\\[\\^([^\\]]+)\\]:\\s*(.*)$"));
    for (int i = 0; i < lines.size(); ++i) {
        const QRegularExpressionMatch m = reFootnoteDef.match(lines.at(i).trimmed());
        if (m.hasMatch()) {
            m_footnotes.insert(m.captured(1), m.captured(2));
            lines[i].clear();
        }
    }

    // Strip a leading YAML front-matter block (leading blank lines allowed).
    int firstNonEmpty = 0;
    while (firstNonEmpty < lines.size() && lines.at(firstNonEmpty).trimmed().isEmpty())
        ++firstNonEmpty;
    if (firstNonEmpty < lines.size() && lines.at(firstNonEmpty).trimmed() == QLatin1String("---")) {
        for (int i = firstNonEmpty + 1; i < lines.size(); ++i) {
            if (lines.at(i).trimmed() == QLatin1String("---")) {
                lines = lines.mid(i + 1);
                break;
            }
        }
    }

    const QString body = renderBlocks(lines);
    QString columnBody = body;
    if (!m_footnoteOrder.isEmpty()) {
        columnBody += QStringLiteral("<div style=\"margin-top:28px; padding-top:10px; "
                                         "border-top:1px solid %1; color:%2; font-size:9.5pt;\">")
                              .arg(m_theme.border, m_theme.muted);
        for (int i = 0; i < m_footnoteOrder.size(); ++i) {
            const QString id = m_footnoteOrder.at(i);
            const QString bodyText = renderInline(m_footnotes.value(id));
            columnBody += QStringLiteral("<p style=\"margin:4px 0;\"><a name=\"fn-%1\"></a>"
                                             "<sup>%2</sup> %3</p>")
                                  .arg(escapeHtml(id), QString::number(i + 1), bodyText);
        }
        columnBody += QStringLiteral("</div>");
    }

    columnBody = QStringLiteral(
        "<table width=\"%1\" align=\"center\" border=\"0\" cellspacing=\"0\" cellpadding=\"0\">"
        "<tr><td>%2</td></tr></table>")
                     .arg(printLayout ? QStringLiteral("100%") : QStringLiteral("86%"), columnBody);
    QString head = QStringLiteral("<head><meta charset=\"utf-8\">");
    if (!baseDir.isEmpty()) {
        const QString url =
            QUrl::fromLocalFile(QDir(baseDir).absolutePath() + QLatin1Char('/')).toString();
        head += QStringLiteral("<base href=\"%1\">").arg(escapeHtml(url));
    }
    head += QStringLiteral("<style>img{max-width:100%;height:auto;}</style>");
    head += QStringLiteral("</head>");
    return QStringLiteral("<html>%1<body style=\"background-color:%2; color:%3; font-family:%4; "
                          "font-size:%5;\">%6</body></html>")
        .arg(head, m_theme.bg, m_theme.fg, m_theme.bodyFont,
             printLayout ? QStringLiteral("10.5pt") : QStringLiteral("12pt"), columnBody);
}

QString MarkdownRenderer::renderBlocks(const QStringList &lines, bool compact) const
{
    QString out;
    int i = 0;
    const int n = lines.size();

    int headingIndex = 0;
    while (i < n) {
        const QString raw = lines.at(i);
        const QString trimmed = raw.trimmed();

        if (trimmed.isEmpty()) {
            ++i;
            continue;
        }

        // ---- fenced code block --------------------------------------------
        if (trimmed.startsWith(QLatin1String("```"))) {
            const QString lang = trimmed.mid(3).trimmed();
            QString code;
            ++i;
            while (i < n && !lines.at(i).trimmed().startsWith(QLatin1String("```"))) {
                code += lines.at(i);
                code += QLatin1Char('\n');
                ++i;
            }
            if (i < n)
                ++i; // closing fence
            out += renderCodeBlock(lang, code);
            continue;
        }

        // ---- display math ---------------------------------------------------
        if (trimmed.startsWith(QLatin1String("$$"))) {
            QString math = trimmed;
            math.remove(0, 2);
            if (math.endsWith(QLatin1String("$$")) && math.size() >= 2) {
                math.chop(2);
                ++i;
            } else {
                ++i;
                while (i < n && lines.at(i).trimmed() != QLatin1String("$$")) {
                    if (!math.isEmpty())
                        math += QLatin1Char(' ');
                    math += lines.at(i).trimmed();
                    ++i;
                }
                if (i < n)
                    ++i;
            }
            out += mathBlockHtml(math.trimmed(), m_theme);
            continue;
        }

        // ---- extended directives (Fuwari / remark-directive style) ----------
        {
            QString repoProvider;
            QString repo;
            QString repoHost;
            if (parseRepoDirective(trimmed, &repoProvider, &repo, &repoHost)) {
                out += renderRepoCard(repoProvider, repo, repoHost);
                ++i;
                continue;
            }
            QString admType;
            QString admLabel;
            if (parseAdmonitionOpener(trimmed, &admType, &admLabel)) {
                int close = -1;
                bool inFence = false;
                for (int k = i + 1; k < n; ++k) {
                    const QString lt = lines.at(k).trimmed();
                    if (lt.startsWith(QLatin1String("```"))) {
                        inFence = !inFence;
                        continue;
                    }
                    if (!inFence && lt == QLatin1String(":::")) {
                        close = k;
                        break;
                    }
                }
                if (close >= 0) {
                    out += renderAdmonition(admType, admLabel,
                                            lines.mid(i + 1, close - i - 1));
                    i = close + 1;
                    continue;
                }
                // Unclosed directive line stays literal text instead of
                // swallowing the remainder of the document.
                const QString paraStyle = compact
                    ? QStringLiteral("margin:0 0 10px 0; line-height:165%;")
                    : QStringLiteral("margin:0 0 18px 0; line-height:165%;");
                out += QStringLiteral("<p style=\"%1\">%2</p>")
                           .arg(paraStyle, renderInline(trimmed));
                ++i;
                continue;
            }
        }

        // ---- table of contents ---------------------------------------------
        if (trimmed.compare(QLatin1String("[TOC]"), Qt::CaseInsensitive) == 0
            || trimmed.compare(QLatin1String("[[TOC]]"), Qt::CaseInsensitive) == 0) {
            out += QStringLiteral("<div style=\"margin:4px 0 20px 0;\">");
            const QString toc = buildToc(lines, m_theme);
            out += toc.isEmpty() ? QStringLiteral("<span style=\"color:%1;\">（文档中还没有标题）</span>").arg(m_theme.muted)
                                 : toc;
            out += QStringLiteral("</div>");
            ++i;
            continue;
        }

        // ---- heading --------------------------------------------------------
        static const QRegularExpression reHeading(QStringLiteral("^(#{1,6})\\s+(.*)$"));
        const QRegularExpressionMatch heading = reHeading.match(trimmed);
        if (heading.hasMatch()) {
            const int level = heading.captured(1).size();
            const QString text = renderInline(heading.captured(2));
            const bool major = level <= 2;
            const QString color = major ? m_theme.fg : m_theme.fg;
            ++headingIndex;
            out += QStringLiteral("<h%1 style=\"color:%2; margin:26px 0 10px 0;\">"
                                  "<a name=\"h-%4\"></a>%3</h%1>")
                       .arg(level)
                       .arg(color, text)
                       .arg(headingIndex);
            if (major) {
                out += QStringLiteral("<table width=\"100%\" border=\"0\" cellspacing=\"0\" "
                                      "cellpadding=\"0\" style=\"margin-bottom:14px;\">"
                                      "<tr><td height=\"1\" style=\"font-size:1px; line-height:1px; "
                                      "background-color:%1;\">&nbsp;</td></tr></table>")
                           .arg(m_theme.headingRule);
            }
            ++i;
            continue;
        }

        // ---- horizontal rule ------------------------------------------------
        if (isHorizontalRule(trimmed)) {
            out += QStringLiteral("<table border=\"0\" cellspacing=\"0\" cellpadding=\"0\" width=\"100%\" "
                                  "style=\"margin:16px 0;\"><tr><td height=\"1\" style=\"font-size:1px; "
                                  "line-height:1px; background-color:%1;\">&nbsp;</td></tr></table>")
                       .arg(m_theme.border);
            ++i;
            continue;
        }

        // ---- table ----------------------------------------------------------
        if (trimmed.contains(QLatin1Char('|')) && i + 1 < n && isTableSeparator(lines.at(i + 1))) {
            const QStringList header = splitRow(trimmed);
            QStringList rows;
            ++i; // move to separator
            ++i; // skip separator
            while (i < n && lines.at(i).trimmed().contains(QLatin1Char('|'))
                   && !lines.at(i).trimmed().isEmpty()) {
                rows << lines.at(i);
                ++i;
            }
            out += renderTable(header, rows);
            continue;
        }

        // ---- block quote ----------------------------------------------------
        if (trimmed.startsWith(QLatin1Char('>'))) {
            QStringList inner;
            while (i < n && lines.at(i).trimmed().startsWith(QLatin1Char('>'))) {
                QString t = lines.at(i).trimmed();
                t.remove(0, 1);
                if (t.startsWith(QLatin1Char(' ')))
                    t.remove(0, 1);
                inner << t;
                ++i;
            }
            out += renderQuote(inner);
            continue;
        }

        // ---- list -----------------------------------------------------------
        {
            int depth = 0;
            bool ordered = false;
            QString content;
            if (isListItem(raw, &depth, &ordered, &content)) {
                while (i < n && isListItem(lines.at(i), &depth, &ordered, &content)) {
                    QString body;
                    bool taskDone = false;
                    bool isTask = false;
                    if (content.startsWith(QLatin1String("[ ] "))) {
                        isTask = true;
                        content = content.mid(4);
                    } else if (content.startsWith(QLatin1String("[x] ")) || content.startsWith(QLatin1String("[X] "))) {
                        isTask = true;
                        taskDone = true;
                        content = content.mid(4);
                    }
                    if (isTask) {
                        body = (taskDone ? QStringLiteral("☑ ") : QStringLiteral("☐ "));
                        body += renderInline(content);
                    } else {
                        body = renderInline(content);
                    }

                    const QString marker = ordered
                        ? QStringLiteral("%1.").arg(0)
                        : QStringLiteral("•");
                    QString bulletColor = m_theme.accent;

                    if (ordered) {
                        // number the current item by counting from the start of this run
                        static const QRegularExpression reNum(QStringLiteral("^(\\s*)(\\d{1,3})[.)]"));
                        const QRegularExpressionMatch nm = reNum.match(lines.at(i));
                        const QString num = nm.hasMatch() ? nm.captured(2) : QStringLiteral("1");
                        out += QStringLiteral("<p style=\"margin:3px 0 3px %1px; text-indent:-14px; "
                                              "padding-left:14px;\"><span style=\"color:%2;\">%3.</span> %4</p>")
                                   .arg(QString::number(12 + depth * 20), bulletColor, num, body);
                    } else {
                        out += QStringLiteral("<p style=\"margin:3px 0 3px %1px; text-indent:-14px; "
                                              "padding-left:14px;\"><span style=\"color:%2;\">%3</span> %4</p>")
                                   .arg(QString::number(12 + depth * 20), bulletColor, marker, body);
                    }
                    ++i;
                }
                continue;
            }
        }

        // ---- raw HTML block -------------------------------------------------
        // CommonMark type 6: a line starting with a block-level tag opens a
        // block that runs until the next blank line. Passing it through is what
        // makes <h2 align="center"> / badge rows render (preview and PDF)
        // instead of appearing as escaped markup.
        if (isRawHtmlBlockStart(trimmed)) {
            QString block;
            while (i < n && !lines.at(i).trimmed().isEmpty()) {
                block += lines.at(i);
                block += QLatin1Char('\n');
                ++i;
            }
            out += QStringLiteral("<div>");
            out += sanitizeHtmlBlock(block);
            out += QStringLiteral("</div>");
            // Keep the blank-line separation Typora shows after raw HTML.
            out += QStringLiteral("<div style=\"font-size:6pt; line-height:6pt;\">&nbsp;</div>");
            continue;
        }

        // ---- paragraph ------------------------------------------------------
        QStringList para;
        while (i < n && !startsNewBlock(lines.at(i))) {
            para << lines.at(i);
            ++i;
        }
        QString text;
        for (int k = 0; k < para.size(); ++k) {
            QString lineText = para.at(k);
            const bool hardBreak = lineText.endsWith(QStringLiteral("  "));
            lineText = lineText.trimmed();
            text += renderInline(lineText);
            if (k + 1 < para.size())
                text += hardBreak ? QStringLiteral("<br/>") : QStringLiteral(" ");
        }
        const QString paragraphStyle = compact
            ? QStringLiteral("margin:0 0 10px 0; line-height:165%;")
            : QStringLiteral("margin:0 0 18px 0; line-height:165%;");
        out += QStringLiteral("<p style=\"%1\">%2</p>").arg(paragraphStyle, text);
    }

    return out;
}

QString MarkdownRenderer::renderInline(const QString &text) const
{
    QString input = text;
    input.remove(QRegularExpression(QStringLiteral("<!--[\\s\\S]*?-->")));

    // Whitelisted inline HTML: protect safe tags, escape everything else.
    QVector<QString> htmlTags;
    static const QRegularExpression reHtmlTag(QStringLiteral("<\\s*/?\\s*[A-Za-z][^>]*>"));
    QString htmlInput;
    int lastTagEnd = 0;
    QRegularExpressionMatchIterator tagIt = reHtmlTag.globalMatch(input);
    while (tagIt.hasNext()) {
        const QRegularExpressionMatch tm = tagIt.next();
        htmlInput += input.mid(lastTagEnd, tm.capturedStart() - lastTagEnd);
        const QString canonical = sanitizeInlineTag(tm.captured(0));
        if (canonical.isEmpty()) {
            htmlInput += tm.captured(0);
        } else {
            htmlTags.append(canonical);
            htmlInput += QStringLiteral("\u0003%1\u0003").arg(htmlTags.size() - 1);
        }
        lastTagEnd = tm.capturedEnd();
    }
    htmlInput += input.mid(lastTagEnd);
    QString s = escapeHtml(htmlInput);

    // 1. protect inline code spans
    QVector<QString> codeSpans;
    static const QRegularExpression reCode(QStringLiteral("`([^`\\n]+)`"));
    s = regexReplace(s, reCode, [&](const QRegularExpressionMatch &m) {
        codeSpans.append(m.captured(1));
        return QStringLiteral("\u0001%1\u0001").arg(codeSpans.size() - 1);
    });

    // 1.5 inline math (protect the generated HTML from later replacements)
    QVector<QString> mathSpans;
    static const QRegularExpression reInlineMath(QStringLiteral("(?<!\\\\)\\$([^$\\n]+)\\$"));
    s = regexReplace(s, reInlineMath, [&](const QRegularExpressionMatch &m) {
        mathSpans.append(texToHtml(m.captured(1)));
        return QStringLiteral("\u0002%1\u0002").arg(mathSpans.size() - 1);
    });

    // 1.6 footnote references
    static const QRegularExpression reFootnoteRef(QStringLiteral("\\[\\^([^\\]]+)\\]"));
    s = regexReplace(s, reFootnoteRef, [this](const QRegularExpressionMatch &m) {
        const QString id = m.captured(1);
        if (!m_footnotes.contains(id))
            return m.captured(0);
        if (!m_footnoteOrder.contains(id))
            m_footnoteOrder.append(id);
        return QStringLiteral("<sup><a href=\"#fn-%1\" style=\"color:%2;\">%3</a></sup>")
            .arg(escapeHtml(id), m_theme.link,
                 QString::number(m_footnoteOrder.indexOf(id) + 1));
    });

    // 2. images
    static const QRegularExpression reImage(
        QStringLiteral("!\\[([^\\]]*)\\]\\(([^)\\s]+)(?:\\s+&quot;[^&]*&quot;)?\\)"));
    s = regexReplace(s, reImage, [](const QRegularExpressionMatch &m) {
        return QStringLiteral("<img src=\"%1\" alt=\"%2\"/>").arg(m.captured(2), m.captured(1));
    });

    // 3. links
    static const QRegularExpression reLink(
        QStringLiteral("\\[([^\\]]+)\\]\\(([^)\\s]+)(?:\\s+&quot;[^&]*&quot;)?\\)"));
    s = regexReplace(s, reLink, [this](const QRegularExpressionMatch &m) {
        return QStringLiteral("<a href=\"%1\" style=\"color:%3;\">%2</a>").arg(m.captured(2), m.captured(1), m_theme.link);
    });

    // 3.5 highlight / superscript / subscript
    static const QRegularExpression reHighlight(QStringLiteral("==([^=]+)=="));
    s = regexReplace(s, reHighlight, [](const QRegularExpressionMatch &m) {
        return QStringLiteral("<span style=\"background-color:#fff2a8;\">%1</span>").arg(m.captured(1));
    });
    static const QRegularExpression reSup(QStringLiteral("\\^([^\\^\\n]+)\\^"));
    s = regexReplace(s, reSup, [](const QRegularExpressionMatch &m) {
        return QStringLiteral("<sup>%1</sup>").arg(m.captured(1));
    });
    static const QRegularExpression reSub(QStringLiteral("(?<!~~)~([^~\\n]+)~(?!~)"));
    s = regexReplace(s, reSub, [](const QRegularExpressionMatch &m) {
        return QStringLiteral("<sub>%1</sub>").arg(m.captured(1));
    });

    // 3.8 underline written as inline HTML, as Typora does
    static const QRegularExpression reUnderline(QStringLiteral("&lt;u&gt;(.+?)&lt;/u&gt;"));
    s = regexReplace(s, reUnderline, [](const QRegularExpressionMatch &m) {
        return QStringLiteral("<u>%1</u>").arg(m.captured(1));
    });

    // 4. bold
    static const QRegularExpression reBold(QStringLiteral("\\*\\*([^*]+)\\*\\*"));
    s = regexReplace(s, reBold, [](const QRegularExpressionMatch &m) {
        return QStringLiteral("<b>%1</b>").arg(m.captured(1));
    });
    static const QRegularExpression reBold2(QStringLiteral("__([^_]+)__"));
    s = regexReplace(s, reBold2, [](const QRegularExpressionMatch &m) {
        return QStringLiteral("<b>%1</b>").arg(m.captured(1));
    });

    // 5. italic
    static const QRegularExpression reItalic(QStringLiteral("\\*([^*\\n]+)\\*"));
    s = regexReplace(s, reItalic, [](const QRegularExpressionMatch &m) {
        return QStringLiteral("<i>%1</i>").arg(m.captured(1));
    });

    // 6. strikethrough
    static const QRegularExpression reStrike(QStringLiteral("~~([^~]+)~~"));
    s = regexReplace(s, reStrike, [](const QRegularExpressionMatch &m) {
        return QStringLiteral("<span style=\"text-decoration:line-through;\">%1</span>")
            .arg(m.captured(1));
    });

    // 7. restore inline code
    for (int idx = 0; idx < codeSpans.size(); ++idx) {
        const QString token = QStringLiteral("\u0001%1\u0001").arg(idx);
        const QString html = QStringLiteral(
            "<span style=\"font-family:%1; background-color:%2; color:%4;\">&nbsp;%3&nbsp;</span>")
            .arg(m_theme.monoFont, m_theme.codeBg, codeSpans.at(idx), m_theme.codeFg);
        s.replace(token, html);
    }

    // 8. restore inline math
    for (int idx = 0; idx < mathSpans.size(); ++idx) {
        const QString token = QStringLiteral("\u0002%1\u0002").arg(idx);
        s.replace(token, QStringLiteral("<span style=\"font-family:Cambria Math,'Times New Roman',serif;\">%1</span>")
                            .arg(mathSpans.at(idx)));
    }

    // 9. restore whitelisted inline HTML
    for (int idx = 0; idx < htmlTags.size(); ++idx) {
        const QString token = QStringLiteral("\u0003%1\u0003").arg(idx);
        s.replace(token, htmlTags.at(idx));
    }

    return s;
}

QString MarkdownRenderer::renderCodeBlock(const QString &lang, const QString &code) const
{
    if (lang.compare(QLatin1String("mermaid"), Qt::CaseInsensitive) == 0) {
        return renderMermaid(code, m_theme);
    }

    QString languageClass = lang.toLower();
    languageClass.remove(QRegularExpression(QStringLiteral("[^a-z0-9_+-]")));
    if (languageClass.isEmpty())
        languageClass = QStringLiteral("text");

    if (m_browserCodeBlocks) {
        // Browser/WebEngine export: emit the canonical <pre><code> shape so
        // highlight.js, Prism, MathJax and mermaid can recognise code blocks.
        QString codeText = escapeHtml(code);
        if (codeText.endsWith(QLatin1Char('\n')))
            codeText.chop(1);
        codeText.replace(QLatin1Char('\t'), QStringLiteral("    "));
        const QString label = lang.isEmpty()
            ? QString()
            : QStringLiteral("<span style=\"color:%1; font-size:8.5pt;\">%2</span>\n")
                  .arg(m_theme.muted, escapeHtml(lang));
        return QStringLiteral(
            "<table border=\"0\" cellspacing=\"0\" cellpadding=\"10\" width=\"100%\" "
            "style=\"background-color:%1; margin:12px 0;\"><tr><td>"
            "<pre style=\"margin:0; font-family:%3; font-size:9.5pt; color:%4; "
            "line-height:150%; white-space:pre-wrap;\">%2"
            "<code class=\"language-%5\">%6</code></pre></td></tr></table>")
            .arg(m_theme.codeBg, label, m_theme.monoFont, m_theme.codeFg,
                 languageClass, codeText);
    }

    // QTextDocument / PDF: use the compact table form. Qt's rich text table
    // keeps padding and page breaks predictable without a WebEngine.
    QString escaped = escapeHtml(code);
    if (escaped.endsWith(QLatin1Char('\n')))
        escaped.chop(1);
    escaped.replace(QLatin1Char('\t'), QStringLiteral("&nbsp;&nbsp;&nbsp;&nbsp;"));
    escaped.replace(QLatin1Char(' '), QStringLiteral("&nbsp;"));
    escaped.replace(QStringLiteral("\n"), QStringLiteral("<br/>"));

    const QString label = lang.isEmpty()
        ? QString()
        : QStringLiteral("<span style=\"color:%1; font-size:8.5pt;\">%2</span><br/>")
              .arg(m_theme.muted, escapeHtml(lang));

    return QStringLiteral(
        "<table border=\"0\" cellspacing=\"0\" cellpadding=\"10\" width=\"100%\" "
        "style=\"background-color:%1; margin:12px 0;\"><tr><td style=\"font-family:%2; "
        "font-size:9.5pt; color:%3;\">%4%5</td></tr></table>")
        .arg(m_theme.codeBg, m_theme.monoFont, m_theme.codeFg, label, escaped);
}

QString MarkdownRenderer::renderTable(const QStringList &header, const QStringList &rows) const
{
    int columns = header.size();
    for (const QString &row : rows)
        columns = qMax(columns, splitRow(row).size());
    if (columns <= 0)
        return QString();

    QVector<int> weights(columns, 6);
    // CJK glyphs are roughly twice as wide as Latin ones; without this a
    // Chinese header column ends up too narrow and wraps in the printed PDF.
    auto visualWidth = [](const QString &text) {
        int width = 0;
        for (const QChar ch : text)
            width += (ch.unicode() >= 0x2E80) ? 2 : 1;
        return width;
    };
    auto noteCell = [&](int index, const QString &cell) {
        if (index >= 0 && index < weights.size())
            weights[index] = qMax(weights[index], qMin(48, visualWidth(cell.trimmed())));
    };
    for (int c = 0; c < header.size(); ++c)
        noteCell(c, header.at(c));
    for (const QString &row : rows) {
        const QStringList cells = splitRow(row);
        for (int c = 0; c < cells.size(); ++c)
            noteCell(c, cells.at(c));
    }
    int total = 0;
    for (int w : weights)
        total += w;
    QVector<int> percent(columns, 0);
    int used = 0;
    const int floorPercent = columns <= 3 ? 15 : 10;
    for (int c = 0; c < columns; ++c) {
        percent[c] = qMax(floorPercent, qRound(double(weights.at(c)) / qMax(1, total) * 100.0));
        used += percent.at(c);
    }
    if (used != 100 && columns > 0)
        percent[columns - 1] = qMax(floorPercent, percent.at(columns - 1) + (100 - used));
    // Re-balance when the per-column minimums overshoot the page width.
    for (int c = 0; c < columns; ++c) {
        if (percent.at(c) >= floorPercent)
            continue;
        int donor = 0;
        for (int k = 1; k < columns; ++k) {
            if (percent.at(k) > percent.at(donor))
                donor = k;
        }
        if (donor == c || percent.at(donor) <= floorPercent)
            continue;
        const int deficit = floorPercent - percent.at(c);
        percent[donor] -= deficit;
        percent[c] += deficit;
    }

    // Qt's rich-text tables cannot take per-cell CSS borders, so reproduce the
    // Typora/Vditor grid the way HTML always did: a 1px cell spacing over a
    // border-coloured table background. Header cells get the same light grey
    // fill as the live preview.
    const QString headerBg = m_theme.codeBg;
    QString html = QStringLiteral(
        "<table border=\"0\" cellspacing=\"1\" cellpadding=\"6\" width=\"100%\" "
        "style=\"margin-top:10px; margin-bottom:14px;\" bgcolor=\"%1\">")
        .arg(m_theme.border);

    html += QStringLiteral("<tr>");
    for (int c = 0; c < header.size(); ++c) {
        html += QStringLiteral("<td width=\"%1%\" bgcolor=\"%2\"><b>%3</b></td>")
                    .arg(QString::number(percent.value(c)), headerBg, renderInline(header.at(c)));
    }
    html += QStringLiteral("</tr>");

    for (const QString &row : rows) {
        const QStringList cells = splitRow(row);
        html += QStringLiteral("<tr>");
        for (int c = 0; c < cells.size(); ++c) {
            html += QStringLiteral("<td width=\"%1%\" bgcolor=\"%2\">%3</td>")
                        .arg(QString::number(percent.value(c)), m_theme.bg, renderInline(cells.at(c)));
        }
        html += QStringLiteral("</tr>");
    }
    html += QStringLiteral("</table>");
    return html;
}

QString MarkdownRenderer::renderQuote(const QStringList &lines) const
{
    const QString inner = renderBlocks(lines);
    return QStringLiteral(
        "<table border=\"0\" cellspacing=\"0\" cellpadding=\"0\" width=\"100%\" "
        "style=\"margin:10px 0;\"><tr><td width=\"3\" style=\"background-color:%1;\"></td>"
        "<td style=\"padding-left:12px; color:%2;\">%3</td></tr></table>")
        .arg(m_theme.quoteBar, m_theme.muted, inner);
}

QString MarkdownRenderer::renderRepoCard(const QString &provider, const QString &repo,
                                         const QString &host) const
{
    const RepoProviderInfo *meta = findRepoProvider(provider);
    const QString providerName = meta ? QString::fromLatin1(meta->name) : provider;
    const QString linkHost = host.trimmed().isEmpty()
        ? (meta ? QString::fromLatin1(meta->host) : QStringLiteral("github.com"))
        : host.trimmed();
    const int slash = repo.indexOf(QLatin1Char('/'));
    const QString owner = slash > 0 ? repo.left(slash) : repo;
    const QString name = slash > 0 ? repo.mid(slash + 1) : QString();
    const QString cardBg = mixHexColor(QStringLiteral("#8c8c8c"), m_theme.bg, 0.08,
                                       QStringLiteral("#f6f8fa"));
    const QString cardBorder = mixHexColor(QStringLiteral("#8c8c8c"), m_theme.bg, 0.28,
                                           QStringLiteral("#d0d7de"));
    const QString cardClasses = provider == QLatin1String("github")
        ? QStringLiteral("card-github mw-github-card mw-repo-card mw-github-provider-card")
        : QStringLiteral("card-repo mw-repo-card mw-%1-card").arg(escapeHtml(provider));
    const QString url = QStringLiteral("https://%1/%2").arg(linkHost, escapeHtml(repo));
    const QString shownUrl = QStringLiteral("%1/%2").arg(escapeHtml(linkHost), escapeHtml(repo));
    return QStringLiteral(
        "<table class=\"%9\" data-repo=\"%1\" data-provider=\"%10\" data-host=\"%11\" "
        "border=\"0\" cellspacing=\"0\" cellpadding=\"0\" width=\"100%\" bgcolor=\"%2\" "
        "style=\"margin:14px 0; background-color:%2; border:1px solid %3; border-radius:10px;\">"
        "<tr><td style=\"padding:14px 16px;\">"
        "<p style=\"margin:0 0 6px 0; line-height:150%; color:%4; font-size:17px;\">"
        "<span style=\"color:%5; font-weight:400; font-size:15px;\">%6</span>"
        "<span style=\"color:%5; font-size:15px;\"> / </span>"
        "<b style=\"color:%4;\">%7</b>"
        "<span style=\"color:%5; font-size:12px; font-weight:400;\"> %12</span>"
        "</p>"
        "<p style=\"margin:0 0 8px 0; line-height:160%; color:%5; font-size:14px;\">"
        "%12 开源仓库，访问 <a href=\"%8\" style=\"color:%13; "
        "text-decoration:none;\">%14</a> 查看详情。</p>"
        "<p style=\"margin:0; line-height:150%; color:%5; font-size:12px;\">"
        "★ %12 Repository&nbsp;&nbsp;·&nbsp;&nbsp;%1</p>"
        "</td></tr></table>")
        .arg(escapeHtml(repo), cardBg, cardBorder, m_theme.fg, m_theme.muted,
             escapeHtml(owner), escapeHtml(name), url, cardClasses,
             escapeHtml(provider), escapeHtml(linkHost), escapeHtml(providerName),
             m_theme.link, shownUrl);
}

QString MarkdownRenderer::renderAdmonition(const QString &type, const QString &label,
                                           const QStringList &inner) const
{
    const QString color = admonitionColor(type);
    const QString icon = admonitionIcon(type);
    const QString bg = mixHexColor(color, m_theme.bg, 0.10, QStringLiteral("#f6f8fa"));
    const QString title = label.trimmed().isEmpty()
        ? type.toUpper()
        : renderInline(label.trimmed());
    QString innerHtml = renderBlocks(inner, true);
    if (innerHtml.trimmed().isEmpty()) {
        innerHtml = QStringLiteral("<p style=\"margin:0; line-height:165%; color:%1;\">&nbsp;</p>")
                        .arg(m_theme.muted);
    }
    return QStringLiteral(
        "<table class=\"admonition mw-admonition bdm-%1\" data-admonition=\"%1\" border=\"0\" "
        "cellspacing=\"0\" cellpadding=\"0\" width=\"100%\" bgcolor=\"%2\" "
        "style=\"margin:14px 0; background-color:%2; border-radius:8px;\"><tr>"
        "<td width=\"4\" bgcolor=\"%3\" style=\"width:4px; background-color:%3;\"></td>"
        "<td style=\"padding:12px 14px; color:%4;\">"
        "<p style=\"margin:0 0 8px 0; line-height:150%; color:%3; font-size:15px; "
        "font-weight:bold;\"><span style=\"color:%3;\">%5</span> %6</p>"
        "%7</td></tr></table>")
        .arg(type, bg, color, m_theme.fg, icon, title, innerHtml);
}

QStringList MarkdownRenderer::headingTexts(const QString &markdown, QVector<int> *levels)
{
    static const QRegularExpression re(QStringLiteral("^(#{1,6})\\s+(.+)$"));
    QStringList result;
    const QStringList lines = markdown.split(QLatin1Char('\n'));

    bool inFence = false;
    for (const QString &line : lines) {
        if (line.trimmed().startsWith(QLatin1String("```"))) {
            inFence = !inFence;
            continue;
        }
        if (inFence)
            continue;

        const QRegularExpressionMatch m = re.match(line);
        if (m.hasMatch()) {
            result << m.captured(2).trimmed();
            if (levels)
                levels->append(m.captured(1).size());
        }
    }
    return result;
}
