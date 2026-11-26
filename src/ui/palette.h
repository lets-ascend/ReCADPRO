#pragma once

#include <QColor>
#include <QString>
#include <QStringList>
#include <QVector>

namespace fab::ui {

struct Swatch {
    const char *name;
    const char *hex;
};

// 32 high-contrast swatches calibrated for the reMarkable Paper Pro's 11.8"
// E Ink Gallery 3 (4-pigment CMYW) display: saturated primaries, clean two-ink
// mixes, deep darks that resist muddying, and distinct monochrome steps.
inline const QVector<Swatch> &gallery3Palette()
{
    static const QVector<Swatch> kSwatches = {
        // Row 1: CAM preset inks + pure black & dark charcoal
        {"Cut Red", "#E60000"},
        {"Score Cobalt", "#0044CC"},
        {"Bend Emerald", "#008822"},
        {"Pocket Amber", "#D96B00"},
        {"Notes Magenta", "#800080"},
        {"Ref Grey", "#7A7A7A"},
        {"Jet Black", "#000000"},
        {"Charcoal", "#333333"},
        // Row 2: Gallery 3 primaries & saturated fabrication inks
        {"Crimson", "#B8001F"},
        {"Vermilion", "#FF2A00"},
        {"Tangerine", "#F08C00"},
        {"Signal Yellow", "#D4A800"},
        {"Forest", "#006018"},
        {"Pine Teal", "#007766"},
        {"Process Cyan", "#0088BB"},
        {"Royal Navy", "#002B80"},
        // Row 3: Deep engineering & drafting tones
        {"Indigo", "#2E1A8A"},
        {"Violet", "#5C0099"},
        {"Plum", "#99004D"},
        {"Brick", "#8C1D00"},
        {"Burnt Sienna", "#994400"},
        {"Olive", "#556B00"},
        {"Petrol", "#004D5A"},
        {"Slate Blue", "#2B4C7E"},
        // Row 4: High-contrast tinted & neutral steps
        {"Coral", "#E04848"},
        {"Copper", "#B85D19"},
        {"Moss", "#3D8C40"},
        {"Cerulean", "#1E6BD6"},
        {"Orchid", "#A63A9E"},
        {"Warm Grey", "#5C5552"},
        {"Mid Grey", "#9E9E9E"},
        {"Light Rules", "#C4C4C4"},
    };
    return kSwatches;
}

inline QStringList gallery3HexList()
{
    QStringList out;
    for (const Swatch &s : gallery3Palette())
        out.append(QString::fromLatin1(s.hex));
    return out;
}

} // namespace fab::ui
