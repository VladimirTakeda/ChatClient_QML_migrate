#pragma once

#include <QAbstractListModel>
#include <QCoreApplication>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>

class Dialog;

/// A QML model that represents the curretn dialog i.e. it's messages
class ChatHistoryModel : public QAbstractListModel {
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    Q_PROPERTY(QString imagesPath READ imagesPath CONSTANT)

public:
    /// Roles of the model, the names for QML are in roleNames()
    enum Roles {
        MessageRole = Qt::UserRole + 1,
        IsMyMessageRole,
        AttachmentRole,
        MessageTimeRole
    };

    /// No default argument on purpose, see ContactsModel
    explicit ChatHistoryModel(QObject* parent);
    /// QML_SINGLETON factory: gives the QML engine the one ChatHistoryModel
    /// that main() created
    static ChatHistoryModel* create(QQmlEngine*, QJSEngine*);

    /// returns the information about message by index and role (index
    /// represents the message, role represents the exact info about the
    /// message)
    QVariant data(const QModelIndex& index = {},
                  int role = Qt::DisplayRole) const override;
    /// Returns the current model size
    int rowCount(const QModelIndex& parent = {}) const override;
    /// Defines the information about the model element (i.e. message)
    QHash<int, QByteArray> roleNames() const override;
    /// Changes the curretn model data source, i.e. set up a new dialog
    void SetDataSource(std::shared_ptr<Dialog>);
    /// Returns curretn data source
    std::shared_ptr<Dialog> dataSource() const;

    // Connected to the signals of the DialogsManager: when a message is added
    // to the shown chat, only one row is inserted instead of resetting the
    // model
    void OnMessageAboutToBeAdded(int chatId, int row);
    void OnMessageAdded(int chatId);

    QString imagesPath() const {
        return QString("file:///") + QCoreApplication::applicationDirPath() +
               "/../../../images/";
    }
signals:
    /// A sigmal to QML to draw the history from the end (not from the start)
    void scrollToBottom();

private:
    static inline QPointer<ChatHistoryModel> s_instance;

    std::shared_ptr<Dialog> m_chatHistory;
    bool m_signalConnected;
    /// beginInsertRows() was called and endInsertRows() has to follow
    bool m_isInserting = false;
};
