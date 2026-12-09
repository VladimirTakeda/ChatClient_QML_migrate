#include "contactsmodel.h"

#include <QDebug>

#include <src/model/data/dialogsmanager.h>
#include <src/utils/qmlsingleton.h>

namespace {
const QString timeFormat = "h:mm AP";
}

ContactsModel::ContactsModel(QObject *parent)
    : QAbstractListModel{parent}, m_signalConnected{false}

{
    Q_ASSERT_X(!s_instance, "ContactsModel",
               "ContactsModel must be created only once");
    s_instance = this;
}

ContactsModel *ContactsModel::create(QQmlEngine *, QJSEngine *) {
    return ExposeExistingInstance(s_instance.data());
}

int ContactsModel::rowCount(const QModelIndex &parent) const {
    Q_UNUSED(parent)
    return m_dialogsManager->DialogsCount();
}

QVariant ContactsModel::data(const QModelIndex &index, int role) const {
    if (index.row() < 0 || index.row() >= m_dialogsManager->DialogsCount())
        return {};

    const auto &dialog = m_dialogsManager->GetDialogByIndex(index.row());
    if (role == ChatNameRole)
        return dialog->GetName();
    if (role == LastMessageRole) {
        auto lastMessage = dialog->GetLastMessage();
        if (lastMessage)
            return lastMessage->text;
        return "";
    }
    if (role == LastMessageTimeRole) {
        auto lastMessage = dialog->GetLastMessage();
        if (lastMessage) {
            const QString formatted = lastMessage->time.toString(timeFormat);
            qDebug() << "[TIME] ContactsModel::data row=" << index.row()
                     << "chatId=" << dialog->GetChatId()
                     << "time.isValid=" << lastMessage->time.isValid()
                     << "iso=" << lastMessage->time.toString(Qt::ISODate)
                     << "formatted=" << formatted;
            return formatted;
        }
        return "";
    }
    if (role == MissedMessageCountRole)
        return dialog->GetUnreadCount();

    return {};
}

bool ContactsModel::setData([[maybe_unused]] const QModelIndex &index,
                            [[maybe_unused]] const QVariant &value,
                            [[maybe_unused]] int role) {
    return false;
}

Qt::ItemFlags ContactsModel::flags(const QModelIndex &index) const {
    if (!index.isValid())
        return Qt::NoItemFlags;
    return Qt::ItemIsEditable;
}

// names will be used in qml
QHash<int, QByteArray> ContactsModel::roleNames() const {
    QHash<int, QByteArray> roles{{ChatNameRole, "chatName"},
                                 {LastMessageRole, "lastMessage"},
                                 {LastMessageTimeRole, "lastMessageTime"},
                                 {MissedMessageCountRole, "missedMessageCount"}};
    return roles;
}

std::shared_ptr<DialogsManager> ContactsModel::dataSource() const {
    return m_dialogsManager;
}

void ContactsModel::SetDataSource(std::shared_ptr<DialogsManager> manager) {
    beginResetModel(); // reset data of model
    m_dialogsManager = manager;
    m_signalConnected = true;
    endResetModel();
}
