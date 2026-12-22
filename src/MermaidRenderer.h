#ifndef MERMAIDRENDERER_H
#define MERMAIDRENDERER_H

#include <QString>

#include "MarkdownRenderer.h"

class MermaidRenderer
{
public:
    // Renders a flowchart to a cached PNG and returns an <img> block.
    static QString renderToHtml(const QString &code, const RenderTheme &theme);

    // Converts file:// image sources inside generated HTML to data: URIs so the
    // exported document is self-contained.
    static QString inlineImages(const QString &html);
};

#endif // MERMAIDRENDERER_H
