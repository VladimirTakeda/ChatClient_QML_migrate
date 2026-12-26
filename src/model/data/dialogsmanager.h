#pragma once

#include <unordered_map>
#include "dialog.h"

class ChatClient;

/// A structure that store all the dialogs of current user and provide API to
/// manupulate them
class DialogsManager : public QObject {
    Q_OBJECT
    friend ChatClient;

public:
    DialogsManager(QObject* parent = nullptr);
    /// @brief Creates a new chat and sets up it id and name. If the chat is
    /// already here, nothing is created: only the link to the user is updated.
    /// Returns the row of the chat in the list (0 for a new chat)
    int CreateNewChat(std::optional<int> userId,
                      int chatId,
                      const QString& userToName);
    /// @brief Adds a message to a chat by id and moves the chat to the top of
    /// the list. If markUnread is true the chat gets one more unread message
    void AddMessage(int chatId, const Message& msg, bool markUnread = false);
    /// @brief Sets the number of unread messages of a chat to zero
    void MarkAsRead(int chatId);
    /// @brief Return a dialog by chat id
    const Dialog& GetDialog(int chatId);
    /// @brief Return a dialog by model index
    std::shared_ptr<Dialog> GetDialogByIndex(int modelIndex);
    /// @brief Check if the chat with presented chatId is exist in local memory
    bool IsChatExist(int chatId) const;
    /// @brief Check if the chat with userId is exist in local memory
    bool IsDialogWithUserExist(int userId) const;

    /// @brief Loads chats from local memory
    void LoadFromMemory();
    /// @brief Saves chats to local memory
    void SaveToMemory() const;

    /// @brief Returns the size of dialogs model, i.e. the number of dialogs
    int DialogsCount() const;
    /// @brief Wipe in-memory dialog state. Does not touch disk.
    void Clear();

    /// @brief The id of the user the dialogs belong to (0 if it is not known:
    /// they were saved by an old version, or nobody has claimed them yet)
    int Owner() const;
    /// @brief Makes the dialogs the dialogs of the user. If they belonged to
    /// another user, they are dropped (a copy of the file is kept next to it as
    /// dialogs.other) and false is returned
    bool ClaimFor(int userId);

signals:
    // The signals below describe every change of the data in the same way as
    // the begin/end functions of QAbstractItemModel do, so the models can show
    // a change without resetting the whole list. "AboutToBe" signals are
    // emitted BEFORE the data changes, the others right after it.

    /// A new dialog is going to appear in the list at the given row
    void dialogAboutToBeInserted(int row);
    void dialogInserted();
    /// The dialog at row `from` is going to move to row `to`
    void dialogAboutToBeMoved(int from, int to);
    void dialogMoved();
    /// The data of the dialog (last message, unread counter) has changed
    void dialogChanged(int row);
    /// All the dialogs are going to be replaced (loading from disk, logout)
    void dialogsAboutToBeReset();
    void dialogsReset();

    /// A message is going to be added to the end of the chat
    void messageAboutToBeAdded(int chatId, int row);
    void messageAdded(int chatId);

private:
    // Saves dialogs model to local memory
    void SaveDialogs() const;
    // Loads dialogs model from local memory
    void LoadDialogs();
    // The path of the file with the dialogs
    static QString FilePath();

private:
    std::unordered_map<int32_t, int32_t> m_UserToChat;
    std::unordered_map<int32_t, std::list<std::shared_ptr<Dialog>>::iterator>
        m_IdToDialog;
    std::list<std::shared_ptr<Dialog>> m_modelData;
    int32_t m_ownerId = 0;
};
