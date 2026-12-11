#pragma once

#include <QAbstractListModel>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>

struct UserInfo {
    UserInfo(int, QString &&);
    QString m_userLogin;
    int m_userId;
};

bool operator==(const UserInfo &left, const UserInfo &right);

/// A QML model that represents founded users by prefix
class SearchModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON

public:
    /// Roles of the model, the names for QML are in roleNames()
    enum Roles { ChatNameRole = Qt::UserRole + 1, UserIdRole };

    /// No default argument on purpose, see ContactsModel
    explicit SearchModel(QObject *parent);
    /// QML_SINGLETON factory: gives the QML engine the one SearchModel that
    /// main() created
    static SearchModel *create(QQmlEngine *, QJSEngine *);

    QVariant data(const QModelIndex &index = {},
                  int role = Qt::DisplayRole) const override;

    int rowCount(const QModelIndex &parent = {}) const override;
    QHash<int, QByteArray> roleNames() const override;

    /// Set a new data source
    void SetDataSource(std::vector<UserInfo> &&results);
    /// Returns curretn data source
    const std::vector<UserInfo> &dataSource() const;

    /// Called from QML when the user picks a found user: emits userSelected(),
    /// after that the dialog with this user is opened (or created)
    Q_INVOKABLE void selectUser(int index);

signals:
    void userSelected(int index);

private:
    static inline QPointer<SearchModel> s_instance;

    std::vector<UserInfo> m_foundedUsers;
    bool m_signalConnected;
};
