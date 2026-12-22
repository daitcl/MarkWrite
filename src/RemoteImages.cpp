#include "RemoteImages.h"

#include <QBuffer>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QImageReader>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRegularExpression>
#include <QTextDocument>
#include <QTimer>
#include <QUrl>

namespace {

struct CachedImage
{
    QImage image;
    QSize natural;
    bool attempted = false;
};

QHash<QString, CachedImage> &cache()
{
    static QHash<QString, CachedImage> store;
    return store;
}

QNetworkAccessManager *network()
{
    static QNetworkAccessManager *manager = nullptr;
    if (!manager) {
        manager = new QNetworkAccessManager;
        manager->setRedirectPolicy(QNetworkRequest::NoLessSafeRedirectPolicy);
    }
    return manager;
}

QStringList remoteSources(const QString &html)
{
    static const QRegularExpression re(QStringLiteral("<img[^>]*?src\\s*=\\s*([\"'])(.*?)\\1"),
                                       QRegularExpression::CaseInsensitiveOption);
    QStringList sources;
    QRegularExpressionMatchIterator it = re.globalMatch(html);
    while (it.hasNext()) {
        const QString src = it.next().captured(2).trimmed();
        if ((src.startsWith(QLatin1String("http://"), Qt::CaseInsensitive)
             || src.startsWith(QLatin1String("https://"), Qt::CaseInsensitive))
            && !sources.contains(src)) {
            sources << src;
        }
    }
    return sources;
}

bool looksLikeSvg(const QByteArray &data)
{
    return data.left(2048).toLower().contains("<svg");
}

QImage decode(const QByteArray &data, QSize *natural)
{
    QBuffer buffer;
    buffer.setData(data);
    buffer.open(QIODevice::ReadOnly);

    QImageReader reader(&buffer);
    reader.setDecideFormatFromContent(true);
    const QSize intrinsic = reader.size();

    QImage image;
    // Shields.io badges and most README decorations are SVG. Qt's SVG image
    // reader works through the qsvg plugin, but the bitmap it produces is tiny,
    // so oversample 4x and let ImageLayout pick the final point size.
    if (looksLikeSvg(data) && intrinsic.isValid() && !intrinsic.isEmpty()) {
        QSize target = intrinsic * 4;
        target.setWidth(qMin(target.width(), 4096));
        target.setHeight(qMin(target.height(), 4096));
        reader.setScaledSize(target);
        image = reader.read();
        if (!image.isNull() && natural)
            *natural = intrinsic;
    }
    if (image.isNull()) {
        buffer.seek(0);
        QImageReader fallback(&buffer);
        fallback.setDecideFormatFromContent(true);
        image = fallback.read();
        if (!image.isNull() && natural)
            *natural = intrinsic.isValid() && !intrinsic.isEmpty() ? intrinsic : image.size();
    }
    return image;
}

// Qt's SVG module ignores <clipPath> and uses its own font metrics, so
// shields.io badges lose the clipped edges and the label spills outside the
// rounded rectangle. The same endpoint serves a ready-made PNG when the path
// ends in .png, which Qt decodes exactly like a browser would.
QUrl downloadUrl(const QUrl &url)
{
    const QString host = url.host().toLower();
    if (!host.endsWith(QLatin1String("shields.io")))
        return url;

    QString path = url.path();
    if (path.endsWith(QLatin1String(".svg"), Qt::CaseInsensitive))
        path.chop(4);
    if (!path.endsWith(QLatin1String(".png"), Qt::CaseInsensitive))
        path += QLatin1String(".png");

    QUrl png = url;
    png.setPath(path);
    return png;
}

QByteArray download(const QUrl &url, int timeoutMs, bool *ok)
{
    *ok = false;
    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::NoLessSafeRedirectPolicy);
    request.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("MarkWrite/0.3"));

    QNetworkReply *reply = network()->get(request);
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        reply->abort();
        loop.quit();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(qMax(500, timeoutMs));
    loop.exec();
    if (timer.isActive())
        timer.stop();

    QByteArray data;
    if (reply->error() == QNetworkReply::NoError)
        data = reply->readAll();
    reply->deleteLater();
    *ok = !data.isEmpty();
    return data;
}

} // namespace

QHash<QString, QSize> RemoteImages::attach(QTextDocument *doc, const QString &html, int timeoutMs)
{
    QHash<QString, QSize> sizes;
    if (!doc)
        return sizes;

    const QStringList sources = remoteSources(html);
    if (sources.isEmpty())
        return sizes;

    QElapsedTimer clock;
    clock.start();
    for (const QString &src : sources) {
        CachedImage &entry = cache()[src];
        if (!entry.attempted) {
            const int remaining = timeoutMs - int(clock.elapsed());
            if (remaining <= 0)
                break;
            bool ok = false;
            const QByteArray data = download(downloadUrl(QUrl(src)), qMin(remaining, 8000), &ok);
            entry.attempted = true;
            if (ok) {
                QSize natural;
                entry.image = decode(data, &natural);
                if (!natural.isValid() || natural.isEmpty())
                    natural = entry.image.size();
                entry.natural = natural;
            }
        }
        if (entry.image.isNull())
            continue;
        doc->addResource(QTextDocument::ImageResource, QUrl(src), entry.image);
        sizes.insert(src, entry.natural);
    }
    return sizes;
}
