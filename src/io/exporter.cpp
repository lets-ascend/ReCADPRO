#include "exporter.h"

#include "annotations.h"
#include "document.h"
#include "geometry.h"
#include "painterrenderer.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QPageLayout>
#include <QPageSize>
#include <QPainter>
#include <QPainterPath>
#include <QPdfWriter>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QTextStream>

#include <algorithm>
#include <cmath>

namespace fab::exporter {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("fab::exporter", s);
}

void setError(QString *error, const QString &msg)
{
    if (error)
        *error = msg;
}

QString fmtNum(double v)
{
    if (!std::isfinite(v))
        return QStringLiteral("0");
    const double r = std::round(v * 10000.0) / 10000.0;
    if (std::abs(r) < 1e-9)
        return QStringLiteral("0");
    QString s = QString::number(r, 'f', 4);
    while (s.endsWith(QLatin1Char('0')))
        s.chop(1);
    if (s.endsWith(QLatin1Char('.')))
        s.chop(1);
    return s;
}

QString xmlEscape(const QString &s)
{
    QString out;
    out.reserve(s.size());
    for (QChar ch : s) {
        switch (ch.unicode()) {
        case '&': out += QStringLiteral("&amp;"); break;
        case '<': out += QStringLiteral("&lt;"); break;
        case '>': out += QStringLiteral("&gt;"); break;
        case '"': out += QStringLiteral("&quot;"); break;
        case '\'': out += QStringLiteral("&apos;"); break;
        default: out += ch; break;
        }
    }
    return out;
}

QString sanitizeSvgId(const QString &name, QSet<QString> *used)
{
    QString base;
    base.reserve(name.size());
    bool prevDash = false;
    for (QChar ch : name.trimmed()) {
        if (ch.isLetterOrNumber() || ch == QLatin1Char('_')) {
            base += ch;
            prevDash = false;
        } else if (!prevDash && !base.isEmpty()) {
            base += QLatin1Char('-');
            prevDash = true;
        }
    }
    while (base.endsWith(QLatin1Char('-')))
        base.chop(1);
    if (base.isEmpty())
        base = QStringLiteral("layer");
    if (base[0].isDigit())
        base.prepend(QStringLiteral("layer-"));

    QString candidate = base;
    int suffix = 2;
    while (used->contains(candidate)) {
        candidate = QStringLiteral("%1-%2").arg(base).arg(suffix++);
    }
    used->insert(candidate);
    return candidate;
}

QString hexRgb(const QColor &c)
{
    return QStringLiteral("#%1%2%3")
        .arg(c.red(), 2, 16, QLatin1Char('0'))
        .arg(c.green(), 2, 16, QLatin1Char('0'))
        .arg(c.blue(), 2, 16, QLatin1Char('0'))
        .toUpper();
}

QString dashAttr(double weightMm)
{
    const double w = std::max(0.05, weightMm);
    const double scale = std::clamp(w / 0.25, 0.5, 4.0);
    return QStringLiteral(" stroke-dasharray=\"%1,%2\"").arg(fmtNum(2.0 * scale), fmtNum(1.2 * scale));
}

QString painterPathToSvgD(const QPainterPath &path)
{
    QString d;
    const int n = path.elementCount();
    for (int i = 0; i < n; ++i) {
        const QPainterPath::Element el = path.elementAt(i);
        if (!d.isEmpty())
            d += QLatin1Char(' ');
        if (el.isMoveTo()) {
            d += QStringLiteral("M %1 %2").arg(fmtNum(el.x), fmtNum(el.y));
        } else if (el.isLineTo()) {
            d += QStringLiteral("L %1 %2").arg(fmtNum(el.x), fmtNum(el.y));
        } else if (el.type == QPainterPath::CurveToElement && i + 2 < n) {
            const auto c2 = path.elementAt(i + 1);
            const auto end = path.elementAt(i + 2);
            d += QStringLiteral("C %1 %2 %3 %4 %5 %6")
                     .arg(fmtNum(el.x), fmtNum(el.y), fmtNum(c2.x), fmtNum(c2.y), fmtNum(end.x), fmtNum(end.y));
            i += 2;
        }
    }
    return d;
}

} // namespace

QImage renderImage(const Document &doc, const Options &options)
{
    const double dpi = options.dpi > 0.0 ? options.dpi : 300.0;
    const double pxPerMm = dpi / kMmPerInch;
    const QSize size(std::max(1, static_cast<int>(std::round(doc.page().sizeMm.width() * pxPerMm))),
                     std::max(1, static_cast<int>(std::round(doc.page().sizeMm.height() * pxPerMm))));

    QImage img(size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    const int dpm = static_cast<int>(std::round(dpi / 0.0254));
    img.setDotsPerMeterX(dpm);
    img.setDotsPerMeterY(dpm);

    RenderOptions ropt;
    ropt.paper = true;
    ropt.paperBorder = false;
    ropt.grid = GridStyle::None;
    ropt.construction = options.construction;
    ropt.dimensions = options.dimensions;
    ropt.titleBlock = options.titleBlock;
    ropt.title = options.title;
    ropt.mmPerPx = 1.0 / pxPerMm;

    QPainter p(&img);
    PainterRenderer::renderDocument(p, doc, QTransform::fromScale(pxPerMm, pxPerMm), QRectF(), ropt);
    p.end();
    return img;
}

bool exportPng(const Document &doc, const QString &path, const Options &options, QString *error)
{
    if (path.trimmed().isEmpty()) {
        setError(error, tr("Empty PNG output path."));
        return false;
    }

    Options opt = options;
    if (opt.title.isEmpty())
        opt.title = QFileInfo(path).completeBaseName();

    const QImage img = renderImage(doc, opt);
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, tr("Could not open %1 for PNG export: %2").arg(path, file.errorString()));
        return false;
    }
    if (!img.save(&file, "PNG")) {
        setError(error, tr("Could not encode PNG image to %1").arg(path));
        return false;
    }
    if (!file.commit()) {
        setError(error, tr("Could not save PNG to %1: %2").arg(path, file.errorString()));
        return false;
    }
    return true;
}

QByteArray svgString(const Document &doc, const Options &options)
{
    const QSizeF page = doc.page().sizeMm;
    const QString wStr = fmtNum(page.width());
    const QString hStr = fmtNum(page.height());

    QString svg;
    QTextStream out(&svg);

    out << "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n";
    out << QStringLiteral("<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"%1mm\" height=\"%2mm\" viewBox=\"0 0 %1 %2\">\n")
               .arg(wStr, hStr);

    if (!options.title.trimmed().isEmpty())
        out << QStringLiteral("  <title>%1</title>\n").arg(xmlEscape(options.title.trimmed()));

    QSet<QString> usedIds;
    usedIds.insert(QStringLiteral("dimensions"));
    usedIds.insert(QStringLiteral("title-block"));

    for (const Layer &layer : doc.layers()) {
        if (!layer.visible)
            continue;
        if (!options.construction && layer.op == CamOp::Construction)
            continue;

        const QString groupId = sanitizeSvgId(layer.name, &usedIds);
        const QString colorHex = hexRgb(layer.color);
        const double weight = std::max(0.05, layer.lineWeightMm);
        const QString opacityAttr = layer.color.alpha() < 255
            ? QStringLiteral(" opacity=\"%1\"").arg(fmtNum(layer.color.alphaF()))
            : QString();
        const QString groupDash = layer.dashed ? dashAttr(weight) : QString();

        out << QStringLiteral("  <g id=\"%1\" data-layer=\"%2\" fill=\"none\" stroke=\"%3\" stroke-width=\"%4\" "
                              "stroke-linecap=\"round\" stroke-linejoin=\"round\"%5%6>\n")
                   .arg(groupId, xmlEscape(layer.name), colorHex, fmtNum(weight), opacityAttr, groupDash);

        for (const Entity &e : layer.entities) {
            if (!e.isValid())
                continue;
            if (!options.construction && e.construction)
                continue;

            const QString entDash = (!layer.dashed && e.construction) ? dashAttr(weight) : QString();

            switch (e.type) {
            case EntityType::Point: {
                const QPointF pt = e.pts[0];
                constexpr double r = 0.8;
                out << QStringLiteral("    <path d=\"M %1 %2 L %3 %2 M %4 %5 L %4 %6\"/>\n")
                           .arg(fmtNum(pt.x() - r), fmtNum(pt.y()), fmtNum(pt.x() + r),
                                fmtNum(pt.x()), fmtNum(pt.y() - r), fmtNum(pt.y() + r));
                break;
            }
            case EntityType::Line:
                out << QStringLiteral("    <line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\"%5/>\n")
                           .arg(fmtNum(e.pts[0].x()), fmtNum(e.pts[0].y()),
                                fmtNum(e.pts[1].x()), fmtNum(e.pts[1].y()), entDash);
                break;
            case EntityType::Circle:
                out << QStringLiteral("    <circle cx=\"%1\" cy=\"%2\" r=\"%3\"%4/>\n")
                           .arg(fmtNum(e.pts[0].x()), fmtNum(e.pts[0].y()), fmtNum(e.radius), entDash);
                break;
            case EntityType::Arc: {
                if (std::abs(e.spanDeg) >= 359.9999) {
                    out << QStringLiteral("    <circle cx=\"%1\" cy=\"%2\" r=\"%3\"%4/>\n")
                               .arg(fmtNum(e.pts[0].x()), fmtNum(e.pts[0].y()), fmtNum(e.radius), entDash);
                } else {
                    const QPointF p0 = geom::pointAtAngle(e.pts[0], e.radius, e.startDeg);
                    const QPointF p1 = geom::pointAtAngle(e.pts[0], e.radius, e.startDeg + e.spanDeg);
                    const int largeArc = std::abs(e.spanDeg) > 180.0 ? 1 : 0;
                    // Both FabCAD and SVG use y-down with positive angles sweeping clockwise.
                    const int sweep = e.spanDeg > 0.0 ? 1 : 0;
                    out << QStringLiteral("    <path d=\"M %1 %2 A %3 %3 0 %4 %5 %6 %7\"%8/>\n")
                               .arg(fmtNum(p0.x()), fmtNum(p0.y()), fmtNum(e.radius),
                                    QString::number(largeArc), QString::number(sweep),
                                    fmtNum(p1.x()), fmtNum(p1.y()), entDash);
                }
                break;
            }
            case EntityType::Polyline: {
                QStringList coords;
                coords.reserve(e.pts.size());
                for (const QPointF &pt : e.pts)
                    coords.append(QStringLiteral("%1,%2").arg(fmtNum(pt.x()), fmtNum(pt.y())));
                const QString tag = (e.closed && e.pts.size() > 2) ? QStringLiteral("polygon")
                                                                   : QStringLiteral("polyline");
                out << QStringLiteral("    <%1 points=\"%2\"%3/>\n")
                           .arg(tag, coords.join(QLatin1Char(' ')), entDash);
                break;
            }
            case EntityType::Stroke: {
                const QPainterPath outline = PainterRenderer::strokeOutline(e, weight);
                const QString d = painterPathToSvgD(outline);
                if (!d.isEmpty()) {
                    out << QStringLiteral("    <path d=\"%1\" fill=\"%2\" stroke=\"none\"/>\n")
                               .arg(d, colorHex);
                }
                break;
            }
            case EntityType::Text: {
                const QStringList lines = e.text.split(QLatin1Char('\n'));
                const double x = e.pts[0].x();
                const double baseY = e.pts[0].y() + e.textSizeMm * 0.88;
                const double lineStep = e.textSizeMm * 1.22;
                if (lines.size() == 1) {
                    out << QStringLiteral("    <text x=\"%1\" y=\"%2\" font-family=\"sans-serif\" font-size=\"%3\" "
                                          "fill=\"%4\" stroke=\"none\">%5</text>\n")
                               .arg(fmtNum(x), fmtNum(baseY), fmtNum(e.textSizeMm), colorHex, xmlEscape(lines[0]));
                } else {
                    out << QStringLiteral("    <text x=\"%1\" y=\"%2\" font-family=\"sans-serif\" font-size=\"%3\" "
                                          "fill=\"%4\" stroke=\"none\">")
                               .arg(fmtNum(x), fmtNum(baseY), fmtNum(e.textSizeMm), colorHex);
                    for (int li = 0; li < lines.size(); ++li) {
                        const double dy = li == 0 ? 0.0 : lineStep;
                        out << QStringLiteral("<tspan x=\"%1\" dy=\"%2\">%3</tspan>")
                                   .arg(fmtNum(x), fmtNum(dy), xmlEscape(lines[li]));
                    }
                    out << "</text>\n";
                }
                break;
            }
            }
        }
        out << "  </g>\n";
    }

    if (options.dimensions) {
        const QVector<DimensionGraphic> dims = buildDimensionGraphics(doc, 3.5);
        if (!dims.isEmpty()) {
            out << "  <g id=\"dimensions\" fill=\"none\" stroke=\"#2D2D2D\" stroke-width=\"0.18\">\n";
            for (const DimensionGraphic &dg : dims) {
                for (const QLineF &ln : dg.lines) {
                    out << QStringLiteral("    <line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%4\"/>\n")
                               .arg(fmtNum(ln.x1()), fmtNum(ln.y1()), fmtNum(ln.x2()), fmtNum(ln.y2()));
                }
                for (const QPolygonF &arrow : dg.arrows) {
                    QStringList pts;
                    for (const QPointF &pt : arrow)
                        pts.append(QStringLiteral("%1,%2").arg(fmtNum(pt.x()), fmtNum(pt.y())));
                    if (!pts.isEmpty()) {
                        out << QStringLiteral("    <polygon points=\"%1\" fill=\"#2D2D2D\" stroke=\"none\"/>\n")
                                   .arg(pts.join(QLatin1Char(' ')));
                    }
                }
                if (!dg.label.isEmpty()) {
                    const QString transform = dg.labelAngleDeg != 0.0
                        ? QStringLiteral(" transform=\"translate(%1 %2) rotate(%3)\"")
                              .arg(fmtNum(dg.labelPos.x()), fmtNum(dg.labelPos.y()), fmtNum(dg.labelAngleDeg))
                        : QStringLiteral(" transform=\"translate(%1 %2)\"")
                              .arg(fmtNum(dg.labelPos.x()), fmtNum(dg.labelPos.y()));
                    out << QStringLiteral("    <text x=\"0\" y=\"1.1\" text-anchor=\"middle\" "
                                          "font-family=\"sans-serif\" font-size=\"3.5\" fill=\"#2D2D2D\" "
                                          "stroke=\"none\"%1>%2</text>\n")
                               .arg(transform, xmlEscape(dg.label));
                }
            }
            out << "  </g>\n";
        }
    }

    if (options.titleBlock && page.width() >= 20.0 && page.height() >= 15.0) {
        const double margin = std::min({5.0, page.width() * 0.05, page.height() * 0.05});
        const double tbW = std::min(110.0, page.width() - 2.0 * margin);
        const double tbH = std::min(22.0, page.height() - 2.0 * margin);
        const double x0 = page.width() - margin - tbW;
        const double y0 = page.height() - margin - tbH;
        const double splitY = y0 + tbH * 0.58;
        const double c1X = x0 + tbW * 0.32;
        const double c2X = x0 + tbW * 0.60;
        const QString titleText = options.title.trimmed().isEmpty() ? QStringLiteral("FabCAD")
                                                                    : options.title.trimmed();
        const double titleSize = std::min(3.6, tbH * 0.22);
        const double metaSize = std::min(2.3, tbH * 0.15);

        out << "  <g id=\"title-block\" fill=\"none\" stroke=\"#141414\">\n";
        out << QStringLiteral("    <rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" stroke-width=\"0.25\"/>\n")
                   .arg(fmtNum(margin), fmtNum(margin), fmtNum(page.width() - 2.0 * margin),
                        fmtNum(page.height() - 2.0 * margin));
        out << QStringLiteral("    <rect x=\"%1\" y=\"%2\" width=\"%3\" height=\"%4\" fill=\"#FFFFFF\" stroke-width=\"0.35\"/>\n")
                   .arg(fmtNum(x0), fmtNum(y0), fmtNum(tbW), fmtNum(tbH));
        out << QStringLiteral("    <line x1=\"%1\" y1=\"%2\" x2=\"%3\" y2=\"%2\" stroke-width=\"0.18\"/>\n")
                   .arg(fmtNum(x0), fmtNum(splitY), fmtNum(x0 + tbW));
        out << QStringLiteral("    <line x1=\"%1\" y1=\"%2\" x2=\"%1\" y2=\"%3\" stroke-width=\"0.18\"/>\n")
                   .arg(fmtNum(c1X), fmtNum(splitY), fmtNum(y0 + tbH));
        out << QStringLiteral("    <line x1=\"%1\" y1=\"%2\" x2=\"%1\" y2=\"%3\" stroke-width=\"0.18\"/>\n")
                   .arg(fmtNum(c2X), fmtNum(splitY), fmtNum(y0 + tbH));
        out << QStringLiteral("    <text x=\"%1\" y=\"%2\" font-family=\"sans-serif\" font-size=\"%3\" "
                              "fill=\"#141414\" stroke=\"none\">%4</text>\n")
                   .arg(fmtNum(x0 + 2.5), fmtNum(y0 + (splitY - y0) * 0.5 + titleSize * 0.35),
                        fmtNum(titleSize), xmlEscape(titleText));
        const double metaY = (splitY + y0 + tbH) * 0.5 + metaSize * 0.35;
        out << QStringLiteral("    <text x=\"%1\" y=\"%2\" text-anchor=\"middle\" font-family=\"sans-serif\" "
                              "font-size=\"%3\" fill=\"#141414\" stroke=\"none\">%4</text>\n")
                   .arg(fmtNum((x0 + c1X) * 0.5), fmtNum(metaY), fmtNum(metaSize),
                        xmlEscape(QStringLiteral("SCALE ") + doc.page().scaleLabel()));
        out << QStringLiteral("    <text x=\"%1\" y=\"%2\" text-anchor=\"middle\" font-family=\"sans-serif\" "
                              "font-size=\"%3\" fill=\"#141414\" stroke=\"none\">%4</text>\n")
                   .arg(fmtNum((c1X + c2X) * 0.5), fmtNum(metaY), fmtNum(metaSize),
                        xmlEscape(QStringLiteral("UNIT ") + unitSuffix(doc.page().unit)));
        out << QStringLiteral("    <text x=\"%1\" y=\"%2\" text-anchor=\"middle\" font-family=\"sans-serif\" "
                              "font-size=\"%3\" fill=\"#141414\" stroke=\"none\">%4</text>\n")
                   .arg(fmtNum((c2X + x0 + tbW) * 0.5), fmtNum(metaY), fmtNum(metaSize),
                        xmlEscape(QStringLiteral("%1x%2 mm").arg(wStr, hStr)));
        out << "  </g>\n";
    }

    out << "</svg>\n";
    out.flush();
    return svg.toUtf8();
}

bool exportSvg(const Document &doc, const QString &path, const Options &options, QString *error)
{
    if (path.trimmed().isEmpty()) {
        setError(error, tr("Empty SVG output path."));
        return false;
    }

    Options opt = options;
    if (opt.title.isEmpty())
        opt.title = QFileInfo(path).completeBaseName();

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, tr("Could not open %1 for SVG export: %2").arg(path, file.errorString()));
        return false;
    }
    const QByteArray payload = svgString(doc, opt);
    if (file.write(payload) != payload.size()) {
        setError(error, tr("Could not write SVG data to %1: %2").arg(path, file.errorString()));
        return false;
    }
    if (!file.commit()) {
        setError(error, tr("Could not save SVG to %1: %2").arg(path, file.errorString()));
        return false;
    }
    return true;
}

bool exportPdf(const Document &doc, const QString &path, const Options &options, QString *error)
{
    if (path.trimmed().isEmpty()) {
        setError(error, tr("Empty PDF output path."));
        return false;
    }

    constexpr int kResolution = 1200;
    const QString title = options.title.isEmpty() ? QFileInfo(path).completeBaseName() : options.title;

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, tr("Could not open %1 for PDF export: %2").arg(path, file.errorString()));
        return false;
    }

    {
        QPdfWriter writer(&file);
        writer.setCreator(QStringLiteral("FabCAD"));
        writer.setTitle(title);
        writer.setResolution(kResolution);
        writer.setPageSize(QPageSize(doc.page().sizeMm, QPageSize::Millimeter, QString(), QPageSize::ExactMatch));
        writer.setPageMargins(QMarginsF(0.0, 0.0, 0.0, 0.0), QPageLayout::Millimeter);

        QPainter p;
        if (!p.begin(&writer)) {
            setError(error, tr("Could not initialize PDF writer for %1").arg(path));
            return false;
        }

        const double s = kResolution / kMmPerInch;
        RenderOptions ropt;
        ropt.paper = false;
        ropt.paperBorder = false;
        ropt.grid = GridStyle::None;
        ropt.construction = options.construction;
        ropt.dimensions = options.dimensions;
        ropt.titleBlock = options.titleBlock;
        ropt.title = title;
        ropt.mmPerPx = 1.0 / s;

        PainterRenderer::renderDocument(p, doc, QTransform::fromScale(s, s), QRectF(), ropt);
        p.end();
    }

    if (file.size() <= 0 || !file.commit()) {
        setError(error, tr("Could not save PDF to %1: %2").arg(path, file.errorString()));
        return false;
    }
    return true;
}

} // namespace fab::exporter
