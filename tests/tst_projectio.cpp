#include "document.h"
#include "projectio.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>
#include <QUndoStack>

#include <cmath>

using namespace fab;

namespace {

void populateRichDocument(Document &doc)
{
    PageSetup page;
    page.sizeMm = QSizeF(420.0, 297.0);
    page.drawingScale = 25.0;
    page.unit = Unit::Centimetre;

    ViewState view;
    view.pxPerMm = 7.123456;
    view.offsetPx = QPointF(-42.56789, 108.11119);

    Layer cut;
    cut.id = 10;
    cut.name = QStringLiteral("Cut / Through");
    cut.color = QColor(0xE6, 0x00, 0x00, 0xFF);
    cut.lineWeightMm = 0.35;
    cut.dashed = false;
    cut.visible = true;
    cut.locked = false;
    cut.op = CamOp::Cut;

    Entity pt = Entity::makePoint(QPointF(5.123456, 8.654321));
    pt.id = 101;
    Entity line1 = Entity::makeLine(QPointF(10.0, 20.0), QPointF(110.0, 20.0));
    line1.id = 102;
    Entity line2 = Entity::makeLine(QPointF(110.0, 20.0), QPointF(110.0, 80.0));
    line2.id = 103;
    line2.construction = true;
    Entity circle = Entity::makeCircle(QPointF(60.0, 50.0), 15.25);
    circle.id = 104;
    Entity arcCw = Entity::makeArc(QPointF(160.0, 60.0), 22.5, 30.12345, 115.67891);
    arcCw.id = 105;
    Entity arcCcw = Entity::makeArc(QPointF(210.0, 60.0), 18.0, 15.0, -95.5);
    arcCcw.id = 106;

    cut.entities = {pt, line1, line2, circle, arcCw, arcCcw};

    Layer notes;
    notes.id = 25;
    notes.name = QStringLiteral("Custom Notes");
    notes.color = QColor(0x15, 0x65, 0xC0, 0x80);
    notes.lineWeightMm = 0.5;
    notes.dashed = true;
    notes.visible = false;
    notes.locked = true;
    notes.op = CamOp::Notes;

    Entity polyClosed = Entity::makePolyline({{10.0, 120.0}, {40.0, 120.0}, {25.0, 150.0}}, true);
    polyClosed.id = 201;
    Entity polyOpen = Entity::makePolyline({{60.0, 120.0}, {85.0, 135.0}, {100.0, 125.0}}, false);
    polyOpen.id = 202;
    Entity stroke = Entity::makeStroke({{120.0, 130.0}, {125.5, 132.25}, {131.0, 129.75}},
                                       {0.15f, 0.654321f, 1.0f});
    stroke.id = 203;
    Entity txt = Entity::makeText(QPointF(150.0, 120.0),
                                  QStringLiteral("Bracket \u2014 3.0 mm Al\nRev B"), 4.25);
    txt.id = 204;

    notes.entities = {polyClosed, polyOpen, stroke, txt};

    Constraint cHoriz;
    cHoriz.id = 1;
    cHoriz.type = ConstraintType::Horizontal;
    cHoriz.refs = {{102, -1}};

    Constraint cCoinc;
    cCoinc.id = 2;
    cCoinc.type = ConstraintType::Coincident;
    cCoinc.refs = {{102, 1}, {103, 0}};

    Constraint cLen;
    cLen.id = 3;
    cLen.type = ConstraintType::Length;
    cLen.refs = {{102, -1}};
    cLen.value = 100.0;
    cLen.labelOffsetMm = QPointF(0.0, -8.5);

    Constraint cRad;
    cRad.id = 4;
    cRad.type = ConstraintType::Radius;
    cRad.refs = {{104, -1}};
    cRad.value = 15.25;
    cRad.labelOffsetMm = QPointF(12.12345, -6.54321);

    doc.loadContent(page, {cut, notes}, {cHoriz, cCoinc, cLen, cRad}, 1, view);
}

} // namespace

class TstProjectio : public QObject
{
    Q_OBJECT
private slots:
    void roundTripIsByteIdentical()
    {
        Document a;
        populateRichDocument(a);

        const QByteArray first = projectio::toJson(a);
        QVERIFY(!first.isEmpty());

        const QJsonObject root = QJsonDocument::fromJson(first).object();
        QCOMPARE(root.value(QStringLiteral("format")).toString(), QStringLiteral("fabcad"));
        QCOMPARE(root.value(QStringLiteral("version")).toInt(), projectio::kFormatVersion);

        Document b;
        QString err;
        QVERIFY2(projectio::fromJson(first, &b, &err), qPrintable(err));

        const QByteArray second = projectio::toJson(b);
        QCOMPARE(second, first);
    }

    void roundTripPreservesAllState()
    {
        Document a;
        populateRichDocument(a);

        Document b;
        QString err;
        QVERIFY2(projectio::fromJson(projectio::toJson(a), &b, &err), qPrintable(err));

        QCOMPARE(b.page().sizeMm, QSizeF(420.0, 297.0));
        QCOMPARE(b.page().drawingScale, 25.0);
        QCOMPARE(b.page().unit, Unit::Centimetre);

        QVERIFY(std::abs(b.view().pxPerMm - 7.1235) < 1e-6);
        QVERIFY(std::abs(b.view().offsetPx.x() - (-42.5679)) < 1e-6);
        QVERIFY(std::abs(b.view().offsetPx.y() - 108.1112) < 1e-6);

        QCOMPARE(b.activeLayerIndex(), 1);
        QCOMPARE(b.layerCount(), 2);
        QCOMPARE(b.entityCount(), 10);
        QCOMPARE(b.constraints().size(), 4);

        const Layer &l0 = b.layer(0);
        QCOMPARE(l0.id, LayerId(10));
        QCOMPARE(l0.name, QStringLiteral("Cut / Through"));
        QCOMPARE(l0.color, QColor(0xE6, 0x00, 0x00, 0xFF));
        QCOMPARE(l0.lineWeightMm, 0.35);
        QVERIFY(!l0.dashed);
        QVERIFY(l0.visible);
        QVERIFY(!l0.locked);
        QCOMPARE(l0.op, CamOp::Cut);

        const Layer &l1 = b.layer(1);
        QCOMPARE(l1.id, LayerId(25));
        QCOMPARE(l1.name, QStringLiteral("Custom Notes"));
        QCOMPARE(l1.color.alpha(), 0x80);
        QCOMPARE(l1.color.red(), 0x15);
        QCOMPARE(l1.lineWeightMm, 0.5);
        QVERIFY(l1.dashed);
        QVERIFY(!l1.visible);
        QVERIFY(l1.locked);
        QCOMPARE(l1.op, CamOp::Notes);

        const Entity *line2 = b.entity(103);
        QVERIFY(line2 != nullptr);
        QVERIFY(line2->construction);

        const Entity *arc = b.entity(105);
        QVERIFY(arc != nullptr);
        QCOMPARE(arc->type, EntityType::Arc);
        QVERIFY(std::abs(arc->radius - 22.5) < 1e-6);
        QVERIFY(std::abs(arc->startDeg - 30.1235) < 1e-4);
        QVERIFY(std::abs(arc->spanDeg - 115.6789) < 1e-4);

        const Entity *poly = b.entity(201);
        QVERIFY(poly != nullptr);
        QVERIFY(poly->closed);

        const Entity *stroke = b.entity(203);
        QVERIFY(stroke != nullptr);
        QCOMPARE(stroke->pressure.size(), 3);
        QVERIFY(std::abs(stroke->pressure[1] - 0.6543f) < 1e-4f);

        const Entity *txt = b.entity(204);
        QVERIFY(txt != nullptr);
        QCOMPARE(txt->text, QStringLiteral("Bracket \u2014 3.0 mm Al\nRev B"));
        QCOMPARE(txt->textSizeMm, 4.25);

        const Constraint *cRad = b.constraint(4);
        QVERIFY(cRad != nullptr);
        QCOMPARE(cRad->type, ConstraintType::Radius);
        QCOMPARE(cRad->refs.size(), 1);
        QCOMPARE(cRad->refs[0], (EntityRef{104, -1}));
        QCOMPARE(cRad->value, 15.25);
        QVERIFY(std::abs(cRad->labelOffsetMm.x() - 12.1235) < 1e-4);
        QVERIFY(std::abs(cRad->labelOffsetMm.y() - (-6.5432)) < 1e-4);

        // Fresh undo stack and non-colliding future IDs.
        QVERIFY(!b.undoStack()->canUndo());
        QVERIFY(b.allocateEntityId() > 204);
        QVERIFY(b.allocateLayerId() > 25);
        QVERIFY(b.allocateConstraintId() > 4);
    }

    void fileSaveAndLoadAtomic()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString path = dir.filePath(QStringLiteral("test_part.fabcad"));

        Document a;
        populateRichDocument(a);

        QString err;
        QVERIFY2(projectio::saveFile(a, path, &err), qPrintable(err));

        Document b;
        QVERIFY2(projectio::loadFile(&b, path, &err), qPrintable(err));
        QCOMPARE(projectio::toJson(b), projectio::toJson(a));

        // Loading non-existent file fails cleanly.
        QVERIFY(!projectio::loadFile(&b, dir.filePath(QStringLiteral("missing.fabcad")), &err));
        QVERIFY(!err.isEmpty());
    }

    void rejectsFutureVersion()
    {
        QJsonObject root;
        root[QStringLiteral("format")] = QStringLiteral("fabcad");
        root[QStringLiteral("version")] = projectio::kFormatVersion + 1;

        Document doc;
        QString err;
        QVERIFY(!projectio::fromJson(QJsonDocument(root).toJson(), &doc, &err));
        QVERIFY2(err.contains(QStringLiteral("newer"), Qt::CaseInsensitive), qPrintable(err));
    }

    void rejectsMalformedInputsAndPreservesExistingDoc()
    {
        Document doc;
        populateRichDocument(doc);
        const int origEntities = doc.entityCount();

        QString err;
        QVERIFY(!projectio::fromJson("not json {{{", &doc, &err));
        QVERIFY(!projectio::fromJson("[1, 2, 3]", &doc, &err));
        QVERIFY(!projectio::fromJson(R"({"format":"recad","version":1})", &doc, &err));
        QVERIFY(!projectio::fromJson(R"({"format":"fabcad"})", &doc, &err));
        QVERIFY(!projectio::fromJson(R"({"format":"fabcad","version":0})", &doc, &err));
        QVERIFY(!projectio::fromJson(R"({"format":"fabcad","version":1.5})", &doc, &err));
        QVERIFY(!projectio::fromJson(R"({"format":"fabcad","version":1,"page":{"width":0,"height":210}})", &doc, &err));
        QVERIFY(!projectio::fromJson(R"({"format":"fabcad","version":1,"page":{"width":297,"height":-10}})", &doc, &err));
        QVERIFY(!projectio::fromJson(R"({"format":"fabcad","version":1,"page":{"width":297,"height":210,"scale":0}})",
                                     &doc, &err));
        QVERIFY(!projectio::fromJson(R"({"format":"fabcad","version":1,"page":"bad"})", &doc, &err));

        // Failed loads must never clobber the existing document.
        QCOMPARE(doc.entityCount(), origEntities);
    }

    void skipsUnknownTypesAndDropsDanglingConstraints()
    {
        const QByteArray json = R"({
            "format": "fabcad",
            "version": 1,
            "page": {"width": 200, "height": 150, "scale": 1, "unit": "mm"},
            "layers": [{
                "id": 1,
                "name": "Cut",
                "color": "#FFE60000",
                "lineWeight": 0.35,
                "op": "cut",
                "entities": [
                    {"id": 10, "type": "line", "pts": [0, 0, 50, 0]},
                    {"id": 11, "type": "nurbs_hyperbola", "pts": [0, 0, 10, 10]},
                    {"id": 12, "type": "circle", "pts": [25, 25], "radius": 10}
                ]
            }],
            "constraints": [
                {"id": 1, "type": "horizontal", "refs": [[10, -1]], "value": 0, "labelOffset": [0, 0]},
                {"id": 2, "type": "wormholeLink", "refs": [[10, -1]], "value": 0, "labelOffset": [0, 0]},
                {"id": 3, "type": "coincident", "refs": [[10, 0], [9999, 0]], "value": 0, "labelOffset": [0, 0]},
                {"id": 4, "type": "fixed", "refs": [[10, 99]], "value": 0, "labelOffset": [0, 0]},
                {"id": 5, "type": "radius", "refs": [[12, -1]], "value": 10, "labelOffset": [2, -3]}
            ]
        })";

        Document doc;
        QString err;
        QVERIFY2(projectio::fromJson(json, &doc, &err), qPrintable(err));
        QCOMPARE(doc.entityCount(), 2);
        QVERIFY(doc.entity(10) != nullptr);
        QVERIFY(doc.entity(12) != nullptr);
        QCOMPARE(doc.constraints().size(), 2);
        QVERIFY(doc.constraint(1) != nullptr);
        QVERIFY(doc.constraint(5) != nullptr);
        QVERIFY(doc.constraint(3) == nullptr);
        QVERIFY(doc.constraint(4) == nullptr);
    }

    void emptyLayersFallBackToPresetLayers()
    {
        Document doc;
        QString err;
        QVERIFY2(projectio::fromJson(R"({"format":"fabcad","version":1,"layers":[]})", &doc, &err), qPrintable(err));
        QCOMPARE(doc.layerCount(), fabricationPresetLayers().size());
    }
};

QTEST_GUILESS_MAIN(TstProjectio)
#include "tst_projectio.moc"
