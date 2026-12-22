#include "ImageLayout.h"

#include <QDir>
#include <QHash>
#include <QImage>
#include <QImageReader>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTextImageFormat>
#include <QVector>

namespace {

QString localImagePath(const QString &name, const QUrl &baseUrl)
{
    if (name.startsWith(QLatin1String("data:"), Qt::CaseInsensitive))
        return QString();

    const QUrl url(name);
    if (url.isLocalFile())
        return QDir::cleanPath(url.toLocalFile());

    if (QDir::isAbsolutePath(name))
        return QDir::cleanPath(name);

    if (!baseUrl.isEmpty()) {
        const QUrl resolved = baseUrl.resolved(url);
        if (resolved.isLocalFile())
            return QDir::cleanPath(resolved.toLocalFile());
    }

    if (!baseUrl.isEmpty() && baseUrl.isLocalFile())
        return QDir::cleanPath(QDir(baseUrl.toLocalFile()).absoluteFilePath(name));
    return QDir::cleanPath(name);
}

QSize sizeFromDataUri(const QString &name)
{
    const int comma = name.indexOf(QLatin1Char(','));
    if (comma <= 0 || !name.startsWith(QLatin1String("data:"), Qt::CaseInsensitive))
        return QSize();
    const QString header = name.left(comma).toLower();
    const QString payload = name.mid(comma + 1);
    if (!header.contains(QLatin1String(";base64")))
        return QSize();
    const QImage image = QImage::fromData(QByteArray::fromBase64(payload.toLatin1()));
    return image.size();
}

} // namespace

QSize ImageLayout::naturalImageSize(const QString &name, const QUrl &baseUrl)
{
    if (name.isEmpty())
        return QSize();

    if (name.startsWith(QLatin1String("data:"), Qt::CaseInsensitive))
        return sizeFromDataUri(name);

    const QString path = localImagePath(name, baseUrl);
    if (path.isEmpty())
        return QSize();

    QImageReader reader(path);
    reader.setDecideFormatFromContent(true);
    if (reader.canRead())
        return reader.size();

    const QImage image(path);
    return image.size();
}

void ImageLayout::fitToWidth(QTextDocument *document, int availableWidth, const QUrl &baseUrl,
                             int availableHeight, const QHash<QString, QSize> *knownSizes)
{
    if (!document || availableWidth <= 0)
        return;

    struct Item
    {
        int position = 0;
        int length = 0;
        QTextImageFormat format;
        int width = 0;
        int height = 0;
    };

    QHash<QString, QSize> sizeCache;
    QVector<Item> items;

    for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
        for (QTextBlock::iterator it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid())
                continue;
            const QTextCharFormat charFormat = fragment.charFormat();
            if (!charFormat.isImageFormat())
                continue;

            QTextImageFormat image = charFormat.toImageFormat();
            if (image.name().isEmpty())
                continue;

            QSize natural = knownSizes ? knownSizes->value(image.name()) : QSize();
            if (!natural.isValid())
                natural = sizeCache.value(image.name());
            if (!natural.isValid()) {
                natural = naturalImageSize(image.name(), baseUrl);
                sizeCache.insert(image.name(), natural);
            }
            if (!natural.isValid() || natural.width() <= 0 || natural.height() <= 0)
                continue;

            // An explicit width in the HTML (`<img width="150">`, Typora's
            // badge/QR convention) is the author's intent: never upscale past
            // it, only shrink it when the column is narrower.
            QSize target = natural;
            if (image.width() > 0 && image.width() < natural.width()) {
                const int explicitWidth = qRound(image.width());
                const int explicitHeight = image.height() > 0
                    ? qRound(image.height())
                    : qMax(1, qRound(double(natural.height()) * explicitWidth / natural.width()));
                target = QSize(explicitWidth, explicitHeight);
            }

            double scale = 1.0;
            if (target.width() > availableWidth)
                scale = qMin(scale, double(availableWidth) / double(target.width()));
            if (availableHeight > 0 && target.height() * scale > availableHeight)
                scale = qMin(scale, double(availableHeight) / double(target.height()));

            const int fittedWidth = qMax(1, qRound(double(target.width()) * scale));
            const int fittedHeight = qMax(1, qRound(double(target.height()) * scale));

            if (qRound(image.width()) == fittedWidth && qRound(image.height()) == fittedHeight)
                continue;

            Item item;
            item.position = fragment.position();
            item.length = fragment.length();
            item.format = image;
            item.width = fittedWidth;
            item.height = fittedHeight;
            items.append(item);
        }
    }

    for (const Item &item : items) {
        QTextCursor cursor(document);
        cursor.setPosition(item.position);
        cursor.setPosition(item.position + item.length, QTextCursor::KeepAnchor);
        QTextImageFormat image = item.format;
        image.setWidth(item.width);
        image.setHeight(item.height);
        cursor.setCharFormat(image);
    }
}
