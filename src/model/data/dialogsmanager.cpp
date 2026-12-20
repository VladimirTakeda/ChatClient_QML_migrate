#include "dialogsmanager.h"

#include <QCoreApplication>
#include <QDebug>
#include <QFile>
#include <QSaveFile>
#include <QString>

namespace {
/// A damaged file is restored only partially, and the restored part replaces
/// the file when the application quits. Keep a copy of the original, so
/// whatever is left in it can still be recovered by hand
void KeepDamagedFile(const QString& path) {
    const QString backup = path + ".corrupt";
    QFile::remove(backup);  // an older copy is replaced
    if (QFile::copy(path, backup))
        qWarning() << "LoadDialogs: the damaged file was copied to" << backup;
    else
        qWarning() << "LoadDialogs: cannot copy the damaged file to" << backup;
}
}  // namespace

DialogsManager::DialogsManager(QObject* parent) : QObject(parent) {}

int DialogsManager::CreateNewChat(std::optional<int> userId,
                                  int chatId,
                                  const QString& userToName) {
    if (userId) {
        m_UserToChat[userId.value()] = chatId;
    }
    // The chat can be here already, for example the server answers with the id
    // of an existing chat when the link to the user was lost. A second dialog
    // with the same id would be an orphan: emplace() below would keep the old
    // index, so nothing would point to the new dialog
    if (const auto it = m_IdToDialog.find(chatId); it != m_IdToDialog.end())
        return static_cast<int>(std::distance(m_modelData.begin(), it->second));

    if (userToName.isEmpty()) {
        qWarning() << "[EMPTY-NAME] DialogsManager::CreateNewChat called with "
                      "EMPTY userToName."
                   << "userId="
                   << (userId ? QString::number(*userId) : "nullopt")
                   << "chatId=" << chatId;
    }
    emit dialogAboutToBeInserted(0);
    m_modelData.push_front(std::make_shared<Dialog>(chatId, userToName));
    m_IdToDialog.emplace(chatId, m_modelData.begin());
    emit dialogInserted();
    return 0;
}

void DialogsManager::AddMessage(int chatId,
                                const Message& msg,
                                bool markUnread) {
    const auto iter = m_IdToDialog.at(chatId);
    const std::shared_ptr<Dialog> dialog = *iter;

    // 1. The chat goes to the top of the list. splice() relinks the node, so
    // the iterator stored in m_IdToDialog stays valid
    const int row = static_cast<int>(std::distance(m_modelData.begin(), iter));
    if (row != 0) {
        emit dialogAboutToBeMoved(row, 0);
        m_modelData.splice(m_modelData.begin(), m_modelData, iter);
        emit dialogMoved();
    }

    // 2. The message goes to the end of the chat
    emit messageAboutToBeAdded(chatId, static_cast<int>(dialog->Size()));
    dialog->addMessage(msg);
    emit messageAdded(chatId);

    // 3. The row of the chat shows another last message (and unread counter)
    if (markUnread)
        ++dialog->m_unreadCount;
    emit dialogChanged(0);
}

void DialogsManager::MarkAsRead(int chatId) {
    const auto it = m_IdToDialog.find(chatId);
    if (it == m_IdToDialog.end())
        return;

    Dialog& dialog = **it->second;
    if (dialog.m_unreadCount == 0)
        return;

    dialog.m_unreadCount = 0;
    emit dialogChanged(
        static_cast<int>(std::distance(m_modelData.begin(), it->second)));
}

const Dialog& DialogsManager::GetDialog(int chatId) {
    return **m_IdToDialog.at(chatId);
}

std::shared_ptr<Dialog> DialogsManager::GetDialogByIndex(int index) {
    return *(std::next(m_modelData.begin(), index));
}

bool DialogsManager::IsChatExist(int chatId) const {
    return m_IdToDialog.count(chatId);
}

bool DialogsManager::IsDialogWithUserExist(int userId) const {
    // LoadDialogs() keeps only the links to loaded chats, so a link always
    // points to a dialog. The chat is checked anyway: a dangling link would
    // crash the application in ChatClient::SetNewDialog()
    const auto it = m_UserToChat.find(userId);
    return it != m_UserToChat.end() && IsChatExist(it->second);
}

// TODO rewrite to binary format
void DialogsManager::LoadFromMemory() {
    LoadDialogs();
}

// TODO rewrite to binary format
void DialogsManager::SaveToMemory() const {
    SaveDialogs();
}

void DialogsManager::SaveDialogs() const {
#ifdef Q_OS_WIN
    QSaveFile outFile("dialogs");
#endif

#ifdef Q_OS_MAC
    QSaveFile outFile(QCoreApplication::applicationDirPath() +
                      "/../../../dialogs");
#endif
    if (outFile.open(QIODevice::WriteOnly)) {
        // DataStream writes in binary format
        QDataStream out(&outFile);

        out << static_cast<uint64_t>(m_modelData.size());
        for (auto& dialog : m_modelData) {
            const bool dnEmpty = dialog->m_dialogName.has_value() &&
                                 dialog->m_dialogName->isEmpty();
            const bool inEmpty = dialog->m_InterlocutorName.has_value() &&
                                 dialog->m_InterlocutorName->isEmpty();
            if ((dnEmpty || !dialog->m_dialogName.has_value()) &&
                (inEmpty || !dialog->m_InterlocutorName.has_value())) {
                qWarning()
                    << "[EMPTY-NAME] DialogsManager::SaveDialogs persisting "
                       "dialog with empty/missing name."
                    << "chatId=" << dialog->GetChatId()
                    << "m_dialogName.has_value="
                    << dialog->m_dialogName.has_value()
                    << "m_InterlocutorName.has_value="
                    << dialog->m_InterlocutorName.has_value();
            }
            out << *dialog;
        }

        int32_t size = m_UserToChat.size();
        out << size;

        // We record the elements of the container
        for (const auto& [key, value] : m_UserToChat) {
            out << key;
            out << value;
        }

        if (out.status() != QDataStream::Ok || !outFile.commit()) {
            qWarning() << "SaveDialogs: cannot save dialogs:"
                       << outFile.errorString();
        }
    }
}

void DialogsManager::LoadDialogs() {
#ifdef Q_OS_WIN
    QFile inFile("dialogs");
#endif

#ifdef Q_OS_MAC
    QFile inFile(QCoreApplication::applicationDirPath() + "/../../../dialogs");
#endif

    if (inFile.open(QIODevice::ReadOnly)) {
        emit dialogsAboutToBeReset();
        m_IdToDialog.clear();
        m_modelData.clear();
        m_UserToChat.clear();

        QDataStream in(&inFile);

        uint64_t dialogsCount = 0;
        in >> dialogsCount;
        qDebug() << "LoadDialogs: file" << inFile.fileName() << "contains"
                 << dialogsCount << "dialog(s)";

        for (uint64_t i = 0; i < dialogsCount; i++) {
            std::shared_ptr<Dialog> currentDialog = std::make_shared<Dialog>();
            in >> *currentDialog;
            if (in.status() != QDataStream::Ok) {
                qWarning() << "LoadDialogs: file is damaged, restored" << i
                           << "of" << dialogsCount << "dialog(s)";
                break;  // We keep the dialogues read before the point of damage
            }

            const bool dnEmpty = currentDialog->m_dialogName.has_value() &&
                                 currentDialog->m_dialogName->isEmpty();
            const bool inEmpty =
                currentDialog->m_InterlocutorName.has_value() &&
                currentDialog->m_InterlocutorName->isEmpty();
            if ((dnEmpty || !currentDialog->m_dialogName.has_value()) &&
                (inEmpty || !currentDialog->m_InterlocutorName.has_value())) {
                qWarning()
                    << "[EMPTY-NAME] DialogsManager::LoadDialogs loaded dialog "
                       "with empty/missing name."
                    << "chatId=" << currentDialog->GetChatId()
                    << "m_dialogName.has_value="
                    << currentDialog->m_dialogName.has_value()
                    << "m_InterlocutorName.has_value="
                    << currentDialog->m_InterlocutorName.has_value();
            }

            if (!currentDialog->m_messages.empty()) {
                m_modelData.push_back(currentDialog);
                m_IdToDialog.emplace(currentDialog->GetChatId(),
                                     std::prev(m_modelData.end()));
            }
        }

        int32_t size = 0;
        in >> size;

        for (int i = 0; i < size && in.status() == QDataStream::Ok; i++) {
            int32_t userId = 0, chatId = 0;
            in >> userId >> chatId;
            // A link is kept only if its chat has been loaded (dialogs without
            // messages are skipped above), so every link points to a dialog
            if (in.status() == QDataStream::Ok && IsChatExist(chatId))
                m_UserToChat[userId] = chatId;
        }

        // An empty file has nothing to recover
        const bool damaged = in.status() != QDataStream::Ok && inFile.size() > 0;
        inFile.close();
        if (damaged) {
            KeepDamagedFile(inFile.fileName());
        }
        emit dialogsReset();
    }
}

int DialogsManager::DialogsCount() const {
    return m_modelData.size();
}

void DialogsManager::Clear() {
    emit dialogsAboutToBeReset();
    m_modelData.clear();
    m_IdToDialog.clear();
    m_UserToChat.clear();
    emit dialogsReset();
}
