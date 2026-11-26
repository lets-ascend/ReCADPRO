#include "layersmodel.h"

#include "document.h"

LayersModel::LayersModel(fab::Document *doc, QObject *parent)
    : QAbstractListModel(parent)
    , m_doc(doc)
{
    connect(m_doc, &fab::Document::layersChanged, this, &LayersModel::reset);
    connect(m_doc, &fab::Document::activeLayerChanged, this, &LayersModel::refreshMeta);
    connect(m_doc, &fab::Document::contentChanged, this, &LayersModel::refreshMeta);
}

int LayersModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_doc->layerCount();
}

QVariant LayersModel::data(const QModelIndex &index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= rowCount())
        return {};
    const int li = index.row();
    const fab::Layer &l = m_doc->layer(li);
    switch (role) {
    case NameRole: return l.name;
    case ColorRole: return l.color;
    case ColorHexRole: return l.color.name(QColor::HexRgb).toUpper();
    case WeightRole: return l.lineWeightMm;
    case DashedRole: return l.dashed;
    case CamOpRole: return fab::camOpName(l.op);
    case LayerVisibleRole: return l.visible;
    case LockedRole: return l.locked;
    case ActiveRole: return li == m_doc->activeLayerIndex();
    case EntityCountRole: return int(l.entities.size());
    case LayerIndexRole: return li;
    default: return {};
    }
}

QHash<int, QByteArray> LayersModel::roleNames() const
{
    return {
        {NameRole, "name"},
        {ColorRole, "layerColor"},
        {ColorHexRole, "colorHex"},
        {WeightRole, "lineWeight"},
        {DashedRole, "dashed"},
        {CamOpRole, "camOp"},
        {LayerVisibleRole, "layerVisible"},
        {LockedRole, "locked"},
        {ActiveRole, "active"},
        {EntityCountRole, "entityCount"},
        {LayerIndexRole, "layerIndex"},
    };
}

void LayersModel::reset()
{
    beginResetModel();
    endResetModel();
    emit countChanged();
}

void LayersModel::refreshMeta()
{
    if (rowCount() > 0)
        emit dataChanged(index(0), index(rowCount() - 1), {ActiveRole, EntityCountRole});
}
