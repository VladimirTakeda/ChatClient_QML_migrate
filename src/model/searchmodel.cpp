#include "searchmodel.h"
#include <src/utils/qmlsingleton.h>

UserInfo::UserInfo(int userId, QString &&userNickname)
    : m_userLogin(std::move(userNickname)), m_userId(userId) {}

bool operator==(const UserInfo &left, const UserInfo &right) {
    return left.m_userId == right.m_userId &&
           left.m_userLogin == right.m_userLogin;
}

SearchModel::SearchModel(QObject *parent)
    : QAbstractListModel{parent}, m_signalConnected{false}

{
    Q_ASSERT_X(!s_instance, "SearchModel",
               "SearchModel must be created only once");
    s_instance = this;
}

SearchModel *SearchModel::create(QQmlEngine *, QJSEngine *) {
    return ExposeExistingInstance(s_instance.data());
}

int SearchModel::rowCount(const QModelIndex &parent) const {
    Q_UNUSED(parent);
    return m_foundedUsers.size();
}

QVariant SearchModel::data(const QModelIndex &index, int role) const {
    if (index.row() < 0 || index.row() >= static_cast<int>(m_foundedUsers.size()))
        return {};

    const auto &user = m_foundedUsers[index.row()];
    if (role == ChatNameRole)
        return user.m_userLogin;
    if (role == UserIdRole)
        return user.m_userId;
    return {};
}

bool SearchModel::setData([[maybe_unused]] const QModelIndex &index,
                          [[maybe_unused]] const QVariant &value,
                          [[maybe_unused]] int role) {
    return false;
}

Qt::ItemFlags SearchModel::flags(const QModelIndex &index) const {
    if (!index.isValid())
        return Qt::NoItemFlags;
    return Qt::ItemIsEditable;
}

// names will be used in qml
QHash<int, QByteArray> SearchModel::roleNames() const {
    static QHash<int, QByteArray> roles{{ChatNameRole, "chatName"}};
    return roles;
}

const std::vector<UserInfo> &SearchModel::dataSource() const {
    return m_foundedUsers;
}

void SearchModel::SetDataSource(std::vector<UserInfo> &&results) {
    if (m_foundedUsers != results) {
        beginResetModel();
        m_foundedUsers = std::move(results);
        m_signalConnected = true;
        endResetModel();
        emit layoutChanged();
    }
}

void SearchModel::onItemClicked(int index) { emit ItemClicked(index); }
