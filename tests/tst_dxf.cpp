#include "document.h"
#include "dxfwriter.h"
#include "geometry.h"

#include <QFile>
#include <QHash>
#include <QSet>
#include <QTemporaryDir>
#include <QTest>

#include <cmath>

using namespace fab;

namespace {

struct DxfTag {
    int code = 0;
    QString value;
};

QVector<DxfTag> parseDxf(const QByteArray &raw)
{
    const QList<QByteArray> lines = raw.split('\n');
    QVector<DxfTag> tags;
    tags.reserve(lines.size() / 2);
    for (int i = 0; i + 1 < lines.size(); i += 2) {
        const QByteArray cLine = lines[i].trimmed();
        if (cLine.isEmpty() && i == lines.size() - 2)
            break;
        bool ok = false;
        const int code = cLine.toInt(&ok);
        if (!ok)
            continue;
        QString val = QString::fromUtf8(lines[i + 1]);
        if (val.endsWith(QLatin1Char('\r')))
            val.chop(1);
        tags.append({code, val});
    }
    return tags;
}

struct ParsedEntity {
    QString type;
    QString layer;
    QString linetype;
    QHash<int, QVector<QString>> codes;

    double dbl(int c, int idx = 0) const
    {
        const auto v = codes.value(c);
        return idx < v.size() ? v[idx].toDouble() : 0.0;
    }
    int integer(int c, int idx = 0) const
    {
        const auto v = codes.value(c);
        return idx < v.size() ? v[idx].toInt() : 0;
    }
    QString str(int c, int idx = 0) const
    {
        const auto v = codes.value(c);
        return idx < v.size() ? v[idx] : QString();
    }
};

QVector<ParsedEntity> extractEntities(const QVector<DxfTag> &tags)
{
    QVector<ParsedEntity> out;
    bool inEntities = false;
    int i = 0;
    while (i < tags.size()) {
        if (tags[i].code == 0 && tags[i].value == QLatin1String("SECTION") && i + 1 < tags.size()
            && tags[i + 1].code == 2) {
            inEntities = (tags[i + 1].value == QLatin1String("ENTITIES"));
            i += 2;
            continue;
        }
        if (inEntities && tags[i].code == 0 && tags[i].value == QLatin1String("ENDSEC")) {
            break;
        }
        if (inEntities && tags[i].code == 0) {
            ParsedEntity ent;
            ent.type = tags[i].value;
            ++i;
            while (i < tags.size() && tags[i].code != 0) {
                if (tags[i].code == 8)
                    ent.layer = tags[i].value;
                else if (tags[i].code == 6)
                    ent.linetype = tags[i].value;
                ent.codes[tags[i].code].append(tags[i].value);
                ++i;
            }
            out.append(ent);
            continue;
        }
        ++i;
    }
    return out;
}

} // namespace

class TstDxf : public QObject
{
    Q_OBJECT
private slots:
    void colorMappingAciAndTrueColor()
    {
        QCOMPARE(dxf::nearestAci(QColor(255, 0, 0)), 1);
        QCOMPARE(dxf::nearestAci(QColor(255, 255, 0)), 2);
        QCOMPARE(dxf::nearestAci(QColor(0, 255, 0)), 3);
        QCOMPARE(dxf::nearestAci(QColor(0, 255, 255)), 4);
        QCOMPARE(dxf::nearestAci(QColor(0, 0, 255)), 5);
        QCOMPARE(dxf::nearestAci(QColor(255, 0, 255)), 6);
        QCOMPARE(dxf::nearestAci(QColor(255, 255, 255)), 7);
        QCOMPARE(dxf::nearestAci(QColor(0, 0, 0)), 7);

        for (const Layer &preset : fabricationPresetLayers()) {
            const int aci = dxf::nearestAci(preset.color);
            QVERIFY(aci >= 1 && aci <= 255);
        }

        QCOMPARE(dxf::trueColorValue(QColor(0xE6, 0x34, 0x12)), 0xE63412);
        QCOMPARE(dxf::trueColorValue(QColor(0x00, 0x88, 0xFF)), 0x0088FF);
    }

    void sectionsHeaderHandlesAndTablesIntegrity()
    {
        Document doc;
        doc.setLayerVisible(1, false); // Score / Etch hidden -> negative ACI

        Layer heavy;
        heavy.name = QStringLiteral("Heavy Fold");
        heavy.color = QColor(0x20, 0x90, 0x40);
        heavy.lineWeightMm = 0.68; // snaps to 70 (0.70 mm)
        heavy.dashed = true;
        doc.addLayer(heavy);

        doc.setActiveLayerIndex(0);
        doc.addEntities({Entity::makeLine({10, 10}, {90, 10}), Entity::makeCircle({50, 50}, 20)});

        const QByteArray raw = dxf::write(doc);
        const QVector<DxfTag> tags = parseDxf(raw);
        QVERIFY(!tags.isEmpty());
        QCOMPARE(tags.last().code, 0);
        QCOMPARE(tags.last().value, QStringLiteral("EOF"));

        // Verify exact R2000 section order.
        QStringList sections;
        for (int i = 0; i + 1 < tags.size(); ++i) {
            if (tags[i].code == 0 && tags[i].value == QLatin1String("SECTION") && tags[i + 1].code == 2)
                sections.append(tags[i + 1].value);
        }
        const QStringList expectedSections = {
            QStringLiteral("HEADER"), QStringLiteral("CLASSES"),  QStringLiteral("TABLES"),
            QStringLiteral("BLOCKS"), QStringLiteral("ENTITIES"), QStringLiteral("OBJECTS"),
        };
        QCOMPARE(sections, expectedSections);

        // Check HEADER variables ($ACADVER, $INSUNITS, $MEASUREMENT, $HANDSEED).
        QString acadVer;
        int insUnits = -1;
        int measurement = -1;
        quint64 handSeed = 0;
        for (int i = 0; i + 1 < tags.size(); ++i) {
            if (tags[i].code == 0 && tags[i].value == QLatin1String("ENDSEC"))
                break;
            if (tags[i].code == 9) {
                const QString var = tags[i].value;
                const DxfTag &next = tags[i + 1];
                if (var == QLatin1String("$ACADVER"))
                    acadVer = next.value;
                else if (var == QLatin1String("$INSUNITS"))
                    insUnits = next.value.toInt();
                else if (var == QLatin1String("$MEASUREMENT"))
                    measurement = next.value.toInt();
                else if (var == QLatin1String("$HANDSEED"))
                    handSeed = next.value.toULongLong(nullptr, 16);
            }
        }
        QCOMPARE(acadVer, QStringLiteral("AC1015"));
        QCOMPARE(insUnits, 4);
        QCOMPARE(measurement, 1);
        QVERIFY(handSeed > 0);

        // Verify handle uniqueness, $HANDSEED > maxHandle, and valid owner/pointer references.
        QSet<QString> definedHandles;
        QVector<QString> referencedHandles;
        quint64 maxHandle = 0;
        bool pastHeader = false;
        for (int i = 0; i < tags.size(); ++i) {
            if (!pastHeader) {
                if (tags[i].code == 0 && tags[i].value == QLatin1String("ENDSEC"))
                    pastHeader = true;
                continue;
            }
            const int c = tags[i].code;
            const QString &v = tags[i].value;
            if (c == 5 || c == 105) {
                QVERIFY2(!definedHandles.contains(v), qPrintable(QStringLiteral("Duplicate handle: ") + v));
                definedHandles.insert(v);
                bool ok = false;
                const quint64 hv = v.toULongLong(&ok, 16);
                QVERIFY(ok && hv > 0);
                maxHandle = std::max(maxHandle, hv);
            } else if ((c == 330 || c == 340 || c == 350 || c == 390) && v != QLatin1String("0")) {
                referencedHandles.append(v);
            }
        }
        QVERIFY2(handSeed > maxHandle, "HANDSEED must exceed every defined handle");
        for (const QString &ref : referencedHandles)
            QVERIFY2(definedHandles.contains(ref), qPrintable(QStringLiteral("Dangling handle ref: ") + ref));

        // Verify TABLES, LTYPEs, and LAYER properties.
        QStringList tableNames;
        QSet<QString> ltypes;
        struct LayerRec {
            int aci = 0;
            int trueColor = -1;
            QString ltype;
            int lineweight = 0;
        };
        QHash<QString, LayerRec> layers;

        for (int i = 0; i < tags.size(); ++i) {
            if (tags[i].code == 0 && tags[i].value == QLatin1String("TABLE") && i + 1 < tags.size()
                && tags[i + 1].code == 2) {
                tableNames.append(tags[i + 1].value);
            } else if (tags[i].code == 0 && tags[i].value == QLatin1String("LTYPE")) {
                for (int j = i + 1; j < tags.size() && tags[j].code != 0; ++j) {
                    if (tags[j].code == 2)
                        ltypes.insert(tags[j].value);
                }
            } else if (tags[i].code == 0 && tags[i].value == QLatin1String("LAYER")) {
                QString name;
                LayerRec rec;
                for (int j = i + 1; j < tags.size() && tags[j].code != 0; ++j) {
                    if (tags[j].code == 2)
                        name = tags[j].value;
                    else if (tags[j].code == 62)
                        rec.aci = tags[j].value.toInt();
                    else if (tags[j].code == 420)
                        rec.trueColor = tags[j].value.toInt();
                    else if (tags[j].code == 6)
                        rec.ltype = tags[j].value;
                    else if (tags[j].code == 370)
                        rec.lineweight = tags[j].value.toInt();
                }
                if (!name.isEmpty())
                    layers.insert(name, rec);
            }
        }

        for (const char *req : {"VPORT", "LTYPE", "LAYER", "STYLE", "VIEW", "UCS", "APPID", "DIMSTYLE", "BLOCK_RECORD"})
            QVERIFY2(tableNames.contains(QLatin1String(req)), req);

        for (const char *lt : {"ByBlock", "ByLayer", "Continuous", "DASHED"})
            QVERIFY2(ltypes.contains(QLatin1String(lt)), lt);

        QVERIFY(layers.contains(QStringLiteral("0")));
        QVERIFY(layers.contains(QStringLiteral("Cut - Through")));
        QVERIFY(layers.contains(QStringLiteral("Score - Etch")));
        QVERIFY(layers.contains(QStringLiteral("Heavy Fold")));

        // Score / Etch was hidden -> negative ACI!
        QVERIFY(layers.value(QStringLiteral("Score - Etch")).aci < 0);
        // Heavy Fold: dashed + 0.68 mm snapped to 70 + exact TrueColor.
        const LayerRec hf = layers.value(QStringLiteral("Heavy Fold"));
        QCOMPARE(hf.ltype, QStringLiteral("DASHED"));
        QCOMPARE(hf.lineweight, 70);
        QCOMPARE(hf.trueColor, dxf::trueColorValue(QColor(0x20, 0x90, 0x40)));
    }

    void yFlipAndEntityPrimitives()
    {
        Document doc;
        PageSetup page;
        page.sizeMm = QSizeF(200.0, 100.0);
        doc.setPage(page);

        doc.setActiveLayerIndex(0);
        doc.addEntities({
            Entity::makePoint(QPointF(30.0, 20.0)),
            Entity::makeLine(QPointF(10.0, 15.0), QPointF(90.0, 25.0)),
            Entity::makeCircle(QPointF(50.0, 30.0), 12.5),
            Entity::makePolyline({{0.0, 0.0}, {20.0, 0.0}, {20.0, 10.0}}, true),
            Entity::makeStroke({{5.0, 5.0}, {15.0, 15.0}, {25.0, 10.0}}, {0.3f, 0.7f, 1.0f}),
            Entity::makeText(QPointF(40.0, 60.0), QStringLiteral("PART-01"), 4.0),
        });

        const QVector<ParsedEntity> ents = extractEntities(parseDxf(dxf::write(doc)));
        QCOMPARE(ents.size(), 6);

        // POINT: (30, 100 - 20) = (30, 80)
        QCOMPARE(ents[0].type, QStringLiteral("POINT"));
        QVERIFY(std::abs(ents[0].dbl(10) - 30.0) < 1e-5);
        QVERIFY(std::abs(ents[0].dbl(20) - 80.0) < 1e-5);

        // LINE: (10, 85) -> (90, 75)
        QCOMPARE(ents[1].type, QStringLiteral("LINE"));
        QCOMPARE(ents[1].layer, QStringLiteral("Cut - Through"));
        QVERIFY(std::abs(ents[1].dbl(10) - 10.0) < 1e-5);
        QVERIFY(std::abs(ents[1].dbl(20) - 85.0) < 1e-5);
        QVERIFY(std::abs(ents[1].dbl(11) - 90.0) < 1e-5);
        QVERIFY(std::abs(ents[1].dbl(21) - 75.0) < 1e-5);

        // CIRCLE: (50, 70), r = 12.5
        QCOMPARE(ents[2].type, QStringLiteral("CIRCLE"));
        QVERIFY(std::abs(ents[2].dbl(10) - 50.0) < 1e-5);
        QVERIFY(std::abs(ents[2].dbl(20) - 70.0) < 1e-5);
        QVERIFY(std::abs(ents[2].dbl(40) - 12.5) < 1e-5);

        // Closed Polyline -> LWPOLYLINE with flag 70 = 1
        QCOMPARE(ents[3].type, QStringLiteral("LWPOLYLINE"));
        QCOMPARE(ents[3].integer(90), 3);
        QCOMPARE(ents[3].integer(70), 1);
        QVERIFY(std::abs(ents[3].dbl(10, 2) - 20.0) < 1e-5);
        QVERIFY(std::abs(ents[3].dbl(20, 2) - 90.0) < 1e-5);

        // Stroke -> open LWPOLYLINE with flag 70 = 0
        QCOMPARE(ents[4].type, QStringLiteral("LWPOLYLINE"));
        QCOMPARE(ents[4].integer(90), 3);
        QCOMPARE(ents[4].integer(70), 0);

        // TEXT
        QCOMPARE(ents[5].type, QStringLiteral("TEXT"));
        QCOMPARE(ents[5].str(1), QStringLiteral("PART-01"));
        QVERIFY(std::abs(ents[5].dbl(40) - 4.0) < 1e-5);
    }

    void arcAnglesMatchGeometryUnderYFlip()
    {
        Document doc;
        PageSetup page;
        page.sizeMm = QSizeF(200.0, 150.0);
        doc.setPage(page);

        const QVector<Entity> arcs = {
            Entity::makeArc(QPointF(60.0, 50.0), 20.0, 30.0, 110.0),    // CW in y-down
            Entity::makeArc(QPointF(120.0, 70.0), 15.0, 45.0, -135.0),  // CCW in y-down
            Entity::makeArc(QPointF(80.0, 100.0), 25.0, 330.0, 80.0),   // wraps across 0 deg
            Entity::makeArc(QPointF(140.0, 110.0), 18.0, 20.0, -250.0), // large >180 deg arc
        };
        doc.addEntities(arcs);

        const QVector<ParsedEntity> ents = extractEntities(parseDxf(dxf::write(doc)));
        QCOMPARE(ents.size(), arcs.size());

        const double pageH = page.sizeMm.height();
        for (int i = 0; i < arcs.size(); ++i) {
            const Entity &orig = arcs[i];
            const ParsedEntity &de = ents[i];
            QCOMPARE(de.type, QStringLiteral("ARC"));

            const double cx = de.dbl(10);
            const double cy = de.dbl(20);
            const double r = de.dbl(40);
            const double a0 = de.dbl(50); // DXF CCW start angle in y-up
            const double a1 = de.dbl(51); // DXF CCW end angle in y-up

            double ccwSpan = geom::normalizeDeg(a1 - a0);
            if (ccwSpan < 1e-9)
                ccwSpan = 360.0;
            QVERIFY(std::abs(ccwSpan - std::abs(orig.spanDeg)) < 1e-4);

            // Reconstruct DXF start, mid, and end points and un-flip Y back to FabCAD space.
            const auto dxfPtToFab = [&](double deg) {
                const double rad = geom::degToRad(deg);
                const double x = cx + r * std::cos(rad);
                const double yDxf = cy + r * std::sin(rad);
                return QPointF(x, pageH - yDxf);
            };

            const QPointF fabStart = orig.handlePos(1);
            const QPointF fabMid = geom::pointAtAngle(orig.pts[0], orig.radius, orig.startDeg + orig.spanDeg * 0.5);
            const QPointF fabEnd = orig.handlePos(2);

            const QPointF dxfP0 = dxfPtToFab(a0);
            const QPointF dxfMid = dxfPtToFab(a0 + ccwSpan * 0.5);
            const QPointF dxfP1 = dxfPtToFab(a0 + ccwSpan);

            // Midpoint of the arc locus must match identically; endpoints match either (P0,P1) or (P1,P0).
            QVERIFY(geom::distance(dxfMid, fabMid) < 1e-4);
            const bool forwardMatch = geom::distance(dxfP0, fabStart) < 1e-4 && geom::distance(dxfP1, fabEnd) < 1e-4;
            const bool swappedMatch = geom::distance(dxfP0, fabEnd) < 1e-4 && geom::distance(dxfP1, fabStart) < 1e-4;
            QVERIFY(forwardMatch || swappedMatch);
        }
    }

    void optionsFilterConstructionStrokesAndText()
    {
        Document doc;
        // Layer 0 = Cut / Through; Layer 4 = Construction / Ref
        Entity regularLine = Entity::makeLine({0, 0}, {50, 0});
        Entity constrLine = Entity::makeLine({0, 10}, {50, 10});
        constrLine.construction = true;
        Entity stroke = Entity::makeStroke({{0, 20}, {20, 25}}, {0.5f, 1.0f});
        Entity text = Entity::makeText({0, 30}, QStringLiteral("Note"), 3.5);
        doc.setActiveLayerIndex(0);
        doc.addEntities({regularLine, constrLine, stroke, text});

        doc.setActiveLayerIndex(4); // Construction / Ref layer
        doc.addEntities({Entity::makeCircle({25, 25}, 10.0)});

        // Default options: construction excluded, strokes & text included -> 3 entities
        {
            const QVector<ParsedEntity> ents = extractEntities(parseDxf(dxf::write(doc)));
            QCOMPARE(ents.size(), 3);
        }

        // Exclude strokes & text as well -> only 1 regular LINE
        {
            dxf::Options opt;
            opt.includeConstruction = false;
            opt.includeStrokes = false;
            opt.includeText = false;
            const QVector<ParsedEntity> ents = extractEntities(parseDxf(dxf::write(doc, opt)));
            QCOMPARE(ents.size(), 1);
            QCOMPARE(ents[0].type, QStringLiteral("LINE"));
        }

        // Include construction -> all 5 entities, with DASHED linetype on construction line
        {
            dxf::Options opt;
            opt.includeConstruction = true;
            const QVector<ParsedEntity> ents = extractEntities(parseDxf(dxf::write(doc, opt)));
            QCOMPARE(ents.size(), 5);
            QCOMPARE(ents[1].linetype, QStringLiteral("DASHED"));
        }

        // File write smoke test
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("bracket.dxf"));
        QString err;
        QVERIFY2(dxf::writeFile(doc, path, {}, &err), qPrintable(err));
        QVERIFY(QFile::exists(path));

        const QString dumpDir = qEnvironmentVariable("FAB_DUMP_DXF_DIR");
        if (!dumpDir.isEmpty()) {
            dxf::Options fullOpt;
            fullOpt.includeConstruction = true;
            fullOpt.includeStrokes = true;
            fullOpt.includeText = true;
            Document auditDoc;
            auditDoc.setLayerVisible(1, false);
            auditDoc.setActiveLayerIndex(0);
            auditDoc.addEntities({
                Entity::makePoint({12.5, 18.0}),
                Entity::makeLine({10.0, 10.0}, {190.0, 10.0}),
                Entity::makeCircle({80.0, 60.0}, 25.0),
                Entity::makeArc({140.0, 60.0}, 20.0, 30.0, 120.0),
                Entity::makeArc({140.0, 110.0}, 15.0, 15.0, -210.0),
                Entity::makePolyline({{10.0, 120.0}, {60.0, 120.0}, {60.0, 170.0}, {10.0, 170.0}}, true),
                Entity::makePolyline({{75.0, 120.0}, {95.0, 145.0}, {115.0, 125.0}}, false),
                Entity::makeStroke({{120.0, 150.0}, {135.0, 155.0}, {150.0, 148.0}}, {0.2f, 0.8f, 1.0f}),
                Entity::makeText({20.0, 185.0}, QStringLiteral("FabCAD R2000 Audit\nLine 2"), 4.0),
            });
            Entity cEnt = Entity::makeLine({0.0, 100.0}, {297.0, 100.0});
            cEnt.construction = true;
            auditDoc.addEntities({cEnt});
            QVERIFY2(dxf::writeFile(auditDoc, dumpDir + QStringLiteral("/audit_full.dxf"), fullOpt, &err),
                     qPrintable(err));
            QVERIFY2(dxf::writeFile(auditDoc, dumpDir + QStringLiteral("/audit_cam.dxf"), {}, &err),
                     qPrintable(err));
        }
    }
};

QTEST_GUILESS_MAIN(TstDxf)
#include "tst_dxf.moc"
