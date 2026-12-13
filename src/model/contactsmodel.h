#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>

class DialogsManager;

/// A QML model that represents current user contacts (on the left panel)
class ContactsModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    /// Roles of the model, the names for QML are in roleNames()
    enum Roles {
        ChatNameRole = Qt::UserRole + 1,
        LastMessageRole,
        LastMessageTimeRole,
        MissedMessageCountRole
    };

    /// No default argument on purpose: a default-constructible QML_SINGLETON is
    /// created by the QML engine with `new`, ignoring create(), and QML would
    /// get a second, empty model (see qmlsingleton.h)
    explicit ContactsModel(QObject* parent);
    /// QML_SINGLETON factory: gives the QML engine the one ContactsModel that
    /// main() created
    static ContactsModel* create(QQmlEngine*, QJSEngine*);

    /// returns the information about contact by index and role (index
    /// represents the contact, role represents the exact info about the
    /// contact)
    QVariant data(const QModelIndex& index = {},
                  int role = Qt::DisplayRole) const override;

    int rowCount(const QModelIndex& parent = {}) const override;
    QHash<int, QByteArray> roleNames() const override;
    /// Changes the curretn model data source
    void SetDataSource(std::shared_ptr<DialogsManager>);
    /// Returns curretn data source
    std::shared_ptr<DialogsManager> dataSource() const;

    // The functions below are connected to the signals of the DialogsManager
    // and turn them into the notifications of the views (see ContactsModel::
    // SetDataSource), so a change touches only the rows it is about
    void OnDialogAboutToBeInserted(int row);
    void OnDialogInserted();
    void OnDialogAboutToBeMoved(int from, int to);
    void OnDialogMoved();
    void OnDialogChanged(int row);
    void OnDialogsAboutToBeReset();
    void OnDialogsReset();

private:
    static inline QPointer<ContactsModel> s_instance;

    std::shared_ptr<DialogsManager> m_dialogsManager;
    bool m_signalConnected;
    /// beginMoveRows() succeeded and endMoveRows() has to follow
    bool m_isMoving = false;
};
