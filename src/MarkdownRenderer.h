#ifndef MARKDOWNRENDERER_H
#define MARKDOWNRENDERER_H

#include <QHash>
#include <QString>
#include <QStringList>
#include <QVector>

struct RenderTheme
{
    QString fg;
    QString bg;
    QString muted;
    QString accent;
    QString link;
    QString codeBg;
    QString codeFg;
    QString border;
    QString quoteBar;
    QString headingRule;
    QString bodyFont = QStringLiteral("'Segoe UI','Microsoft YaHei','PingFang SC',sans-serif");
    QString monoFont = QStringLiteral("'Cascadia Mono','Consolas','DejaVu Sans Mono',monospace");
};

class MarkdownRenderer
{
public:
    explicit MarkdownRenderer(const RenderTheme &theme = RenderTheme());

    // Full rich-text document (usable with QTextBrowser::setHtml and QTextDocument::print).
    // printLayout widens the text column and tightens typography for A4 output.
    QString renderDocument(const QString &markdown, const QString &baseDir = QString(),
                           bool printLayout = false) const;

    // Text of each heading in document order; levels receives 1..6.
    static QStringList headingTexts(const QString &markdown, QVector<int> *levels = nullptr);

    void setTheme(const RenderTheme &theme) { m_theme = theme; }
    const RenderTheme &theme() const { return m_theme; }

    // Emit canonical <pre><code> blocks for browser/WebEngine HTML.
    // QTextDocument preview and PDF keep the compact table representation.
    void setBrowserCodeBlocks(bool enabled) { m_browserCodeBlocks = enabled; }

private:
    QString renderBlocks(const QStringList &lines, bool compact = false) const;
    QString renderInline(const QString &text) const;
    QString renderCodeBlock(const QString &lang, const QString &code) const;
    QString renderTable(const QStringList &header, const QStringList &rows) const;
    QString renderQuote(const QStringList &lines) const;
    QString renderRepoCard(const QString &provider, const QString &repo,
                           const QString &host) const;
    QString renderAdmonition(const QString &type, const QString &label,
                             const QStringList &inner) const;

    RenderTheme m_theme;
    bool m_browserCodeBlocks = false;
    mutable QHash<QString, QString> m_footnotes;
    mutable QStringList m_footnoteOrder;
};

#endif // MARKDOWNRENDERER_H
