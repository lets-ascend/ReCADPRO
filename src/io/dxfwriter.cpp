#include "dxfwriter.h"

#include "document.h"
#include "geometry.h"

#include <QCoreApplication>
#include <QHash>
#include <QSaveFile>
#include <QSet>
#include <QStringList>
#include <QTextStream>

#include <algorithm>
#include <cmath>
#include <limits>

namespace fab::dxf {

namespace {

QString tr(const char *s)
{
    return QCoreApplication::translate("fab::dxf", s);
}

void setError(QString *error, const QString &msg)
{
    if (error)
        *error = msg;
}

struct Rgb {
    quint8 r;
    quint8 g;
    quint8 b;
};

// Official AutoCAD Color Index (ACI) 1..255 RGB palette.
constexpr Rgb kAciPalette[255] = {
    {255, 0, 0},     {255, 255, 0},   {0, 255, 0},     {0, 255, 255},   {0, 0, 255},     {255, 0, 255},
    {255, 255, 255}, {128, 128, 128}, {192, 192, 192}, {255, 0, 0},     {255, 127, 127}, {165, 0, 0},
    {165, 82, 82},   {127, 0, 0},     {127, 63, 63},   {76, 0, 0},      {76, 38, 38},    {38, 0, 0},
    {38, 19, 19},    {255, 63, 0},    {255, 159, 127}, {165, 41, 0},    {165, 103, 82},  {127, 31, 0},
    {127, 79, 63},   {76, 19, 0},     {76, 47, 38},    {38, 9, 0},      {38, 23, 19},    {255, 127, 0},
    {255, 191, 127}, {165, 82, 0},    {165, 124, 82},  {127, 63, 0},    {127, 95, 63},   {76, 38, 0},
    {76, 57, 38},    {38, 19, 0},     {38, 28, 19},    {255, 191, 0},   {255, 223, 127}, {165, 124, 0},
    {165, 145, 82},  {127, 95, 0},    {127, 111, 63},  {76, 57, 0},     {76, 66, 38},    {38, 28, 0},
    {38, 33, 19},    {255, 255, 0},   {255, 255, 127}, {165, 165, 0},   {165, 165, 82},  {127, 127, 0},
    {127, 127, 63},  {76, 76, 0},     {76, 76, 38},    {38, 38, 0},     {38, 38, 19},    {191, 255, 0},
    {223, 255, 127}, {124, 165, 0},   {145, 165, 82},  {95, 127, 0},    {111, 127, 63},  {57, 76, 0},
    {66, 76, 38},    {28, 38, 0},     {33, 38, 19},    {127, 255, 0},   {191, 255, 127}, {82, 165, 0},
    {124, 165, 82},  {63, 127, 0},    {95, 127, 63},   {38, 76, 0},     {57, 76, 38},    {19, 38, 0},
    {28, 38, 19},    {63, 255, 0},    {159, 255, 127}, {41, 165, 0},    {103, 165, 82},  {31, 127, 0},
    {79, 127, 63},   {19, 76, 0},     {47, 76, 38},    {9, 38, 0},      {23, 38, 19},    {0, 255, 0},
    {127, 255, 127}, {0, 165, 0},     {82, 165, 82},   {0, 127, 0},     {63, 127, 63},   {0, 76, 0},
    {38, 76, 38},    {0, 38, 0},      {19, 38, 19},    {0, 255, 63},    {127, 255, 159}, {0, 165, 41},
    {82, 165, 103},  {0, 127, 31},    {63, 127, 79},   {0, 76, 19},     {38, 76, 47},    {0, 38, 9},
    {19, 88, 23},    {0, 255, 127},   {127, 255, 191}, {0, 165, 82},    {82, 165, 124},  {0, 127, 63},
    {63, 127, 95},   {0, 76, 38},     {38, 76, 57},    {0, 38, 19},     {19, 88, 28},    {0, 255, 191},
    {127, 255, 223}, {0, 165, 124},   {82, 165, 145},  {0, 127, 95},    {63, 127, 111},  {0, 76, 57},
    {38, 76, 66},    {0, 38, 28},     {19, 88, 88},    {0, 255, 255},   {127, 255, 255}, {0, 165, 165},
    {82, 165, 165},  {0, 127, 127},   {63, 127, 127},  {0, 76, 76},     {38, 76, 76},    {0, 38, 38},
    {19, 88, 88},    {0, 191, 255},   {127, 223, 255}, {0, 124, 165},   {82, 145, 165},  {0, 95, 127},
    {63, 111, 127},  {0, 57, 76},     {38, 66, 126},   {0, 28, 38},     {19, 88, 88},    {0, 127, 255},
    {127, 191, 255}, {0, 82, 165},    {82, 124, 165},  {0, 63, 127},    {63, 95, 127},   {0, 38, 76},
    {38, 57, 126},   {0, 19, 38},     {19, 28, 88},    {0, 63, 255},    {127, 159, 255}, {0, 41, 165},
    {82, 103, 165},  {0, 31, 127},    {63, 79, 127},   {0, 19, 76},     {38, 47, 126},   {0, 9, 38},
    {19, 23, 88},    {0, 0, 255},     {127, 127, 255}, {0, 0, 165},     {82, 82, 165},   {0, 0, 127},
    {63, 63, 127},   {0, 0, 76},      {38, 38, 126},   {0, 0, 38},      {19, 19, 88},    {63, 0, 255},
    {159, 127, 255}, {41, 0, 165},    {103, 82, 165},  {31, 0, 127},    {79, 63, 127},   {19, 0, 76},
    {47, 38, 126},   {9, 0, 38},      {23, 19, 88},    {127, 0, 255},   {191, 127, 255}, {82, 0, 165},
    {124, 82, 165},  {63, 0, 127},    {95, 63, 127},   {38, 0, 76},     {57, 38, 126},   {19, 0, 38},
    {28, 19, 88},    {191, 0, 255},   {223, 127, 255}, {124, 0, 165},   {145, 82, 165},  {95, 0, 127},
    {111, 63, 127},  {57, 0, 76},     {66, 38, 76},    {28, 0, 38},     {88, 19, 88},    {255, 0, 255},
    {255, 127, 255}, {165, 0, 165},   {165, 82, 165},  {127, 0, 127},   {127, 63, 127},  {76, 0, 76},
    {76, 38, 76},    {38, 0, 38},     {88, 19, 88},    {255, 0, 191},   {255, 127, 223}, {165, 0, 124},
    {165, 82, 145},  {127, 0, 95},    {127, 63, 111},  {76, 0, 57},     {76, 38, 66},    {38, 0, 28},
    {88, 19, 88},    {255, 0, 127},   {255, 127, 191}, {165, 0, 82},    {165, 82, 124},  {127, 0, 63},
    {127, 63, 95},   {76, 0, 38},     {76, 38, 57},    {38, 0, 19},     {88, 19, 28},    {255, 0, 63},
    {255, 127, 159}, {165, 0, 41},    {165, 82, 103},  {127, 0, 31},    {127, 63, 79},   {76, 0, 19},
    {76, 38, 47},    {38, 0, 9},      {88, 19, 23},    {51, 51, 51},    {101, 101, 101}, {102, 102, 102},
    {153, 153, 153}, {204, 204, 204}, {255, 255, 255},
};

int snapDxfLineweight(double mm)
{
    static constexpr int kAllowed[] = {13, 18, 25, 35, 50, 70, 100};
    const double target = mm * 100.0;
    int best = kAllowed[0];
    double bestDiff = std::abs(target - best);
    for (int w : kAllowed) {
        const double diff = std::abs(target - w);
        if (diff < bestDiff) {
            bestDiff = diff;
            best = w;
        }
    }
    return best;
}

QString fmtDbl(double v)
{
    if (!std::isfinite(v))
        return QStringLiteral("0.0");
    const double r = std::round(v * 1000000.0) / 1000000.0;
    if (std::abs(r) < 1e-12)
        return QStringLiteral("0.0");
    QString s = QString::number(r, 'f', 6);
    while (s.endsWith(QLatin1Char('0')))
        s.chop(1);
    if (s.endsWith(QLatin1Char('.')))
        s += QLatin1Char('0');
    return s;
}

QString cleanSingleLine(QString s)
{
    s.replace(QLatin1Char('\r'), QLatin1Char(' '));
    s.replace(QLatin1Char('\n'), QLatin1Char(' '));
    return s;
}

// Preserves human-readable layer names (spaces, case, parentheses, hyphens) while
// replacing only the characters AutoCAD R2000 forbids in AcDbSymbolTable names.
QString cleanLayerName(const QString &raw)
{
    QString out;
    out.reserve(raw.size());
    for (QChar ch : raw) {
        const ushort u = ch.unicode();
        if (u < 32) {
            out += QLatin1Char(' ');
            continue;
        }
        switch (u) {
        case '<':
        case '>':
        case '/':
        case '\\':
        case '"':
        case ':':
        case ';':
        case '?':
        case '*':
        case '|':
        case '=':
        case '\'':
            out += QLatin1Char('-');
            break;
        default:
            out += ch;
            break;
        }
    }
    return out.trimmed();
}

class DxfStream
{
public:
    void tag(int code, const QString &val)
    {
        if (code < 10)
            m_buf += QStringLiteral("  %1\n%2\n").arg(code).arg(val);
        else if (code < 100)
            m_buf += QStringLiteral(" %1\n%2\n").arg(code).arg(val);
        else
            m_buf += QStringLiteral("%1\n%2\n").arg(code).arg(val);
    }

    void tag(int code, const char *val) { tag(code, QString::fromLatin1(val)); }
    void tagInt(int code, int val) { tag(code, QString::number(val)); }
    void tagDbl(int code, double val) { tag(code, fmtDbl(val)); }
    void tagPt2(int baseCode, double x, double y)
    {
        tagDbl(baseCode, x);
        tagDbl(baseCode + 10, y);
    }
    void tagPt3(int baseCode, double x, double y, double z = 0.0)
    {
        tagDbl(baseCode, x);
        tagDbl(baseCode + 10, y);
        tagDbl(baseCode + 20, z);
    }

    const QString &str() const { return m_buf; }

private:
    QString m_buf;
};

void writeLayoutObject(DxfStream &s, const QString &handle, const QString &ownerDictHandle,
                       const QString &layoutName, int tabOrder, double pageW, double pageH,
                       const QString &blockRecordHandle, bool modelSpace)
{
    s.tag(0, "LAYOUT");
    s.tag(5, handle);
    s.tag(330, ownerDictHandle);
    s.tag(100, "AcDbPlotSettings");
    s.tag(1, "");
    s.tag(2, "none_device");
    s.tag(4, "");
    s.tag(6, "");
    s.tagDbl(40, 0.0);
    s.tagDbl(41, 0.0);
    s.tagDbl(42, 0.0);
    s.tagDbl(43, 0.0);
    s.tagDbl(44, pageW);
    s.tagDbl(45, pageH);
    s.tagDbl(46, 0.0);
    s.tagDbl(47, 0.0);
    s.tagDbl(48, 0.0);
    s.tagDbl(49, 0.0);
    s.tagDbl(140, 0.0);
    s.tagDbl(141, 0.0);
    s.tagDbl(142, 1.0);
    s.tagDbl(143, 1.0);
    s.tagInt(70, modelSpace ? 1712 : 688);
    s.tagInt(72, 1);
    s.tagInt(73, 0);
    s.tagInt(74, 5);
    s.tag(7, "");
    s.tagInt(75, 16);
    s.tagDbl(147, 1.0);
    s.tagDbl(148, 0.0);
    s.tagDbl(149, 0.0);
    s.tag(100, "AcDbLayout");
    s.tag(1, layoutName);
    s.tagInt(70, 1);
    s.tagInt(71, tabOrder);
    s.tagPt2(10, 0.0, 0.0);
    s.tagPt2(11, pageW, pageH);
    s.tagPt3(12, 0.0, 0.0, 0.0);
    s.tagPt3(14, 0.0, 0.0, 0.0);
    s.tagPt3(15, pageW, pageH, 0.0);
    s.tagDbl(146, 0.0);
    s.tagPt3(13, 0.0, 0.0, 0.0);
    s.tagPt3(16, 1.0, 0.0, 0.0);
    s.tagPt3(17, 0.0, 1.0, 0.0);
    s.tagInt(76, 0);
    s.tag(330, blockRecordHandle);
}

} // namespace

int nearestAci(const QColor &color)
{
    const QColor rgb = color.toRgb();
    const int r = rgb.red();
    const int g = rgb.green();
    const int b = rgb.blue();

    // AutoCAD ACI 7 is the standard black/white index (renders black on white sheets,
    // white on dark CAD viewports).
    if (r < 20 && g < 20 && b < 20)
        return 7;

    int bestIndex = 7;
    int bestDist = std::numeric_limits<int>::max();
    for (int i = 0; i < 255; ++i) {
        const int dr = r - static_cast<int>(kAciPalette[i].r);
        const int dg = g - static_cast<int>(kAciPalette[i].g);
        const int db = b - static_cast<int>(kAciPalette[i].b);
        const int dist = dr * dr + dg * dg + db * db;
        if (dist < bestDist) {
            bestDist = dist;
            bestIndex = i + 1;
            if (dist == 0)
                break;
        }
    }
    return bestIndex;
}

int trueColorValue(const QColor &color)
{
    const QColor rgb = color.toRgb();
    return ((rgb.red() & 0xFF) << 16) | ((rgb.green() & 0xFF) << 8) | (rgb.blue() & 0xFF);
}

QByteArray write(const Document &doc, const Options &options)
{
    const double pageW = std::max(1.0, doc.page().sizeMm.width());
    const double pageH = std::max(1.0, doc.page().sizeMm.height());
    const auto flipY = [pageH](double y) { return pageH - y; };

    quint64 handleCounter = 0;
    const auto nextHandle = [&handleCounter]() {
        return QString::number(++handleCounter, 16).toUpper();
    };

    // Pre-allocate core structural handles.
    const QString hVportTable = nextHandle();
    const QString hLtypeTable = nextHandle();
    const QString hLayerTable = nextHandle();
    const QString hStyleTable = nextHandle();
    const QString hViewTable = nextHandle();
    const QString hUcsTable = nextHandle();
    const QString hAppIdTable = nextHandle();
    const QString hDimStyleTable = nextHandle();
    const QString hBlockRecordTable = nextHandle();

    const QString hRootDict = nextHandle();
    const QString hGroupDict = nextHandle();
    const QString hLayoutDict = nextHandle();
    const QString hPlotStyleDict = nextHandle();
    const QString hNormalPlotStyle = nextHandle();

    const QString hModelRecord = nextHandle();
    const QString hModelBegin = nextHandle();
    const QString hModelEnd = nextHandle();
    const QString hPaperRecord = nextHandle();
    const QString hPaperBegin = nextHandle();
    const QString hPaperEnd = nextHandle();
    const QString hModelLayout = nextHandle();
    const QString hPaperLayout = nextHandle();

    const QString hStandardStyle = nextHandle();

    // Build unique layer names preserving document layer names; ensure "0" exists.
    struct DxfLayerInfo {
        QString name;
        QColor color = QColor(0, 0, 0);
        double weightMm = 0.25;
        bool dashed = false;
        bool visible = true;
        bool hasTrueColor = false;
    };

    QVector<DxfLayerInfo> dxfLayers;
    QSet<QString> usedLayerNamesLower;
    QHash<int, QString> layerIndexToDxfName;

    int docZeroIndex = -1;
    for (int i = 0; i < doc.layerCount(); ++i) {
        if (cleanLayerName(doc.layer(i).name) == QLatin1String("0")) {
            docZeroIndex = i;
            break;
        }
    }

    if (docZeroIndex >= 0) {
        const Layer &l0 = doc.layer(docZeroIndex);
        dxfLayers.append({QStringLiteral("0"), l0.color, l0.lineWeightMm, l0.dashed, l0.visible, true});
        layerIndexToDxfName.insert(docZeroIndex, QStringLiteral("0"));
    } else {
        dxfLayers.append({QStringLiteral("0"), QColor(0, 0, 0), 0.25, false, true, false});
    }
    usedLayerNamesLower.insert(QStringLiteral("0"));

    for (int i = 0; i < doc.layerCount(); ++i) {
        if (i == docZeroIndex)
            continue;
        const Layer &l = doc.layer(i);
        QString baseName = cleanLayerName(l.name);
        if (baseName.isEmpty())
            baseName = QStringLiteral("Layer");
        QString finalName = baseName;
        int suffix = 2;
        while (usedLayerNamesLower.contains(finalName.toLower()))
            finalName = QStringLiteral("%1 (%2)").arg(baseName).arg(suffix++);
        usedLayerNamesLower.insert(finalName.toLower());
        layerIndexToDxfName.insert(i, finalName);
        dxfLayers.append({finalName, l.color, l.lineWeightMm, l.dashed, l.visible, true});
    }

    DxfStream body;

    // --- CLASSES -------------------------------------------------------------
    body.tag(0, "SECTION");
    body.tag(2, "CLASSES");

    const auto writeClass = [&body](const char *dxfName, const char *cppName) {
        body.tag(0, "CLASS");
        body.tag(1, dxfName);
        body.tag(2, cppName);
        body.tag(3, "ObjectDBX Classes");
        body.tagInt(90, 0);
        body.tagInt(280, 0);
        body.tagInt(281, 0);
    };
    writeClass("ACDBDICTIONARYWDFLT", "AcDbDictionaryWithDefault");
    writeClass("ACDBPLACEHOLDER", "AcDbPlaceHolder");
    writeClass("LAYOUT", "AcDbLayout");

    body.tag(0, "ENDSEC");

    // --- TABLES --------------------------------------------------------------
    body.tag(0, "SECTION");
    body.tag(2, "TABLES");

    // VPORT
    body.tag(0, "TABLE");
    body.tag(2, "VPORT");
    body.tag(5, hVportTable);
    body.tag(330, "0");
    body.tag(100, "AcDbSymbolTable");
    body.tagInt(70, 1);

    body.tag(0, "VPORT");
    body.tag(5, nextHandle());
    body.tag(330, hVportTable);
    body.tag(100, "AcDbSymbolTableRecord");
    body.tag(100, "AcDbViewportTableRecord");
    body.tag(2, "*Active");
    body.tagInt(70, 0);
    body.tagPt2(10, 0.0, 0.0);
    body.tagPt2(11, 1.0, 1.0);
    body.tagPt2(12, pageW * 0.5, pageH * 0.5);
    body.tagPt2(13, 0.0, 0.0);
    body.tagPt2(14, 5.0, 5.0);
    body.tagPt2(15, 5.0, 5.0);
    body.tagPt3(16, 0.0, 0.0, 1.0);
    body.tagPt3(17, 0.0, 0.0, 0.0);
    body.tagDbl(40, pageH);
    body.tagDbl(41, pageW / pageH);
    body.tagDbl(42, 50.0);
    body.tagDbl(43, 0.0);
    body.tagDbl(44, 0.0);
    body.tagDbl(50, 0.0);
    body.tagDbl(51, 0.0);
    body.tagInt(71, 0);
    body.tagInt(72, 1000);
    body.tagInt(73, 1);
    body.tagInt(74, 3);
    body.tagInt(75, 0);
    body.tagInt(76, 0);
    body.tagInt(77, 0);
    body.tagInt(78, 0);
    body.tagInt(281, 0);
    body.tagInt(65, 1);
    body.tagPt3(110, 0.0, 0.0, 0.0);
    body.tagPt3(111, 1.0, 0.0, 0.0);
    body.tagPt3(112, 0.0, 1.0, 0.0);
    body.tagInt(79, 0);
    body.tagDbl(146, 0.0);
    body.tag(0, "ENDTAB");

    // LTYPE: ByBlock, ByLayer, Continuous, DASHED
    body.tag(0, "TABLE");
    body.tag(2, "LTYPE");
    body.tag(5, hLtypeTable);
    body.tag(330, "0");
    body.tag(100, "AcDbSymbolTable");
    body.tagInt(70, 4);

    const auto writeSimpleLtype = [&](const char *name, const char *desc) {
        body.tag(0, "LTYPE");
        body.tag(5, nextHandle());
        body.tag(330, hLtypeTable);
        body.tag(100, "AcDbSymbolTableRecord");
        body.tag(100, "AcDbLinetypeTableRecord");
        body.tag(2, name);
        body.tagInt(70, 0);
        body.tag(3, desc);
        body.tagInt(72, 65);
        body.tagInt(73, 0);
        body.tagDbl(40, 0.0);
    };
    writeSimpleLtype("ByBlock", "");
    writeSimpleLtype("ByLayer", "");
    writeSimpleLtype("Continuous", "Solid line");

    body.tag(0, "LTYPE");
    body.tag(5, nextHandle());
    body.tag(330, hLtypeTable);
    body.tag(100, "AcDbSymbolTableRecord");
    body.tag(100, "AcDbLinetypeTableRecord");
    body.tag(2, "DASHED");
    body.tagInt(70, 0);
    body.tag(3, "Dashed __ __ __");
    body.tagInt(72, 65);
    body.tagInt(73, 2);
    body.tagDbl(40, 3.2);
    body.tagDbl(49, 2.0);
    body.tagInt(74, 0);
    body.tagDbl(49, -1.2);
    body.tagInt(74, 0);
    body.tag(0, "ENDTAB");

    // LAYER
    body.tag(0, "TABLE");
    body.tag(2, "LAYER");
    body.tag(5, hLayerTable);
    body.tag(330, "0");
    body.tag(100, "AcDbSymbolTable");
    body.tagInt(70, dxfLayers.size());

    for (const DxfLayerInfo &li : dxfLayers) {
        const int aci = nearestAci(li.color);
        body.tag(0, "LAYER");
        body.tag(5, nextHandle());
        body.tag(330, hLayerTable);
        body.tag(100, "AcDbSymbolTableRecord");
        body.tag(100, "AcDbLayerTableRecord");
        body.tag(2, li.name);
        body.tagInt(70, 0);
        body.tagInt(62, li.visible ? aci : -aci);
        if (li.hasTrueColor)
            body.tagInt(420, trueColorValue(li.color));
        body.tag(6, li.dashed ? "DASHED" : "Continuous");
        body.tagInt(370, snapDxfLineweight(li.weightMm));
        body.tag(390, hNormalPlotStyle);
    }
    body.tag(0, "ENDTAB");

    // STYLE
    body.tag(0, "TABLE");
    body.tag(2, "STYLE");
    body.tag(5, hStyleTable);
    body.tag(330, "0");
    body.tag(100, "AcDbSymbolTable");
    body.tagInt(70, 1);

    body.tag(0, "STYLE");
    body.tag(5, hStandardStyle);
    body.tag(330, hStyleTable);
    body.tag(100, "AcDbSymbolTableRecord");
    body.tag(100, "AcDbTextStyleTableRecord");
    body.tag(2, "Standard");
    body.tagInt(70, 0);
    body.tagDbl(40, 0.0);
    body.tagDbl(41, 1.0);
    body.tagDbl(50, 0.0);
    body.tagInt(71, 0);
    body.tagDbl(42, 3.5);
    body.tag(3, "txt");
    body.tag(4, "");
    body.tag(0, "ENDTAB");

    // VIEW
    body.tag(0, "TABLE");
    body.tag(2, "VIEW");
    body.tag(5, hViewTable);
    body.tag(330, "0");
    body.tag(100, "AcDbSymbolTable");
    body.tagInt(70, 0);
    body.tag(0, "ENDTAB");

    // UCS
    body.tag(0, "TABLE");
    body.tag(2, "UCS");
    body.tag(5, hUcsTable);
    body.tag(330, "0");
    body.tag(100, "AcDbSymbolTable");
    body.tagInt(70, 0);
    body.tag(0, "ENDTAB");

    // APPID
    body.tag(0, "TABLE");
    body.tag(2, "APPID");
    body.tag(5, hAppIdTable);
    body.tag(330, "0");
    body.tag(100, "AcDbSymbolTable");
    body.tagInt(70, 1);

    body.tag(0, "APPID");
    body.tag(5, nextHandle());
    body.tag(330, hAppIdTable);
    body.tag(100, "AcDbSymbolTableRecord");
    body.tag(100, "AcDbRegAppTableRecord");
    body.tag(2, "ACAD");
    body.tagInt(70, 0);
    body.tag(0, "ENDTAB");

    // DIMSTYLE (note R2000 requires AcDbDimStyleTable and group code 105 for record handles)
    body.tag(0, "TABLE");
    body.tag(2, "DIMSTYLE");
    body.tag(5, hDimStyleTable);
    body.tag(330, "0");
    body.tag(100, "AcDbSymbolTable");
    body.tagInt(70, 1);
    body.tag(100, "AcDbDimStyleTable");

    body.tag(0, "DIMSTYLE");
    body.tag(105, nextHandle());
    body.tag(330, hDimStyleTable);
    body.tag(100, "AcDbSymbolTableRecord");
    body.tag(100, "AcDbDimStyleTableRecord");
    body.tag(2, "Standard");
    body.tagInt(70, 0);
    body.tagDbl(40, 1.0);
    body.tagDbl(41, 2.5);
    body.tagDbl(42, 0.625);
    body.tagDbl(43, 3.75);
    body.tagDbl(44, 1.25);
    body.tagDbl(140, 3.5);
    body.tagInt(77, 1);
    body.tagInt(78, 8);
    body.tagInt(271, 2);
    body.tag(340, hStandardStyle);
    body.tag(0, "ENDTAB");

    // BLOCK_RECORD
    body.tag(0, "TABLE");
    body.tag(2, "BLOCK_RECORD");
    body.tag(5, hBlockRecordTable);
    body.tag(330, "0");
    body.tag(100, "AcDbSymbolTable");
    body.tagInt(70, 2);

    body.tag(0, "BLOCK_RECORD");
    body.tag(5, hModelRecord);
    body.tag(330, hBlockRecordTable);
    body.tag(100, "AcDbSymbolTableRecord");
    body.tag(100, "AcDbBlockTableRecord");
    body.tag(2, "*Model_Space");
    body.tag(340, hModelLayout);

    body.tag(0, "BLOCK_RECORD");
    body.tag(5, hPaperRecord);
    body.tag(330, hBlockRecordTable);
    body.tag(100, "AcDbSymbolTableRecord");
    body.tag(100, "AcDbBlockTableRecord");
    body.tag(2, "*Paper_Space");
    body.tag(340, hPaperLayout);
    body.tag(0, "ENDTAB");

    body.tag(0, "ENDSEC");

    // --- BLOCKS --------------------------------------------------------------
    body.tag(0, "SECTION");
    body.tag(2, "BLOCKS");

    const auto writeEmptySpaceBlock = [&body](const QString &beginHandle, const QString &endHandle,
                                              const QString &recordHandle, const char *spaceName) {
        body.tag(0, "BLOCK");
        body.tag(5, beginHandle);
        body.tag(330, recordHandle);
        body.tag(100, "AcDbEntity");
        body.tag(8, "0");
        body.tag(100, "AcDbBlockBegin");
        body.tag(2, spaceName);
        body.tagInt(70, 0);
        body.tagPt3(10, 0.0, 0.0, 0.0);
        body.tag(3, spaceName);
        body.tag(1, "");
        body.tag(0, "ENDBLK");
        body.tag(5, endHandle);
        body.tag(330, recordHandle);
        body.tag(100, "AcDbEntity");
        body.tag(8, "0");
        body.tag(100, "AcDbBlockEnd");
    };
    writeEmptySpaceBlock(hModelBegin, hModelEnd, hModelRecord, "*Model_Space");
    writeEmptySpaceBlock(hPaperBegin, hPaperEnd, hPaperRecord, "*Paper_Space");

    body.tag(0, "ENDSEC");

    // --- ENTITIES ------------------------------------------------------------
    body.tag(0, "SECTION");
    body.tag(2, "ENTITIES");

    double extMinX = std::numeric_limits<double>::infinity();
    double extMinY = std::numeric_limits<double>::infinity();
    double extMaxX = -std::numeric_limits<double>::infinity();
    double extMaxY = -std::numeric_limits<double>::infinity();
    const auto trackPt = [&](double dx, double dy) {
        extMinX = std::min(extMinX, dx);
        extMinY = std::min(extMinY, dy);
        extMaxX = std::max(extMaxX, dx);
        extMaxY = std::max(extMaxY, dy);
    };

    const auto writeEntityCommon = [&](const char *dxfType, const QString &layerName, bool forceDashed) {
        body.tag(0, dxfType);
        body.tag(5, nextHandle());
        body.tag(330, hModelRecord);
        body.tag(100, "AcDbEntity");
        body.tag(8, layerName);
        if (forceDashed)
            body.tag(6, "DASHED");
    };

    for (int li = 0; li < doc.layerCount(); ++li) {
        const Layer &layer = doc.layer(li);
        if (!options.includeConstruction && layer.op == CamOp::Construction)
            continue;
        const QString dxfLayerName = layerIndexToDxfName.value(li, QStringLiteral("0"));

        for (const Entity &e : layer.entities) {
            if (!e.isValid())
                continue;
            if (!options.includeConstruction && e.construction)
                continue;

            const bool forceDashed = e.construction && !layer.dashed;

            switch (e.type) {
            case EntityType::Point: {
                const double x = e.pts[0].x();
                const double y = flipY(e.pts[0].y());
                writeEntityCommon("POINT", dxfLayerName, false);
                body.tag(100, "AcDbPoint");
                body.tagPt3(10, x, y, 0.0);
                trackPt(x, y);
                break;
            }
            case EntityType::Line: {
                const double x0 = e.pts[0].x();
                const double y0 = flipY(e.pts[0].y());
                const double x1 = e.pts[1].x();
                const double y1 = flipY(e.pts[1].y());
                writeEntityCommon("LINE", dxfLayerName, forceDashed);
                body.tag(100, "AcDbLine");
                body.tagPt3(10, x0, y0, 0.0);
                body.tagPt3(11, x1, y1, 0.0);
                trackPt(x0, y0);
                trackPt(x1, y1);
                break;
            }
            case EntityType::Circle: {
                const double cx = e.pts[0].x();
                const double cy = flipY(e.pts[0].y());
                writeEntityCommon("CIRCLE", dxfLayerName, forceDashed);
                body.tag(100, "AcDbCircle");
                body.tagPt3(10, cx, cy, 0.0);
                body.tagDbl(40, e.radius);
                trackPt(cx - e.radius, cy - e.radius);
                trackPt(cx + e.radius, cy + e.radius);
                break;
            }
            case EntityType::Arc: {
                const double cx = e.pts[0].x();
                const double cy = flipY(e.pts[0].y());
                if (std::abs(e.spanDeg) >= 359.9999) {
                    writeEntityCommon("CIRCLE", dxfLayerName, forceDashed);
                    body.tag(100, "AcDbCircle");
                    body.tagPt3(10, cx, cy, 0.0);
                    body.tagDbl(40, e.radius);
                    trackPt(cx - e.radius, cy - e.radius);
                    trackPt(cx + e.radius, cy + e.radius);
                } else {
                    // Under y_dxf = pageH - y_fab, angle_dxf = -angle_fab.
                    // DXF ARC always sweeps CCW from group 50 to group 51:
                    // - spanDeg > 0 (CW in y-down) becomes CW in y-up, so swap start/end.
                    // - spanDeg < 0 (CCW in y-down) becomes CCW in y-up, keeping start/end order.
                    double dxfStart = 0.0;
                    double dxfEnd = 0.0;
                    if (e.spanDeg > 0.0) {
                        dxfStart = geom::normalizeDeg(-(e.startDeg + e.spanDeg));
                        dxfEnd = geom::normalizeDeg(-e.startDeg);
                    } else {
                        dxfStart = geom::normalizeDeg(-e.startDeg);
                        dxfEnd = geom::normalizeDeg(-(e.startDeg + e.spanDeg));
                    }
                    writeEntityCommon("ARC", dxfLayerName, forceDashed);
                    body.tag(100, "AcDbCircle");
                    body.tagPt3(10, cx, cy, 0.0);
                    body.tagDbl(40, e.radius);
                    body.tag(100, "AcDbArc");
                    body.tagDbl(50, dxfStart);
                    body.tagDbl(51, dxfEnd);
                    for (const QPointF &ap : arcPoints(e.pts[0], e.radius, e.startDeg, e.spanDeg, 15.0))
                        trackPt(ap.x(), flipY(ap.y()));
                }
                break;
            }
            case EntityType::Polyline: {
                writeEntityCommon("LWPOLYLINE", dxfLayerName, forceDashed);
                body.tag(100, "AcDbPolyline");
                body.tagInt(90, e.pts.size());
                body.tagInt(70, (e.closed && e.pts.size() > 2) ? 1 : 0);
                body.tagDbl(43, 0.0);
                for (const QPointF &pt : e.pts) {
                    const double px = pt.x();
                    const double py = flipY(pt.y());
                    body.tagPt2(10, px, py);
                    trackPt(px, py);
                }
                break;
            }
            case EntityType::Stroke: {
                if (!options.includeStrokes)
                    break;
                if (e.pts.size() == 1) {
                    const double px = e.pts[0].x();
                    const double py = flipY(e.pts[0].y());
                    writeEntityCommon("POINT", dxfLayerName, false);
                    body.tag(100, "AcDbPoint");
                    body.tagPt3(10, px, py, 0.0);
                    trackPt(px, py);
                } else {
                    writeEntityCommon("LWPOLYLINE", dxfLayerName, forceDashed);
                    body.tag(100, "AcDbPolyline");
                    body.tagInt(90, e.pts.size());
                    body.tagInt(70, 0);
                    body.tagDbl(43, 0.0);
                    for (const QPointF &pt : e.pts) {
                        const double px = pt.x();
                        const double py = flipY(pt.y());
                        body.tagPt2(10, px, py);
                        trackPt(px, py);
                    }
                }
                break;
            }
            case EntityType::Text: {
                if (!options.includeText)
                    break;
                const QStringList lines = e.text.split(QLatin1Char('\n'));
                const double size = std::max(0.1, e.textSizeMm);
                for (int idx = 0; idx < lines.size(); ++idx) {
                    const QString lineStr = cleanSingleLine(lines[idx]);
                    if (lineStr.isEmpty())
                        continue;
                    // e.pts[0] is top-left in y-down; DXF TEXT default insertion is baseline-left.
                    const double tx = e.pts[0].x();
                    const double ty = flipY(e.pts[0].y() + size + idx * size * 1.25);
                    writeEntityCommon("TEXT", dxfLayerName, false);
                    body.tag(100, "AcDbText");
                    body.tagPt3(10, tx, ty, 0.0);
                    body.tagDbl(40, size);
                    body.tag(1, lineStr);
                    body.tag(7, "Standard");
                    body.tag(100, "AcDbText");
                    trackPt(tx, ty);
                    trackPt(tx + lineStr.size() * size * 0.6, ty + size);
                }
                break;
            }
            }
        }
    }

    body.tag(0, "ENDSEC");

    // --- OBJECTS -------------------------------------------------------------
    body.tag(0, "SECTION");
    body.tag(2, "OBJECTS");

    // Root dictionary
    body.tag(0, "DICTIONARY");
    body.tag(5, hRootDict);
    body.tag(330, "0");
    body.tag(100, "AcDbDictionary");
    body.tagInt(281, 1);
    body.tag(3, "ACAD_GROUP");
    body.tag(350, hGroupDict);
    body.tag(3, "ACAD_LAYOUT");
    body.tag(350, hLayoutDict);
    body.tag(3, "ACAD_PLOTSTYLENAME");
    body.tag(350, hPlotStyleDict);

    // ACAD_GROUP dictionary
    body.tag(0, "DICTIONARY");
    body.tag(5, hGroupDict);
    body.tag(330, hRootDict);
    body.tag(100, "AcDbDictionary");
    body.tagInt(281, 1);

    // ACAD_LAYOUT dictionary
    body.tag(0, "DICTIONARY");
    body.tag(5, hLayoutDict);
    body.tag(330, hRootDict);
    body.tag(100, "AcDbDictionary");
    body.tagInt(281, 1);
    body.tag(3, "Model");
    body.tag(350, hModelLayout);
    body.tag(3, "Layout1");
    body.tag(350, hPaperLayout);

    // ACAD_PLOTSTYLENAME dictionary with default Normal placeholder
    body.tag(0, "ACDBDICTIONARYWDFLT");
    body.tag(5, hPlotStyleDict);
    body.tag(330, hRootDict);
    body.tag(100, "AcDbDictionary");
    body.tagInt(281, 1);
    body.tag(3, "Normal");
    body.tag(350, hNormalPlotStyle);
    body.tag(100, "AcDbDictionaryWithDefault");
    body.tag(340, hNormalPlotStyle);

    body.tag(0, "ACDBPLACEHOLDER");
    body.tag(5, hNormalPlotStyle);
    body.tag(330, hPlotStyleDict);

    writeLayoutObject(body, hModelLayout, hLayoutDict, QStringLiteral("Model"), 0, pageW, pageH, hModelRecord, true);
    writeLayoutObject(body, hPaperLayout, hLayoutDict, QStringLiteral("Layout1"), 1, pageW, pageH, hPaperRecord, false);

    body.tag(0, "ENDSEC");
    body.tag(0, "EOF");

    // --- HEADER (built last so $HANDSEED exceeds every handle in the file) ---
    const QString handSeed = nextHandle();
    if (!std::isfinite(extMinX)) {
        extMinX = 0.0;
        extMinY = 0.0;
        extMaxX = pageW;
        extMaxY = pageH;
    }

    DxfStream header;
    header.tag(0, "SECTION");
    header.tag(2, "HEADER");

    header.tag(9, "$ACADVER");
    header.tag(1, "AC1015");
    header.tag(9, "$DWGCODEPAGE");
    header.tag(3, "ANSI_1252");
    header.tag(9, "$INSBASE");
    header.tagPt3(10, 0.0, 0.0, 0.0);
    header.tag(9, "$EXTMIN");
    header.tagPt3(10, extMinX, extMinY, 0.0);
    header.tag(9, "$EXTMAX");
    header.tagPt3(10, extMaxX, extMaxY, 0.0);
    header.tag(9, "$LIMMIN");
    header.tagPt2(10, 0.0, 0.0);
    header.tag(9, "$LIMMAX");
    header.tagPt2(10, pageW, pageH);
    header.tag(9, "$LTSCALE");
    header.tagDbl(40, 1.0);
    header.tag(9, "$TEXTSIZE");
    header.tagDbl(40, 3.5);
    header.tag(9, "$TEXTSTYLE");
    header.tag(7, "Standard");
    header.tag(9, "$CLAYER");
    header.tag(8, "0");
    header.tag(9, "$CELTYPE");
    header.tag(6, "ByLayer");
    header.tag(9, "$CECOLOR");
    header.tagInt(62, 256);
    header.tag(9, "$CELTSCALE");
    header.tagDbl(40, 1.0);
    header.tag(9, "$DIMSTYLE");
    header.tag(2, "Standard");
    header.tag(9, "$LUNITS");
    header.tagInt(70, 2);
    header.tag(9, "$LUPREC");
    header.tagInt(70, 4);
    header.tag(9, "$AUNITS");
    header.tagInt(70, 0);
    header.tag(9, "$AUPREC");
    header.tagInt(70, 2);
    header.tag(9, "$ANGBASE");
    header.tagDbl(50, 0.0);
    header.tag(9, "$ANGDIR");
    header.tagInt(70, 0);
    header.tag(9, "$HANDSEED");
    header.tag(5, handSeed);
    header.tag(9, "$MEASUREMENT");
    header.tagInt(70, 1);
    header.tag(9, "$CELWEIGHT");
    header.tagInt(370, -1);
    header.tag(9, "$LWDISPLAY");
    header.tagInt(290, 1);
    header.tag(9, "$INSUNITS");
    header.tagInt(70, 4);
    header.tag(9, "$EXTNAMES");
    header.tagInt(290, 1);
    header.tag(9, "$PSTYLEMODE");
    header.tagInt(290, 1);

    header.tag(0, "ENDSEC");

    return (header.str() + body.str()).toUtf8();
}

bool writeFile(const Document &doc, const QString &path, const Options &options, QString *error)
{
    if (path.trimmed().isEmpty()) {
        setError(error, tr("Empty DXF output path."));
        return false;
    }

    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) {
        setError(error, tr("Could not open %1 for DXF export: %2").arg(path, file.errorString()));
        return false;
    }
    const QByteArray payload = write(doc, options);
    if (file.write(payload) != payload.size()) {
        setError(error, tr("Could not write DXF data to %1: %2").arg(path, file.errorString()));
        return false;
    }
    if (!file.commit()) {
        setError(error, tr("Could not save DXF to %1: %2").arg(path, file.errorString()));
        return false;
    }
    return true;
}

} // namespace fab::dxf
