#ifndef MARKDOWNHIGHLIGHTER_H
#define MARKDOWNHIGHLIGHTER_H

#include "Theme.h"

#include <QRegularExpression>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QVector>

class MarkdownHighlighter : public QSyntaxHighlighter
{
    Q_OBJECT

public:
    explicit MarkdownHighlighter(QTextDocument *parent = nullptr);

    void setTheme(const Theme &theme);
    void setLiveMode(bool enabled);
    bool liveMode() const { return m_liveMode; }
    void setActiveBlock(int blockNumber);

protected:
    void highlightBlock(const QString &text) override;

private:
    struct Rule
    {
        QRegularExpression pattern;
        QTextCharFormat format;
    };

    void rebuildRules();
    void highlightLiveBlock(const QString &text);
    QTextCharFormat hiddenFormat() const;
    QTextCharFormat headingLiveFormat(int level) const;
    void hide(int start, int length);
    void hidePreservingWidth(int start, int length);
    void style(int start, int length, const QTextCharFormat &format);

    Theme m_theme;
    QVector<Rule> m_rules;
    QTextCharFormat m_headingFormat;
    QTextCharFormat m_codeFenceFormat;
    QTextCharFormat m_quoteFormat;
    QTextCharFormat m_listFormat;
    QTextCharFormat m_inlineCodeFormat;
    bool m_liveMode = false;
    int m_activeBlock = -1;
};

#endif // MARKDOWNHIGHLIGHTER_H
