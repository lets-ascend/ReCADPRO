#pragma once

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

namespace fab {
class Document;
}

class LayersModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by DocumentController")
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        NameRole = Qt::UserRole + 1,
        ColorRole,
        ColorHexRole,
        WeightRole,
        DashedRole,
        CamOpRole,
        LayerVisibleRole,
        LockedRole,
        ActiveRole,
        EntityCountRole,
        LayerIndexRole,
    };

    explicit LayersModel(fab::Document *doc, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return rowCount(); }

signals:
    void countChanged();

private:
    void reset();
    void refreshMeta();

    fab::Document *m_doc;
};
