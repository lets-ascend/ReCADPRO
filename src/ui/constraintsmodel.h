#pragma once

#include <QAbstractListModel>
#include <QtQml/qqmlregistration.h>

namespace fab {
class Document;
}

class ConstraintsModel : public QAbstractListModel
{
    Q_OBJECT
    QML_ELEMENT
    QML_UNCREATABLE("Provided by DocumentController")
    Q_PROPERTY(int count READ count NOTIFY countChanged)
public:
    enum Role {
        ConstraintIdRole = Qt::UserRole + 1,
        TypeRole,
        LabelRole,
        DimensionalRole,
        DisplayValueRole,
        RawValueRole,
        StateRole,
    };

    explicit ConstraintsModel(fab::Document *doc, QObject *parent = nullptr);

    int rowCount(const QModelIndex &parent = QModelIndex()) const override;
    QVariant data(const QModelIndex &index, int role) const override;
    QHash<int, QByteArray> roleNames() const override;
    int count() const { return rowCount(); }

signals:
    void countChanged();

private:
    void reset();
    fab::Document *m_doc;
};
