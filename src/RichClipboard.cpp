#include "RichClipboard.h"

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QTextDocument>

namespace {

QString plainTextFromHtml(const QString &html)
{
    QTextDocument document;
    document.setHtml(html);
    return document.toPlainText();
}

QString paddedOffset(qint64 value)
{
    return QString::number(value).rightJustified(10, QLatin1Char('0'));
}

QString htmlHeader(qint64 startHtml, qint64 endHtml, qint64 startFragment, qint64 endFragment)
{
    return QStringLiteral("Version:0.9\r\n"
                          "StartHTML:%1\r\n"
                          "EndHTML:%2\r\n"
                          "StartFragment:%3\r\n"
                          "EndFragment:%4\r\n")
        .arg(paddedOffset(startHtml), paddedOffset(endHtml),
             paddedOffset(startFragment), paddedOffset(endFragment));
}

#ifdef Q_OS_WIN
bool copyHtmlWin32(const QByteArray &cfHtml, const QString &plain)
{
    const UINT htmlFormat = RegisterClipboardFormatW(L"HTML Format");
    if (!htmlFormat || cfHtml.isEmpty())
        return false;

    for (int attempt = 0; attempt < 6; ++attempt) {
        if (!OpenClipboard(nullptr)) {
            Sleep(25);
            continue;
        }

        if (!EmptyClipboard()) {
            CloseClipboard();
            return false;
        }

        bool htmlSet = false;
        HGLOBAL htmlMemory = GlobalAlloc(GMEM_MOVEABLE, static_cast<SIZE_T>(cfHtml.size()));
        if (htmlMemory) {
            void *target = GlobalLock(htmlMemory);
            if (target) {
                memcpy(target, cfHtml.constData(), static_cast<size_t>(cfHtml.size()));
                GlobalUnlock(htmlMemory);
                if (SetClipboardData(htmlFormat, htmlMemory)) {
                    htmlSet = true;
                } else {
                    GlobalFree(htmlMemory);
                }
            } else {
                GlobalFree(htmlMemory);
            }
        }

        // 纯文本作为不支持 HTML 的编辑器回退；即使设置失败也不影响富文本。
        if (!plain.isEmpty()) {
            const size_t textBytes = static_cast<size_t>(plain.size() + 1) * sizeof(wchar_t);
            HGLOBAL textMemory = GlobalAlloc(GMEM_MOVEABLE, textBytes);
            if (textMemory) {
                void *target = GlobalLock(textMemory);
                if (target) {
                    memcpy(target, plain.utf16(), static_cast<size_t>(plain.size()) * sizeof(wchar_t));
                    static_cast<wchar_t *>(target)[plain.size()] = L'\0';
                    GlobalUnlock(textMemory);
                    if (SetClipboardData(CF_UNICODETEXT, textMemory))
                        textMemory = nullptr;
                }
                if (textMemory)
                    GlobalFree(textMemory);
            }
        }

        CloseClipboard();
        if (htmlSet)
            return true;
        Sleep(25);
    }
    return false;
}
#endif

} // namespace

QByteArray RichClipboard::cfHtml(const QString &html)
{
    const QByteArray fragment = html.toUtf8();
    if (fragment.isEmpty())
        return QByteArray();

    const QByteArray prefix =
        "<html><head><meta charset=\"utf-8\"></head><body><!--StartFragment-->";
    const QByteArray suffix = "<!--EndFragment--></body></html>";
    const QString placeholder = htmlHeader(0, 0, 0, 0);
    const qint64 headerSize = placeholder.toUtf8().size();
    const qint64 startFragment = headerSize + prefix.size();
    const qint64 endFragment = startFragment + fragment.size();
    const qint64 endHtml = endFragment + suffix.size();
    const QString header = htmlHeader(headerSize, endHtml, startFragment, endFragment);

    QByteArray payload = header.toUtf8();
    payload.append(prefix);
    payload.append(fragment);
    payload.append(suffix);
    return payload;
}

bool RichClipboard::copyHtml(const QString &html, const QString &plainFallback)
{
    if (html.isEmpty())
        return false;

    const QString plain = plainFallback.isEmpty() ? plainTextFromHtml(html) : plainFallback;

#ifdef Q_OS_WIN
    if (copyHtmlWin32(cfHtml(html), plain))
        return true;
#endif

    QMimeData *mime = new QMimeData;
    mime->setHtml(html);
    if (!plain.isEmpty())
        mime->setText(plain);
    QGuiApplication::clipboard()->setMimeData(mime);
    return true;
}
