#include "document.h"
#include "exporter.h"
#include "geometry.h"
#include "painterrenderer.h"
#include "preview.h"

#include <QFile>
#include <QPainter>
#include <QRegularExpression>
#include <QTemporaryDir>
#include <QTest>
#include <QXmlStreamReader>

#include <cmath>

using namespace fab;

namespace {

void buildReferenceDrawing(Document &doc)
{
    PageSetup page;
    page.sizeMm = QSizeF(100.0, 70.0);
    doc.reset(page);

    // Layer 0: Cut / Through (#E60000, 0.35 mm)
    doc.setActiveLayerIndex(0);
    Entity arcCw;
    Entity::makeArcThrough(QPointF(55.0, 60.0), QPointF(70.0, 48.0), QPointF(85.0, 60.0), &arcCw);
    doc.addEntities({
        Entity::makeLine(QPointF(5.0, 5.0), QPointF(95.0, 5.0)),
        Entity::makePolyline({{10.0, 15.0}, {40.0, 15.0}, {40.0, 45.0}, {10.0, 45.0}}, true),
        Entity::makeCircle(QPointF(70.0, 28.0), 14.0),
        arcCw,
    });

    // Layer 1: Score / Etch (#0044CC, 0.25 mm)
    doc.setActiveLayerIndex(1);
    QVector<QPointF> strokePts;
    QVector<float> strokePr;
    for (int i = 0; i <= 30; ++i) {
        strokePts.append(QPointF(8.0 + i * 1.4, 58.0 - 3.5 * std::sin(i / 3.5)));
        strokePr.append(static_cast<float>(i) / 30.0f);
    }
    doc.addEntities({
        Entity::makePoint(QPointF(25.0, 30.0)),
        Entity::makeStroke(strokePts, strokePr),
    });
}

int countDifferingPixels(const QImage &a, const QImage &b)
{
    int diff = 0;
    for (int y = 0; y < a.height(); ++y) {
        for (int x = 0; x < a.width(); ++x) {
            const QRgb pa = a.pixel(x, y);
            const QRgb pb = b.pixel(x, y);
            if (std::abs(qRed(pa) - qRed(pb)) > 48
                || std::abs(qGreen(pa) - qGreen(pb)) > 48
                || std::abs(qBlue(pa) - qBlue(pb)) > 48) {
                ++diff;
            }
        }
    }
    return diff;
}

} // namespace

class TstExport : public QObject
{
    Q_OBJECT
private slots:
    void imageSizeAndDpiMetadata()
    {
        Document doc;
        buildReferenceDrawing(doc);

        exporter::Options opt;
        opt.dpi = 254.0; // 10 px/mm
        const QImage img = exporter::renderImage(doc, opt);
        QCOMPARE(img.size(), QSize(1000, 700));
        QCOMPARE(img.dotsPerMeterX(), 10000);
        QCOMPARE(img.dotsPerMeterY(), 10000);

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString pngPath = dir.filePath(QStringLiteral("sheet.png"));
        QString err;
        QVERIFY2(exporter::exportPng(doc, pngPath, opt, &err), qPrintable(err));

        const QImage reloaded(pngPath);
        QVERIFY(!reloaded.isNull());
        QCOMPARE(reloaded.size(), QSize(1000, 700));
    }

    void inkPlacementLayerColorsVisibilityAndDashedConstruction()
    {
        Document doc;
        PageSetup page;
        page.sizeMm = QSizeF(50.0, 50.0);
        doc.reset(page);

        // Layer 0 ("Cut / Through", #E60000): solid horizontal line at y = 10
        Layer thickCut = doc.layer(0);
        thickCut.lineWeightMm = 1.0;
        doc.setLayerProps(0, thickCut);
        doc.setActiveLayerIndex(0);
        doc.addEntities({Entity::makeLine(QPointF(5.0, 10.0), QPointF(45.0, 10.0))});

        // Construction line at y = 25 on Layer 0
        Entity cLine = Entity::makeLine(QPointF(5.0, 25.0), QPointF(45.0, 25.0));
        cLine.construction = true;
        doc.addEntities({cLine});

        exporter::Options opt;
        opt.dpi = 254.0; // 10 px/mm
        opt.construction = false;
        const QImage noConstr = exporter::renderImage(doc, opt);

        // Solid red line at (250, 100)
        const QRgb onRed = noConstr.pixel(250, 100);
        QVERIFY(qRed(onRed) > 200 && qGreen(onRed) < 30 && qBlue(onRed) < 30);
        // Empty paper at (250, 50)
        QCOMPARE(noConstr.pixel(250, 50), qRgb(255, 255, 255));
        // Construction line omitted when opt.construction == false
        QCOMPARE(noConstr.pixel(250, 250), qRgb(255, 255, 255));

        // Enable construction: line at y = 25 must appear dashed (alternating ink & white gaps)
        opt.construction = true;
        const QImage withConstr = exporter::renderImage(doc, opt);
        int inkRuns = 0;
        int gapRuns = 0;
        bool prevInk = false;
        for (int x = 60; x <= 440; ++x) {
            const bool isInk = qGreen(withConstr.pixel(x, 250)) < 128;
            if (x == 60) {
                prevInk = isInk;
                if (isInk)
                    ++inkRuns;
                else
                    ++gapRuns;
            } else if (isInk != prevInk) {
                if (isInk)
                    ++inkRuns;
                else
                    ++gapRuns;
                prevInk = isInk;
            }
        }
        QVERIFY2(inkRuns >= 3 && gapRuns >= 3,
                 qPrintable(QStringLiteral("Expected dashed pattern, got inkRuns=%1 gapRuns=%2").arg(inkRuns).arg(gapRuns)));

        // Hiding Layer 0 removes all ink on it
        doc.setLayerVisible(0, false);
        const QImage hiddenImg = exporter::renderImage(doc, opt);
        QCOMPARE(hiddenImg.pixel(250, 100), qRgb(255, 255, 255));
    }

    void pointCrossStrokePressureTextGridsAndStatusModes()
    {
        // Variable-width stroke outline
        const Entity stroke = Entity::makeStroke({{0.0, 0.0}, {10.0, 0.0}, {20.0, 0.0}}, {0.0f, 0.5f, 1.0f});
        const QPainterPath outline = PainterRenderer::strokeOutline(stroke, 2.0);
        QVERIFY(outline.contains(QPointF(20.0, 0.9)));   // heavy end ~1.0 mm half-width
        QVERIFY(!outline.contains(QPointF(0.5, 0.6)));   // light end ~0.35 mm half-width

        // Point cross, text, grids, statusColors, mono, titleBlock, paperBorder
        Document doc;
        PageSetup page;
        page.sizeMm = QSizeF(120.0, 80.0);
        doc.reset(page);
        doc.setActiveLayerIndex(0);
        Entity line = Entity::makeLine(QPointF(10.0, 15.0), QPointF(70.0, 15.0));
        line.id = doc.allocateEntityId();
        Entity circ = Entity::makeCircle(QPointF(95.0, 22.0), 10.0);
        circ.id = doc.allocateEntityId();
        doc.addEntities({
            Entity::makePoint(QPointF(20.0, 32.0)),
            line,
            circ,
            Entity::makeText(QPointF(10.0, 42.0), QStringLiteral("FAB-2026"), 4.0),
        });

        Constraint cHoriz;
        cHoriz.type = ConstraintType::Horizontal;
        cHoriz.refs = {{line.id, -1}};
        doc.addConstraint(cHoriz);

        Constraint cRad;
        cRad.type = ConstraintType::Radius;
        cRad.refs = {{circ.id, -1}};
        cRad.value = 10.0;
        doc.addConstraint(cRad);

        QVERIFY(PainterRenderer::textSize(QStringLiteral("FAB"), 6.0).width()
                > PainterRenderer::textSize(QStringLiteral("FAB"), 3.0).width());

        // Render with statusColors, dimensions, glyphs, Lines grid, titleBlock, and paperBorder
        QImage img(1200, 800, QImage::Format_ARGB32_Premultiplied);
        img.fill(Qt::white);
        RenderOptions ropt;
        ropt.grid = GridStyle::Lines;
        ropt.gridMm = 5.0;
        ropt.statusColors = true;
        ropt.dimensions = true;
        ropt.glyphs = true;
        ropt.titleBlock = true;
        ropt.title = QStringLiteral("Test Bracket");
        ropt.paperBorder = true;
        ropt.mmPerPx = 0.1;

        {
            QPainter p(&img);
            PainterRenderer::renderDocument(p, doc, QTransform::fromScale(10.0, 10.0), QRectF(), ropt);
        }

        // Point cross at (200, 320): centre inked in Under-constrained blue
        QVERIFY(qRed(img.pixel(200, 320)) < 80);
        QVERIFY(qBlue(img.pixel(200, 320)) > 150);
        // Parametric line at (400, 150): Under-constrained blue
        const QRgb linePx = img.pixel(400, 150);
        QVERIFY(qBlue(linePx) > qRed(linePx) + 80);

        // Mono mode renders pure #000000 on #FFFFFF
        QImage monoImg(600, 400, QImage::Format_RGB32);
        monoImg.fill(Qt::white);
        RenderOptions mopt;
        mopt.mono = true;
        mopt.dimensions = true;
        mopt.glyphs = true;
        mopt.titleBlock = true;
        mopt.paperBorder = true;
        mopt.mmPerPx = 0.2;
        {
            QPainter mp(&monoImg);
            PainterRenderer::renderDocument(mp, doc, QTransform::fromScale(5.0, 5.0), QRectF(), mopt);
        }
        int monoBadCount = 0;
        QRgb firstMonoBad = 0;
        QPoint firstMonoPt;
        for (int y = 0; y < monoImg.height(); ++y) {
            const auto *row = reinterpret_cast<const QRgb *>(monoImg.constScanLine(y));
            for (int x = 0; x < monoImg.width(); ++x) {
                const QRgb px = row[x] & 0x00FFFFFF;
                if (px != 0x000000 && px != 0xFFFFFF) {
                    if (monoBadCount++ == 0) {
                        firstMonoBad = px;
                        firstMonoPt = QPoint(x, y);
                    }
                }
            }
        }
        QVERIFY2(monoBadCount == 0,
                 qPrintable(QStringLiteral("mono mode had %1 non-1bit pixels; first #%2 at (%3,%4)")
                                .arg(monoBadCount)
                                .arg(firstMonoBad, 6, 16, QLatin1Char('0'))
                                .arg(firstMonoPt.x())
                                .arg(firstMonoPt.y())));

        // Dots and Isometric grids also render non-white grid marks
        for (GridStyle gs : {GridStyle::Dots, GridStyle::Isometric}) {
            QImage gImg(400, 300, QImage::Format_ARGB32_Premultiplied);
            gImg.fill(Qt::white);
            QPainter gp(&gImg);
            gp.setTransform(QTransform::fromScale(10.0, 10.0));
            PainterRenderer::renderGrid(gp, gs, 5.0, QRectF(0.0, 0.0, 40.0, 30.0));
            gp.end();
            int nonWhite = 0;
            for (int y = 0; y < gImg.height(); ++y)
                for (int x = 0; x < gImg.width(); ++x)
                    if (gImg.pixel(x, y) != qRgb(255, 255, 255))
                        ++nonWhite;
            QVERIFY(nonWhite > 20);
        }

        QCOMPARE(gridStyleFromName(gridStyleName(GridStyle::Isometric)), GridStyle::Isometric);
        QCOMPARE(PainterRenderer::statusColor(DofState::Full), QColor(0, 0, 0));
        QVERIFY(PainterRenderer::statusColor(DofState::Over).red() > 180);
    }

    void previewIsStrictly1BitMonochromeAndRendersSnapLoupe()
    {
        const SnapKind allKinds[] = {
            SnapKind::Endpoint,     SnapKind::Midpoint,      SnapKind::Center, SnapKind::Quadrant,
            SnapKind::Intersection, SnapKind::Perpendicular, SnapKind::Grid,   SnapKind::Nearest,
        };

        const double pxPerMm = 10.0;
        const double mmPerPx = 1.0 / pxPerMm;

        for (SnapKind kind : allKinds) {
            PreviewScene scene;
            scene.addLine(QPointF(5.0, 10.0), QPointF(55.0, 10.0), false, 2.0);
            scene.addLine(QPointF(5.0, 18.0), QPointF(55.0, 18.0), true, 1.5);
            scene.addPolyline({{10.0, 25.0}, {25.0, 25.0}, {18.0, 38.0}}, true, 0.3, false);

            PreviewScene::Path strokePath;
            strokePath.pts = {{30.0, 30.0}, {40.0, 32.0}, {50.0, 29.0}};
            strokePath.pressure = {0.2f, 0.7f, 1.0f};
            strokePath.widthMm = 0.8;
            scene.paths.append(strokePath);

            scene.addHandle(QPointF(20.0, 45.0));
            scene.addLabel(QPointF(35.0, 48.0), QStringLiteral("42.5 mm"));
            scene.bands.append(QRectF(6.0, 42.0, 22.0, 14.0));

            scene.reticle.active = true;
            scene.reticle.snapPos = QPointF(58.0, 36.0);
            scene.reticle.nibPos = QPointF(60.0, 40.0);
            scene.reticle.kind = kind;

            QImage img(800, 600, QImage::Format_RGB32);
            img.fill(Qt::white);

            {
                QPainter p(&img);
                p.setTransform(QTransform::fromScale(pxPerMm, pxPerMm));
                PainterRenderer::renderPreview(p, scene, mmPerPx);
            }

            // Every single pixel MUST be pure #000000 or pure #FFFFFF!
            int blackCount = 0;
            int badCount = 0;
            QRgb firstBad = 0;
            for (int y = 0; y < img.height(); ++y) {
                const auto *row = reinterpret_cast<const QRgb *>(img.constScanLine(y));
                for (int x = 0; x < img.width(); ++x) {
                    const QRgb px = row[x] & 0x00FFFFFF;
                    if (px == 0x000000) {
                        ++blackCount;
                    } else if (px != 0xFFFFFF && badCount++ == 0) {
                        firstBad = px;
                    }
                }
            }
            QVERIFY2(badCount == 0,
                     qPrintable(QStringLiteral("%1 non-1bit pixels (first #%2) for snap kind %3")
                                    .arg(badCount)
                                    .arg(firstBad, 6, 16, QLatin1Char('0'))
                                    .arg(snapKindName(kind))));
            QVERIFY(blackCount > 200);

            // Handle interior at (200, 450) is white; handle border at (196, 450) is black.
            QCOMPARE(img.pixel(200, 450) & 0x00FFFFFF, 0xFFFFFFu);

            // Crosshair at snapPos (580, 360) has black ink.
            QCOMPARE(img.pixel(580, 360) & 0x00FFFFFF, 0x000000u);

            // Loupe box is centered 60 px above nibPos: (600, 400 - 60) = (600, 340).
            // Verify black ink inside the loupe icon region [586..614, 326..354].
            int iconBlack = 0;
            for (int y = 326; y <= 354; ++y) {
                for (int x = 586; x <= 614; ++x) {
                    if ((img.pixel(x, y) & 0x00FFFFFF) == 0x000000)
                        ++iconBlack;
                }
            }
            QVERIFY2(iconBlack > 10, qPrintable(QStringLiteral("Missing snap icon for ") + snapKindName(kind)));
        }
    }

    void svgExportIsWellFormedTrueScaleAndHandlesArcs()
    {
        Document doc;
        PageSetup page;
        page.sizeMm = QSizeF(100.0, 70.0);
        doc.reset(page);

        doc.setActiveLayerIndex(0);
        doc.addEntities({
            Entity::makeLine(QPointF(5.0, 5.0), QPointF(95.0, 5.0)),
            Entity::makeCircle(QPointF(30.0, 30.0), 10.0),
            Entity::makeArc(QPointF(60.0, 30.0), 12.0, 0.0, 90.0),    // CW -> sweep=1, largeArc=0
            Entity::makeArc(QPointF(60.0, 30.0), 15.0, 0.0, -210.0),  // CCW >180 -> sweep=0, largeArc=1
            Entity::makePolyline({{10.0, 50.0}, {25.0, 50.0}, {20.0, 62.0}}, true),
            Entity::makePolyline({{35.0, 50.0}, {50.0, 55.0}, {65.0, 50.0}}, false),
            Entity::makeText(QPointF(10.0, 12.0), QStringLiteral("Plate <A> & \"B\""), 3.5),
        });
        doc.setLayerVisible(2, false); // Bend / Fold hidden -> omitted

        exporter::Options opt;
        opt.titleBlock = true;
        opt.title = QStringLiteral("Mounting Plate");

        const QByteArray svg = exporter::svgString(doc, opt);
        QVERIFY(svg.contains("width=\"100mm\""));
        QVERIFY(svg.contains("height=\"70mm\""));
        QVERIFY(svg.contains("viewBox=\"0 0 100 70\""));

        // Validate strict XML well-formedness via QXmlStreamReader.
        QXmlStreamReader xml(svg);
        QSet<QString> elementNames;
        QStringList groupIds;
        QStringList arcPaths;
        while (!xml.atEnd()) {
            xml.readNext();
            if (xml.isStartElement()) {
                const QString tag = xml.name().toString();
                elementNames.insert(tag);
                if (tag == QLatin1String("g")) {
                    groupIds.append(xml.attributes().value(QLatin1String("id")).toString());
                } else if (tag == QLatin1String("path")) {
                    const QString d = xml.attributes().value(QLatin1String("d")).toString();
                    if (d.contains(QLatin1String(" A ")))
                        arcPaths.append(d);
                }
            }
        }
        QVERIFY2(!xml.hasError(), qPrintable(xml.errorString()));

        for (const char *el : {"svg", "g", "line", "circle", "path", "polygon", "polyline", "text"})
            QVERIFY2(elementNames.contains(QLatin1String(el)), el);

        QVERIFY(groupIds.contains(QStringLiteral("Cut-Through")));
        QVERIFY(groupIds.contains(QStringLiteral("title-block")));
        QVERIFY(!groupIds.contains(QStringLiteral("Bend-Fold")));
        QVERIFY(!groupIds.contains(QStringLiteral("Construction-Ref"))); // construction=false by default

        QCOMPARE(arcPaths.size(), 2);
        // Arc 1: center (60,30), r=12, start=0 -> (72,30), span=+90 -> (60,42), large=0, sweep=1
        QCOMPARE(arcPaths[0], QStringLiteral("M 72 30 A 12 12 0 0 1 60 42"));
        // Arc 2: span=-210 -> large=1, sweep=0
        QVERIFY(arcPaths[1].contains(QStringLiteral("A 15 15 0 1 0")));

        QTemporaryDir dir;
        const QString svgPath = dir.filePath(QStringLiteral("out.svg"));
        QString err;
        QVERIFY2(exporter::exportSvg(doc, svgPath, opt, &err), qPrintable(err));
        QVERIFY(QFile::exists(svgPath));
    }

    void pdfExportIsTrueScale()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        Document doc;
        buildReferenceDrawing(doc);

        exporter::Options opt;
        opt.titleBlock = true;
        const QString pdfPath = dir.filePath(QStringLiteral("sheet.pdf"));
        QString err;
        QVERIFY2(exporter::exportPdf(doc, pdfPath, opt, &err), qPrintable(err));

        QFile f(pdfPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray pdf = f.readAll();
        QVERIFY(pdf.startsWith("%PDF"));
        QVERIFY(pdf.contains("%%EOF"));

        // 100 x 70 mm == 283.4646 x 198.4252 pt
        const QRegularExpression re(QStringLiteral("/MediaBox\\s*\\[\\s*0\\s+0\\s+([0-9.]+)\\s+([0-9.]+)"));
        const auto m = re.match(QString::fromLatin1(pdf));
        QVERIFY2(m.hasMatch(), "Missing /MediaBox in exported PDF");
        QVERIFY(std::abs(m.captured(1).toDouble() - 283.46) < 0.5);
        QVERIFY(std::abs(m.captured(2).toDouble() - 198.43) < 0.5);
    }

    void goldenReferenceImageMatches()
    {
        Document doc;
        buildReferenceDrawing(doc);

        exporter::Options opt;
        opt.dpi = 127.0; // 5 px/mm -> 500 x 350
        const QImage img = exporter::renderImage(doc, opt).convertToFormat(QImage::Format_RGB32);
        const QString goldenPath = QStringLiteral(FAB_TEST_DATA "/golden_reference.png");

        if (qEnvironmentVariableIsSet("FAB_UPDATE_GOLDEN")) {
            QVERIFY(img.save(goldenPath, "PNG"));
            return;
        }

        QImage ref(goldenPath);
        QVERIFY2(!ref.isNull(), qPrintable(QStringLiteral("Missing golden image at ") + goldenPath));
        ref = ref.convertToFormat(QImage::Format_RGB32);
        QCOMPARE(img.size(), ref.size());

        const int diff = countDifferingPixels(img, ref);
        const int allowed = img.width() * img.height() / 200; // 0.5% AA tolerance
        QVERIFY2(diff <= allowed,
                 qPrintable(QStringLiteral("%1 pixels differ (allowed %2)").arg(diff).arg(allowed)));
    }
};

QTEST_MAIN(TstExport)
#include "tst_export.moc"
