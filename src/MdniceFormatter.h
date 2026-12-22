#ifndef MDNICEFORMATTER_H
#define MDNICEFORMATTER_H

#include <QList>
#include <QString>
#include <QStringList>

// mdnice 风格公众号排版：把 Markdown 渲染成一份只带内联样式的 HTML。
// 公众号编辑器会丢弃 <style> 和外链 CSS，所以这里不生成样式表，
// 标题、正文、引用、代码块和图片都直接写 style / bgcolor。
struct MdniceTheme
{
    QString id;
    QString name;
    QString description;
    QString accent;
    QString link;
    QString text;
    QString muted;
    QString background;
    QString codeBg;
    QString codeText;
    QString quoteBg;
    QString border;
};

struct MdniceOptions
{
    QString themeId;
    QString accent;          // 空 = 使用主题自带主色；否则覆盖标题/引用/列表色
    QString fontFamily = QStringLiteral("sans"); // sans / serif / mono
    int fontScale = 2;       // 0..4：14 / 15 / 16 / 18 / 20 px
    QString codeTheme = QStringLiteral("dark"); // light / dark
    QString codeBg;          // 空 = 跟随 codeTheme；否则自定义代码块背景色
    QString codeText;        // 空 = 按代码块背景自动选择文字色；否则自定义
    bool convertExternalLinks = false; // 微信外链转文末引用
    bool embedLocalImages = true;
};

struct MdniceCodeColors
{
    QString background;
    QString text;
    bool dark = true;
};

class MdniceFormatter
{
public:
    enum Target {
        WeChat,  // 微信公众号：section 容器 + 适合公众号正文的字号
        Zhihu,   // 知乎：div 容器，保留标题层级和基础样式
        Generic  // 通用富文本片段
    };

    static QList<MdniceTheme> themes();
    static MdniceTheme themeById(const QString &id);
    static QString defaultThemeId();
    static QStringList codeThemes();
    // 解析代码块最终使用的背景/文字色；custom codeBg 会按亮度自动切换深/浅高亮配色。
    static MdniceCodeColors codeColors(const MdniceOptions &options);

    // 兼容旧调用：只传主题 id 时使用默认排版参数。
    static QString render(const QString &markdown, const QString &themeId,
                          const QString &baseDir = QString(),
                          Target target = WeChat,
                          bool embedLocalImages = true);

    static QString render(const QString &markdown, const MdniceOptions &options,
                          const QString &baseDir = QString(),
                          Target target = WeChat);

private:
    static QString renderBody(const QString &markdown, const MdniceTheme &theme,
                              const MdniceOptions &options, const QString &baseDir);
    static QString headingStyle(int level, const MdniceTheme &theme, int fontPx);
    static QString convertExternalLinks(const QString &body, const MdniceTheme &theme,
                                        int fontPx);
};

#endif // MDNICEFORMATTER_H
