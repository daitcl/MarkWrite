#include "MermaidRenderer.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFontMetricsF>
#include <QHash>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPolygonF>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <cmath>

namespace {

struct MermaidNode
{
    QString id;
    QString label;
    int shape = 0; // 0 rect, 1 diamond, 2 stadium, 3 circle
    int level = 0;
    QRectF rect;
};

struct MermaidEdge
{
    QString from;
    QString to;
    QString label;
};

struct Diagram
{
    QString direction = QStringLiteral("TD");
    QVector<MermaidNode> nodes;
    QVector<MermaidEdge> edges;
    bool supported = true;
};

MermaidNode *findNode(Diagram &diagram, const QString &id)
{
    for (auto &node : diagram.nodes) {
        if (node.id == id)
            return &node;
    }
    return nullptr;
}

const MermaidNode *findNode(const Diagram &diagram, const QString &id)
{
    for (const auto &node : diagram.nodes) {
        if (node.id == id)
            return &node;
    }
    return nullptr;
}

void addOrUpdateNode(Diagram &diagram, const QString &id, const QString &label, int shape)
{
    if (id.isEmpty())
        return;
    if (MermaidNode *node = findNode(diagram, id)) {
        if (!label.isEmpty())
            node->label = label;
        if (shape >= 0)
            node->shape = shape;
        return;
    }
    MermaidNode node;
    node.id = id;
    node.label = label.isEmpty() ? id : label;
    node.shape = shape < 0 ? 0 : shape;
    diagram.nodes.append(node);
}

Diagram parseFlowchart(const QString &code)
{
    Diagram diagram;
    static const QRegularExpression reShape(
        QStringLiteral("(\\w+)(?:\\[([^\\]]*)\\]|\\(\\(([^)]*)\\)\\)|\\(([^)]*)\\)|\\{([^}]*)\\})"));
    static const QRegularExpression reEdgeArrow(
        QStringLiteral("^(\\w+)\\s*(?:-->|->)\\s*\\|([^|]*)\\|\\s*(\\w+)$"));
    static const QRegularExpression reEdgeLabel(
        QStringLiteral("^(\\w+)\\s*--\\s+(.+?)\\s+-->\\s*(\\w+)$"));
    static const QRegularExpression reEdgePlain(
        QStringLiteral("^(\\w+)\\s*(?:-->|---|->)\\s*(\\w+)$"));

    auto noteShape = [&](const QRegularExpressionMatch &m) {
        QString label;
        int shape = 0;
        if (!m.captured(2).isNull()) {
            label = m.captured(2);
            shape = 0;
        } else if (!m.captured(3).isNull()) {
            label = m.captured(3);
            shape = 3;
        } else if (!m.captured(4).isNull()) {
            label = m.captured(4);
            shape = 2;
        } else if (!m.captured(5).isNull()) {
            label = m.captured(5);
            shape = 1;
        }
        addOrUpdateNode(diagram, m.captured(1), label, shape);
    };

    const QStringList lines = code.split(QLatin1Char('\n'));
    bool sawDiagramKeyword = false;
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1String("%%")))
            continue;
        if (line.startsWith(QLatin1String("flowchart")) || line.startsWith(QLatin1String("graph"))) {
            sawDiagramKeyword = true;
            const QStringList parts = line.split(QRegularExpression(QStringLiteral("\\s+")),
                                                 Qt::SkipEmptyParts);
            if (parts.size() > 1) {
                const QString d = parts.at(1);
                if (d == QLatin1String("LR") || d == QLatin1String("RL") || d == QLatin1String("TD")
                    || d == QLatin1String("TB") || d == QLatin1String("BT"))
                    diagram.direction = d;
            }
            continue;
        }
        if (!sawDiagramKeyword
            && (line.startsWith(QLatin1String("sequenceDiagram"))
                || line.startsWith(QLatin1String("classDiagram"))
                || line.startsWith(QLatin1String("stateDiagram"))
                || line.startsWith(QLatin1String("erDiagram"))
                || line.startsWith(QLatin1String("journey"))
                || line.startsWith(QLatin1String("gantt"))
                || line.startsWith(QLatin1String("pie"))
                || line.startsWith(QLatin1String("mindmap"))
                || line.startsWith(QLatin1String("timeline")))) {
            diagram.supported = false;
            return diagram;
        }

        for (const QString &rawStmt : line.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
            const QString statement = rawStmt.trimmed();
            if (statement.isEmpty())
                continue;

            // Record node definitions and strip their shapes for edge matching.
            QString normalized;
            int last = 0;
            QRegularExpressionMatchIterator shapes = reShape.globalMatch(statement);
            while (shapes.hasNext()) {
                const QRegularExpressionMatch sm = shapes.next();
                noteShape(sm);
                normalized += statement.mid(last, sm.capturedStart() - last) + sm.captured(1);
                last = sm.capturedEnd();
            }
            normalized += statement.mid(last);
            normalized = normalized.trimmed();
            if (normalized.isEmpty())
                continue;

            QRegularExpressionMatch m = reEdgeArrow.match(normalized);
            if (m.hasMatch()) {
                addOrUpdateNode(diagram, m.captured(1), QString(), -1);
                addOrUpdateNode(diagram, m.captured(3), QString(), -1);
                diagram.edges.append({m.captured(1), m.captured(3), m.captured(2)});
                continue;
            }
            m = reEdgeLabel.match(normalized);
            if (m.hasMatch()) {
                addOrUpdateNode(diagram, m.captured(1), QString(), -1);
                addOrUpdateNode(diagram, m.captured(3), QString(), -1);
                diagram.edges.append({m.captured(1), m.captured(3), m.captured(2)});
                continue;
            }
            m = reEdgePlain.match(normalized);
            if (m.hasMatch()) {
                addOrUpdateNode(diagram, m.captured(1), QString(), -1);
                addOrUpdateNode(diagram, m.captured(2), QString(), -1);
                diagram.edges.append({m.captured(1), m.captured(2), QString()});
                continue;
            }
        }
    }
    return diagram;
}

QString wrappedLabel(const QString &text, const QFontMetricsF &fm, qreal maxWidth, int *linesOut)
{
    if (fm.horizontalAdvance(text) <= maxWidth) {
        *linesOut = 1;
        return text;
    }
    QString first;
    QString second;
    qreal width = 0;
    for (const QChar c : text) {
        const qreal cw = fm.horizontalAdvance(c);
        if (width + cw > maxWidth && first.size() > 0 && second.isEmpty()) {
            second = c;
            width = cw;
        } else if (second.isEmpty()) {
            first += c;
            width += cw;
        } else {
            second += c;
        }
    }
    *linesOut = second.isEmpty() ? 1 : 2;
    return second.isEmpty() ? first : first + QLatin1Char('\n') + second;
}

QColor themeColor(const QString &value)
{
    QColor color(value);
    return color.isValid() ? color : QColor(QStringLiteral("#333333"));
}

QString cacheFilePath(const QString &code, const RenderTheme &theme)
{
    QString cacheDir = QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cacheDir.isEmpty())
        cacheDir = QDir::tempPath() + QStringLiteral("/markwrite");
    cacheDir += QStringLiteral("/mermaid");
    QDir().mkpath(cacheDir);
    const QByteArray fingerprint = QCryptographicHash::hash(
        (code + theme.bg + theme.fg + theme.codeBg + theme.border + theme.accent).toUtf8(),
        QCryptographicHash::Sha1);
    return cacheDir + QStringLiteral("/flowchart-") + QString::fromLatin1(fingerprint.toHex().left(16))
        + QStringLiteral(".png");
}

bool paintDiagram(Diagram &diagram, const RenderTheme &theme, const QString &filePath, QSize *logicalSize)
{
    QFont font(QStringLiteral("Microsoft YaHei"));
    font.setPointSizeF(10.0);
    QFontMetricsF fm(font);
    QFont labelFont(QStringLiteral("Microsoft YaHei"));
    labelFont.setPointSizeF(8.5);
    QFontMetricsF labelFm(labelFont);

    // Box sizes.
    QHash<QString, QSizeF> sizes;
    for (const auto &node : diagram.nodes) {
        int lines = 1;
        const QString label = wrappedLabel(node.label, fm, 190, &lines);
        qreal textWidth = 0;
        for (const QString &part : label.split(QLatin1Char('\n')))
            textWidth = qMax(textWidth, fm.horizontalAdvance(part));
        qreal width = qMax<qreal>(96, textWidth + 34);
        qreal height = lines == 1 ? 38 : 56;
        if (node.shape == 1) {
            width = qMax<qreal>(130, width + 18);
            height = qMax<qreal>(64, height + 14);
        } else if (node.shape == 2) {
            width += 12;
        } else if (node.shape == 3) {
            width = qMax<qreal>(70, width);
            height = qMax<qreal>(70, height);
        }
        sizes.insert(node.id, QSizeF(width, height));
    }

    // Layer assignment: longest path from roots, with a bounded relaxation for cycles.
    QHash<QString, int> level;
    QHash<QString, int> indegree;
    for (const auto &node : diagram.nodes)
        indegree.insert(node.id, 0);
    for (const auto &edge : diagram.edges)
        indegree[edge.to] += 1;
    for (const auto &node : diagram.nodes) {
        if (indegree.value(node.id) == 0 && !diagram.edges.isEmpty())
            level.insert(node.id, 0);
    }
    if (level.isEmpty() && !diagram.nodes.isEmpty())
        level.insert(diagram.nodes.first().id, 0);
    const int nodeCount = diagram.nodes.size();
    for (int pass = 0; pass < qMax(1, nodeCount); ++pass) {
        bool changed = false;
        for (const auto &edge : diagram.edges) {
            if (!level.contains(edge.from))
                continue;
            const int candidate = level.value(edge.from) + 1;
            if (!level.contains(edge.to) || level.value(edge.to) < candidate) {
                level.insert(edge.to, candidate);
                changed = true;
            }
        }
        if (!changed)
            break;
    }
    for (const auto &node : diagram.nodes) {
        if (!level.contains(node.id))
            level.insert(node.id, 0);
    }

    int maxLevel = 0;
    for (auto it = level.cbegin(); it != level.cend(); ++it)
        maxLevel = qMax(maxLevel, it.value());
    QVector<QStringList> layers(maxLevel + 1);
    for (const auto &node : diagram.nodes)
        layers[level.value(node.id)].append(node.id);

    const bool horizontal = diagram.direction == QLatin1String("LR")
        || diagram.direction == QLatin1String("RL");
    qreal margin = 18;
    qreal gapX = 38;
    qreal gapY = 62;

    QVector<qreal> layerExtent;
    for (int i = 0; i < layers.size(); ++i) {
        qreal extent = 0;
        for (const QString &id : layers.at(i)) {
            const QSizeF s = sizes.value(id);
            extent = qMax(extent, horizontal ? s.width() : s.height());
        }
        layerExtent.append(extent);
    }

    qreal crossSize = 0;
    qreal mainSize = 0;
    for (int i = 0; i < layers.size(); ++i) {
        const QSizeF first = sizes.value(layers.at(i).first());
        const qreal thickness = horizontal ? first.width() : first.height();
        mainSize += (horizontal ? gapX : gapY) + layerExtent.at(i);
        Q_UNUSED(thickness);
    }
    mainSize += margin * 2;

    for (int i = 0; i < layers.size(); ++i) {
        qreal total = 0;
        for (const QString &id : layers.at(i))
            total += (horizontal ? sizes.value(id).height() : sizes.value(id).width()) + gapX;
        total -= gapX;
        crossSize = qMax(crossSize, total);
    }
    crossSize += margin * 2;

    const qreal canvasWidth = horizontal ? mainSize : crossSize;
    const qreal canvasHeight = horizontal ? crossSize : mainSize;

    // Place boxes.
    for (auto &node : diagram.nodes) {
        const QSizeF size = sizes.value(node.id);
        const int lv = level.value(node.id);
        node.rect.setSize(size);
    }
    if (!horizontal) {
        qreal y = margin;
        for (int lv = 0; lv < layers.size(); ++lv) {
            qreal total = 0;
            for (const QString &id : layers.at(lv))
                total += sizes.value(id).width() + gapX;
            total -= gapX;
            qreal x = (canvasWidth - total) / 2.0;
            for (const QString &id : layers.at(lv)) {
                MermaidNode *node = findNode(diagram, id);
                const QSizeF s = sizes.value(id);
                node->rect = QRectF(x, y + (layerExtent.at(lv) - s.height()) / 2.0, s.width(), s.height());
                x += s.width() + gapX;
            }
            y += layerExtent.at(lv) + gapY;
        }
    } else {
        qreal x = margin;
        for (int lv = 0; lv < layers.size(); ++lv) {
            qreal total = 0;
            for (const QString &id : layers.at(lv))
                total += sizes.value(id).height() + gapX;
            total -= gapX;
            qreal y = (canvasHeight - total) / 2.0;
            for (const QString &id : layers.at(lv)) {
                MermaidNode *node = findNode(diagram, id);
                const QSizeF s = sizes.value(id);
                node->rect = QRectF(x + (layerExtent.at(lv) - s.width()) / 2.0, y, s.width(), s.height());
                y += s.height() + gapX;
            }
            x += layerExtent.at(lv) + gapX;
        }
    }

    const qreal dpr = 2.0;
    QImage image(qMax(1, int(canvasWidth * dpr)), qMax(1, int(canvasHeight * dpr)),
                 QImage::Format_ARGB32_Premultiplied);
    image.setDevicePixelRatio(dpr);
    image.fill(Qt::transparent);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing, true);
    painter.setRenderHint(QPainter::TextAntialiasing, true);

    const QColor fg = themeColor(theme.fg);
    const QColor bg = themeColor(theme.codeBg);
    const QColor border = themeColor(theme.border);
    const QColor accent = themeColor(theme.accent);
    const QColor muted = themeColor(theme.muted);

    // Edges first, so boxes cover their endpoints.
    for (const auto &edge : diagram.edges) {
        const MermaidNode *a = findNode(diagram, edge.from);
        const MermaidNode *b = findNode(diagram, edge.to);
        if (!a || !b)
            continue;
        QPointF start;
        QPointF end;
        if (!horizontal) {
            if (b->rect.top() > a->rect.bottom() - 1) {
                start = QPointF(a->rect.center().x(), a->rect.bottom());
                end = QPointF(b->rect.center().x(), b->rect.top());
            } else if (b->rect.bottom() < a->rect.top() + 1) {
                start = QPointF(a->rect.center().x(), a->rect.top());
                end = QPointF(b->rect.center().x(), b->rect.bottom());
            } else if (b->rect.left() >= a->rect.right()) {
                start = QPointF(a->rect.right(), a->rect.center().y());
                end = QPointF(b->rect.left(), b->rect.center().y());
            } else {
                start = QPointF(a->rect.left(), a->rect.center().y());
                end = QPointF(b->rect.right(), b->rect.center().y());
            }
        } else {
            if (b->rect.left() > a->rect.right() - 1) {
                start = QPointF(a->rect.right(), a->rect.center().y());
                end = QPointF(b->rect.left(), b->rect.center().y());
            } else if (b->rect.right() < a->rect.left() + 1) {
                start = QPointF(a->rect.left(), a->rect.center().y());
                end = QPointF(b->rect.right(), b->rect.center().y());
            } else if (b->rect.top() >= a->rect.bottom()) {
                start = QPointF(a->rect.center().x(), a->rect.bottom());
                end = QPointF(b->rect.center().x(), b->rect.top());
            } else {
                start = QPointF(a->rect.center().x(), a->rect.top());
                end = QPointF(b->rect.center().x(), b->rect.bottom());
            }
        }

        QPainterPath path(start);
        if (horizontal) {
            const qreal dx = qMax<qreal>(24, qAbs(end.x() - start.x()) / 2.0);
            path.cubicTo(start + QPointF(dx, 0), end - QPointF(dx, 0), end);
        } else {
            const qreal dy = qMax<qreal>(24, qAbs(end.y() - start.y()) / 2.0);
            path.cubicTo(start + QPointF(0, dy), end - QPointF(0, dy), end);
        }
        painter.setPen(QPen(accent, 1.4));
        painter.setBrush(Qt::NoBrush);
        painter.drawPath(path);

        // Arrow head.
        const QPointF direction = end - path.pointAtPercent(0.96);
        const qreal length = std::hypot(direction.x(), direction.y());
        if (length > 0.1) {
            const QPointF unit = direction / length;
            const QPointF perp(-unit.y(), unit.x());
            QPolygonF head;
            head << end << end - unit * 9 + perp * 4.5 << end - unit * 9 - perp * 4.5;
            painter.setPen(Qt::NoPen);
            painter.setBrush(accent);
            painter.drawPolygon(head);
        }

        if (!edge.label.isEmpty()) {
            const QPointF mid = path.pointAtPercent(0.5);
            painter.setFont(labelFont);
            const QString label = edge.label;
            const qreal tw = labelFm.horizontalAdvance(label) + 10;
            const qreal th = labelFm.height() + 4;
            QRectF labelRect(mid.x() - tw / 2, mid.y() - th / 2, tw, th);
            painter.setPen(Qt::NoPen);
            QColor labelBg = themeColor(theme.bg);
            labelBg.setAlpha(230);
            painter.setBrush(labelBg);
            painter.drawRoundedRect(labelRect, 3, 3);
            painter.setPen(muted);
            painter.drawText(labelRect, Qt::AlignCenter, label);
        }
    }

    // Nodes.
    for (const auto &node : diagram.nodes) {
        painter.setPen(QPen(border, 1.4));
        painter.setBrush(bg);
        QPainterPath shape;
        if (node.shape == 1) {
            const QPointF c = node.rect.center();
            QPolygonF diamond;
            diamond << QPointF(c.x(), node.rect.top()) << QPointF(node.rect.right(), c.y())
                    << QPointF(c.x(), node.rect.bottom()) << QPointF(node.rect.left(), c.y());
            shape.addPolygon(diamond);
            painter.drawPolygon(diamond);
        } else if (node.shape == 2) {
            shape.addRoundedRect(node.rect, node.rect.height() / 2.0, node.rect.height() / 2.0);
            painter.drawPath(shape);
        } else if (node.shape == 3) {
            painter.drawEllipse(node.rect);
        } else {
            shape.addRoundedRect(node.rect, 6, 6);
            painter.drawPath(shape);
        }

        int lines = 1;
        const QString label = wrappedLabel(node.label, fm, qMax<qreal>(60, node.rect.width() - 20), &lines);
        painter.setFont(font);
        painter.setPen(fg);
        painter.drawText(node.rect.adjusted(6, 2, -6, -2), Qt::AlignCenter | Qt::TextWordWrap, label);
    }

    painter.end();
    if (!image.save(filePath, "PNG"))
        return false;
    if (logicalSize)
        *logicalSize = QSize(int(canvasWidth), int(canvasHeight));
    return true;
}

} // namespace

QString MermaidRenderer::renderToHtml(const QString &code, const RenderTheme &theme)
{
    Diagram diagram = parseFlowchart(code);
    if (!diagram.supported || diagram.nodes.isEmpty() || diagram.edges.isEmpty()) {
        QString escaped = code.toHtmlEscaped();
        if (escaped.endsWith(QLatin1Char('\n')))
            escaped.chop(1);
        escaped.replace(QLatin1Char('\n'), QStringLiteral("<br/>"));
        const QString headline = diagram.supported ? QStringLiteral("Mermaid 图表（未解析到连线）")
                                                   : QStringLiteral("Mermaid 图表类型暂不支持");
        return QStringLiteral(
                   "<table border=\"0\" cellspacing=\"0\" cellpadding=\"12\" width=\"100%\" "
                   "style=\"background-color:%1; border-left:3px solid %2; margin:12px 0;\">"
                   "<tr><td style=\"color:%3; font-size:9pt;\">%4<br/>"
                   "<span style=\"font-family:%5; font-size:9pt;\">%6</span></td></tr></table>")
            .arg(theme.codeBg, theme.accent, theme.muted, headline, theme.monoFont, escaped);
    }

    const QString filePath = cacheFilePath(code, theme);
    QSize size;
    bool ok = true;
    if (!QFile::exists(filePath)) {
        ok = paintDiagram(diagram, theme, filePath, &size);
    } else {
        QImage cached(filePath);
        if (cached.isNull()) {
            ok = paintDiagram(diagram, theme, filePath, &size);
        } else {
            const qreal dpr = cached.devicePixelRatio() > 0 ? cached.devicePixelRatio() : 1.0;
            size = QSize(int(cached.width() / dpr), int(cached.height() / dpr));
        }
    }
    if (!ok) {
        return QStringLiteral("<table width=\"100%\" cellpadding=\"12\" style=\"background-color:%1;\">"
                              "<tr><td style=\"color:%2;\">Mermaid 渲染失败</td></tr></table>")
            .arg(theme.codeBg, theme.muted);
    }
    const QString url = QUrl::fromLocalFile(filePath).toString();
    return QStringLiteral("<div align=\"center\" style=\"margin:14px 0;\">"
                          "<img src=\"%1\" width=\"%2\" height=\"%3\" alt=\"Mermaid flowchart\"/></div>")
        .arg(url)
        .arg(size.width())
        .arg(size.height());
}

QString MermaidRenderer::inlineImages(const QString &html)
{
    QString out;
    int last = 0;
    static const QRegularExpression reImage(
        QStringLiteral("<img\\s+src=\"(file://[^\"]+)\"([^>]*)>"));
    QRegularExpressionMatchIterator it = reImage.globalMatch(html);
    while (it.hasNext()) {
        const QRegularExpressionMatch m = it.next();
        out += html.mid(last, m.capturedStart() - last);
        const QString localPath = QUrl(m.captured(1)).toLocalFile();
        QFile file(localPath);
        if (file.open(QIODevice::ReadOnly)) {
            const QByteArray data = file.readAll();
            QString suffix = QFileInfo(localPath).suffix().toLower();
            if (suffix.isEmpty())
                suffix = QStringLiteral("png");
            out += QStringLiteral("<img src=\"data:image/%1;base64,%2\"%3>")
                       .arg(suffix, QString::fromLatin1(data.toBase64()), m.captured(2));
        } else {
            out += m.captured(0);
        }
        last = m.capturedEnd();
    }
    out += html.mid(last);
    return out;
}

