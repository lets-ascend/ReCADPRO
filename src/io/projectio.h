#pragma once

#include <QByteArray>
#include <QString>

namespace fab {
class Document;

// Native .fabcad project format: versioned JSON with entities, constraints,
// layers (incl. custom colours), page setup and camera state.
namespace projectio {

constexpr int kFormatVersion = 1;
constexpr const char *kFileSuffix = "fabcad";

QByteArray toJson(const Document &doc);
bool fromJson(const QByteArray &data, Document *doc, QString *error = nullptr);
bool saveFile(const Document &doc, const QString &path, QString *error = nullptr);
bool loadFile(Document *doc, const QString &path, QString *error = nullptr);

} // namespace projectio
} // namespace fab
