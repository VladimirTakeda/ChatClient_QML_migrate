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
    return m_dialogsManager ? m_dialogsManager->DialogsCount() : 0;
}

QVariant ContactsModel::data(const QModelIndex &index, int role) const {
    if (!m_dialogsManager || index.row() < 0 ||
        index.row() >= m_dialogsManager->DialogsCount())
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
    if (m_dialogsManager)
        disconnect(m_dialogsManager.get(), nullptr, this, nullptr);
    m_dialogsManager = manager;
    m_signalConnected = true;
    if (m_dialogsManager) {
        const DialogsManager *source = m_dialogsManager.get();
        connect(source, &DialogsManager::dialogAboutToBeInserted, this,
                &ContactsModel::OnDialogAboutToBeInserted);
        connect(source, &DialogsManager::dialogInserted, this,
                &ContactsModel::OnDialogInserted);
        connect(source, &DialogsManager::dialogAboutToBeMoved, this,
                &ContactsModel::OnDialogAboutToBeMoved);
        connect(source, &DialogsManager::dialogMoved, this,
                &ContactsModel::OnDialogMoved);
        connect(source, &DialogsManager::dialogChanged, this,
                &ContactsModel::OnDialogChanged);
        connect(source, &DialogsManager::dialogsAboutToBeReset, this,
                &ContactsModel::OnDialogsAboutToBeReset);
        connect(source, &DialogsManager::dialogsReset, this,
                &ContactsModel::OnDialogsReset);
    }
    endResetModel();
}

void ContactsModel::OnDialogAboutToBeInserted(int row) {
    beginInsertRows({}, row, row);
}

void ContactsModel::OnDialogInserted() { endInsertRows(); }

void ContactsModel::OnDialogAboutToBeMoved(int from, int to) {
    m_isMoving = beginMoveRows({}, from, from, {}, to);
}

void ContactsModel::OnDialogMoved() {
    if (m_isMoving)
        endMoveRows();
    m_isMoving = false;
}

void ContactsModel::OnDialogChanged(int row) {
    const QModelIndex changed = index(row);
    emit dataChanged(changed, changed);
}

void ContactsModel::OnDialogsAboutToBeReset() { beginResetModel(); }

void ContactsModel::OnDialogsReset() { endResetModel(); }
