#include "constraintsmodel.h"

#include "annotations.h"
#include "document.h"

namespace {
QString prettyType(fab::ConstraintType t)
{
    using CT = fab::ConstraintType;
    switch (t) {
    case CT::Coincident: return QStringLiteral("Coincident");
    case CT::Horizontal: return QStringLiteral("Horizontal");
    case CT::Vertical: return QStringLiteral("Vertical");
    case CT::Parallel: return QStringLiteral("Parallel");
    case CT::Perpendicular: return QStringLiteral("Perpendicular");
    case CT::Tangent: return QStringLiteral("Tangent");
    case CT::Equal: return QStringLiteral("Equal");
    case CT::Concentric: return QStringLiteral("Concentric");
    case CT::Fixed: return QStringLiteral("Fixed");
    case CT::Distance: return QStringLiteral("Distance");
    case CT::PointLineDistance: return QStringLiteral("Pt-Line Dist");
    case CT::Length: return QStringLiteral("Length");
    case CT::Radius: return QStringLiteral("Radius");
    case CT::Diameter: return QStringLiteral("Diameter");
    case CT::Angle: return QStringLiteral("Angle");
    }
    return {};
}
} // namespace

ConstraintsModel::ConstraintsModel(fab::Document *doc, QObject *parent)
    : QAbstractListModel(parent)
    , m_doc(doc)
{
    connect(m_doc, &fab::Document::constraintsChanged, this, &ConstraintsModel::reset);
    connect(m_doc, &fab::Document::pageChanged, this, &ConstraintsModel::reset);
    connect(m_doc, &fab::Document::statusChanged, this, [this] {
        if (rowCount() > 0)
            emit dataChanged(index(0), index(rowCount() - 1), {StateRole, DisplayValueRole});
    });
}

int ConstraintsModel::rowCount(const QModelIndex &parent) const
{
    return parent.isValid() ? 0 : m_doc->constraints().size();
}

QVariant ConstraintsModel::data(const QModelIndex &index, int role) const
{
    const auto &cs = m_doc->constraints();
    if (!index.isValid() || index.row() < 0 || index.row() >= cs.size())
        return {};
    const fab::Constraint &c = cs[index.row()];
    switch (role) {
    case ConstraintIdRole: return QVariant::fromValue<quint64>(c.id);
    case TypeRole: return fab::constraintTypeName(c.type);
    case LabelRole: return prettyType(c.type);
    case DimensionalRole: return c.isDimensional();
    case DisplayValueRole: return c.isDimensional() ? fab::formatDimensionLabel(*m_doc, c) : QString();
    case RawValueRole: return c.value;
    case StateRole: {
        const auto st = m_doc->status().constraintState.value(c.id, fab::ConstraintState::Ok);
        if (st == fab::ConstraintState::Conflicting)
            return QStringLiteral("conflicting");
        if (st == fab::ConstraintState::Redundant)
            return QStringLiteral("redundant");
        return QStringLiteral("ok");
    }
    default: return {};
    }
}

QHash<int, QByteArray> ConstraintsModel::roleNames() const
{
    return {
        {ConstraintIdRole, "constraintId"},
        {TypeRole, "constraintType"},
        {LabelRole, "label"},
        {DimensionalRole, "dimensional"},
        {DisplayValueRole, "displayValue"},
        {RawValueRole, "rawValue"},
        {StateRole, "state"},
    };
}

void ConstraintsModel::reset()
{
    beginResetModel();
    endResetModel();
    emit countChanged();
}
