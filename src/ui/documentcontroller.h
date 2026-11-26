#pragma once

#include "constraintsmodel.h"
#include "document.h"
#include "layersmodel.h"
#include "tool.h"

#include <QColor>
#include <QHash>
#include <QObject>
#include <QStringList>
#include <QTimer>
#include <QtQml/qqmlregistration.h>

class DocumentController : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    Q_PROPERTY(LayersModel *layers READ layers CONSTANT)
    Q_PROPERTY(ConstraintsModel *constraints READ constraints CONSTANT)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY undoStateChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY undoStateChanged)
    Q_PROPERTY(QString undoText READ undoText NOTIFY undoStateChanged)
    Q_PROPERTY(QString redoText READ redoText NOTIFY undoStateChanged)
    Q_PROPERTY(bool modified READ isModified NOTIFY modifiedChanged)
    Q_PROPERTY(QString fileName READ fileName NOTIFY fileChanged)
    Q_PROPERTY(QString filePath READ filePath NOTIFY fileChanged)
    Q_PROPERTY(bool hasFilePath READ hasFilePath NOTIFY fileChanged)
    Q_PROPERTY(QString projectsFolder READ projectsFolder CONSTANT)
    Q_PROPERTY(QString exportsFolder READ exportsFolder CONSTANT)
    Q_PROPERTY(int entityCount READ entityCount NOTIFY contentChanged)
    Q_PROPERTY(int selectionCount READ selectionCount NOTIFY selectionChanged)
    Q_PROPERTY(int activeLayerIndex READ activeLayerIndex WRITE setActiveLayer NOTIFY activeLayerChanged)
    Q_PROPERTY(QString activeLayerName READ activeLayerName NOTIFY activeLayerChanged)
    Q_PROPERTY(QColor activeLayerColor READ activeLayerColor NOTIFY activeLayerChanged)
    Q_PROPERTY(double activeLayerWeight READ activeLayerWeight NOTIFY activeLayerChanged)
    Q_PROPERTY(QString unit READ unit NOTIFY pageChanged)
    Q_PROPERTY(QString scaleLabel READ scaleLabel NOTIFY pageChanged)
    Q_PROPERTY(double pageWidthMm READ pageWidthMm NOTIFY pageChanged)
    Q_PROPERTY(double pageHeightMm READ pageHeightMm NOTIFY pageChanged)
    Q_PROPERTY(int dofCount READ dofCount NOTIFY statusChanged)
    Q_PROPERTY(QString sketchStatus READ sketchStatus NOTIFY statusChanged)
    Q_PROPERTY(QString sketchStatusLabel READ sketchStatusLabel NOTIFY statusChanged)
    Q_PROPERTY(bool statusColorMode READ statusColorMode WRITE setStatusColorMode NOTIFY statusColorModeChanged)
    Q_PROPERTY(bool multiSelect READ multiSelect WRITE setMultiSelect NOTIFY toolParamsChanged)
    Q_PROPERTY(double offsetMm READ offsetMm WRITE setOffsetMm NOTIFY toolParamsChanged)
    Q_PROPERTY(double filletRadiusMm READ filletRadiusMm WRITE setFilletRadiusMm NOTIFY toolParamsChanged)
    Q_PROPERTY(double chamferDistMm READ chamferDistMm WRITE setChamferDistMm NOTIFY toolParamsChanged)
    Q_PROPERTY(int polygonSides READ polygonSides WRITE setPolygonSides NOTIFY toolParamsChanged)
    Q_PROPERTY(bool polygonCircumscribed READ polygonCircumscribed WRITE setPolygonCircumscribed NOTIFY toolParamsChanged)
    Q_PROPERTY(double rotateAngleDeg READ rotateAngleDeg WRITE setRotateAngleDeg NOTIFY toolParamsChanged)
    Q_PROPERTY(double scaleFactor READ scaleFactor WRITE setScaleFactor NOTIFY toolParamsChanged)
    Q_PROPERTY(bool transformCopy READ transformCopy WRITE setTransformCopy NOTIFY toolParamsChanged)
    Q_PROPERTY(int patternCount READ patternCount WRITE setPatternCount NOTIFY toolParamsChanged)
    Q_PROPERTY(double patternAngleDeg READ patternAngleDeg WRITE setPatternAngleDeg NOTIFY toolParamsChanged)
    Q_PROPERTY(bool useDiameter READ useDiameter WRITE setUseDiameter NOTIFY toolParamsChanged)
    Q_PROPERTY(double textSizeMm READ textSizeMm WRITE setTextSizeMm NOTIFY toolParamsChanged)
    Q_PROPERTY(QStringList gallery3Swatches READ gallery3Swatches CONSTANT)
    Q_PROPERTY(QStringList customSwatches READ customSwatches NOTIFY customSwatchesChanged)
    Q_PROPERTY(QVariantList lineWeights READ lineWeights CONSTANT)
    Q_PROPERTY(QString version READ version CONSTANT)
    Q_PROPERTY(bool deviceBuild READ deviceBuild CONSTANT)
public:
    explicit DocumentController(QObject *parent = nullptr);
    ~DocumentController() override;

    fab::Document *document() const { return m_doc; }
    LayersModel *layers() const { return m_layers; }
    ConstraintsModel *constraints() const { return m_constraints; }

    bool canUndo() const;
    bool canRedo() const;
    QString undoText() const;
    QString redoText() const;
    bool isModified() const;
    QString fileName() const;
    QString filePath() const { return m_filePath; }
    bool hasFilePath() const { return !m_filePath.isEmpty(); }
    QString baseFolder() const;
    QString projectsFolder() const;
    QString exportsFolder() const;
    int entityCount() const { return m_doc->entityCount(); }
    int selectionCount() const;

    int activeLayerIndex() const { return m_doc->activeLayerIndex(); }
    QString activeLayerName() const;
    QColor activeLayerColor() const;
    double activeLayerWeight() const;

    QString unit() const { return fab::unitSuffix(m_doc->page().unit).toUpper(); }
    QString scaleLabel() const { return m_doc->page().scaleLabel(); }
    double pageWidthMm() const { return m_doc->page().sizeMm.width(); }
    double pageHeightMm() const { return m_doc->page().sizeMm.height(); }

    int dofCount() const { return m_doc->status().dof; }
    QString sketchStatus() const;
    QString sketchStatusLabel() const;
    bool statusColorMode() const { return m_statusColorMode; }
    void setStatusColorMode(bool on);

    bool multiSelect() const { return m_multiSelect; }
    void setMultiSelect(bool on);
    double offsetMm() const { return m_offsetMm; }
    void setOffsetMm(double v);
    double filletRadiusMm() const { return m_filletRadiusMm; }
    void setFilletRadiusMm(double v);
    double chamferDistMm() const { return m_chamferDistMm; }
    void setChamferDistMm(double v);
    int polygonSides() const { return m_polygonSides; }
    void setPolygonSides(int n);
    bool polygonCircumscribed() const { return m_polygonCircumscribed; }
    void setPolygonCircumscribed(bool on);
    double rotateAngleDeg() const { return m_rotateAngleDeg; }
    void setRotateAngleDeg(double deg);
    double scaleFactor() const { return m_scaleFactor; }
    void setScaleFactor(double s);
    bool transformCopy() const { return m_transformCopy; }
    void setTransformCopy(bool on);
    int patternCount() const { return m_patternCount; }
    void setPatternCount(int n);
    double patternAngleDeg() const { return m_patternAngleDeg; }
    void setPatternAngleDeg(double deg);
    bool useDiameter() const { return m_useDiameter; }
    void setUseDiameter(bool on);
    double textSizeMm() const { return m_textSizeMm; }
    void setTextSizeMm(double mm);
    double toolParam(const QString &name) const;

    QStringList gallery3Swatches() const;
    QStringList customSwatches() const { return m_customSwatches; }
    QVariantList lineWeights() const;
    QString version() const;
    bool deviceBuild() const;

    const fab::ui::Selection &selection() const { return m_selection; }
    void setSelection(const fab::ui::Selection &sel);

    // --- files & CAD/CAM export --------------------------------------------
    Q_INVOKABLE void newDocument(double widthMm = 297.0, double heightMm = 210.0, double scale = 1.0,
                                 const QString &unitName = QStringLiteral("mm"));
    Q_INVOKABLE void toggleUnit(); // switches display between MM and IN
    Q_INVOKABLE bool open(const QString &path);
    Q_INVOKABLE bool openProject(const QString &baseName);
    Q_INVOKABLE bool save();
    Q_INVOKABLE bool saveAs(const QString &path);
    Q_INVOKABLE bool saveProjectAs(const QString &baseName);
    Q_INVOKABLE QStringList projectFiles() const;
    // format: "dxf" | "svg" | "pdf" | "png"
    Q_INVOKABLE QString exportDrawing(const QString &format, bool includeTitleBlock = true,
                                      bool includeDimensions = true, bool includeConstruction = false);
    Q_INVOKABLE bool exportToPath(const QString &format, const QString &path, bool includeTitleBlock = true,
                                  bool includeDimensions = true, bool includeConstruction = false);

    // --- editing & parametric constraints ----------------------------------
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void clearAll();
    Q_INVOKABLE void deleteSelected();
    Q_INVOKABLE void selectAll();
    Q_INVOKABLE void clearSelection();
    Q_INVOKABLE void toggleSelectionConstruction();
    Q_INVOKABLE void moveSelectionToActiveLayer();
    Q_INVOKABLE void joinSelected();
    Q_INVOKABLE void addText(double xMm, double yMm, const QString &text);

    // Constraint toolbar actions on the current selection:
    // "coincident"|"horizontal"|"vertical"|"parallel"|"perpendicular"|"tangent"|"equal"|"concentric"|"fixed"
    // or dimensional: "distance"|"pointLineDistance"|"length"|"radius"|"diameter"|"angle"
    Q_INVOKABLE bool canApplyConstraint(const QString &typeName) const;
    Q_INVOKABLE quint64 applyConstraint(const QString &typeName);
    Q_INVOKABLE void removeConstraint(quint64 constraintId);
    Q_INVOKABLE QString constraintTitle(quint64 constraintId) const;
    Q_INVOKABLE QString constraintEditSeed(quint64 constraintId) const;
    Q_INVOKABLE bool constraintIsAngle(quint64 constraintId) const;
    Q_INVOKABLE bool setDimensionFromExpression(quint64 constraintId, const QString &expr);

    // Calculator / numeric keypad helpers
    Q_INVOKABLE QVariantMap previewExpression(const QString &expr, bool isAngle = false) const;
    Q_INVOKABLE bool setParameterFromExpression(const QString &paramName, const QString &expr);
    Q_INVOKABLE QString formatLength(double paperMm) const;

    // --- fabrication layers & custom colours -------------------------------
    Q_INVOKABLE void addLayer(const QString &name = QString());
    Q_INVOKABLE void addPresetLayers();
    Q_INVOKABLE void removeLayer(int index);
    Q_INVOKABLE void renameLayer(int index, const QString &name);
    Q_INVOKABLE void moveLayer(int from, int to);
    Q_INVOKABLE void setActiveLayer(int index);
    Q_INVOKABLE void setLayerVisible(int index, bool visible);
    Q_INVOKABLE void setLayerLocked(int index, bool locked);
    Q_INVOKABLE void setLayerColor(int index, const QString &hexOrName);
    Q_INVOKABLE void setLayerWeight(int index, double weightMm);
    Q_INVOKABLE void setLayerDashed(int index, bool dashed);
    Q_INVOKABLE void addCustomSwatch(const QString &hex);

    // Populates a showcase parametric bracket drawing (used for quick verification/demo).
    Q_INVOKABLE void loadDemoBracket();

signals:
    void undoStateChanged();
    void modifiedChanged();
    void fileChanged();
    void contentChanged();
    void selectionChanged();
    void activeLayerChanged();
    void pageChanged();
    void statusChanged();
    void statusColorModeChanged();
    void toolParamsChanged();
    void customSwatchesChanged();
    void documentReset();
    void editDimensionRequested(quint64 constraintId);
    void toast(const QString &message);

private:
    void pruneSelection();
    QString cleanBaseName(const QString &name) const;

    fab::Document *m_doc = nullptr;
    LayersModel *m_layers = nullptr;
    ConstraintsModel *m_constraints = nullptr;
    fab::ui::Selection m_selection;
    QString m_filePath;
    bool m_statusColorMode = false;

    bool m_multiSelect = false;
    double m_offsetMm = 5.0;
    double m_filletRadiusMm = 5.0;
    double m_chamferDistMm = 5.0;
    int m_polygonSides = 6;
    bool m_polygonCircumscribed = false;
    double m_rotateAngleDeg = 45.0;
    double m_scaleFactor = 2.0;
    bool m_transformCopy = false;
    int m_patternCount = 4;
    double m_patternAngleDeg = 360.0;
    bool m_useDiameter = false;
    double m_textSizeMm = 4.0;
    QStringList m_customSwatches;
    QTimer m_autosaveTimer;
};
