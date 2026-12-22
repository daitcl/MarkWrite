#ifndef THEME_H
#define THEME_H

#include <QString>
#include <QVector>

struct Theme
{
    QString name;    // internal id
    QString label;   // menu label
    bool dark = false;

    QString windowBg;
    QString editorBg;
    QString editorFg;
    QString gutterBg;
    QString gutterFg;
    QString currentLine;
    QString selectionBg;

    QString previewBg;
    QString previewFg;
    QString muted;
    QString accent;
    QString link;
    QString codeBg;
    QString codeFg;
    QString border;
    QString quoteBar;
    QString headingRule;

    QString bodyFont;
    QString monoFont;

    static QVector<Theme> all();
    static Theme byName(const QString &name);

    QString appStyleSheet() const;
};

#endif // THEME_H
