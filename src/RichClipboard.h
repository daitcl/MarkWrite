#ifndef RICHTCLIPBOARD_H
#define RICHTCLIPBOARD_H

#include <QByteArray>
#include <QString>

// 富文本剪贴板封装。公众号后台对 Windows CF_HTML 的识别比 Qt 的
// text/html 更稳定，因此优先写入原生 "HTML Format"，失败时回退 QMimeData。
namespace RichClipboard {

bool copyHtml(const QString &html, const QString &plainFallback = QString());

// 生成 Windows CF_HTML 负载，供测试校验偏移量。
QByteArray cfHtml(const QString &html);

} // namespace RichClipboard

#endif // RICHTCLIPBOARD_H
