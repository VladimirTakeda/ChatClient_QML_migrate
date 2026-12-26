#include <QApplication>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QSettings>
#include <QUrlQuery>
#include <utility>

#include "chatclient.h"

#include <src/model/chathistorymodel.h>
#include <src/model/contactsmodel.h>
#include <src/model/data/dialogsmanager.h>
#include <src/model/searchmodel.h>

#include <src/network/httpclient.h>
#include <src/network/websocketclient.h>

#include <src/utils/qmlsingleton.h>
#include <src/utils/utils.h>

// const int port = 49313;
// const QString host = "localhost";
// The server can be changed without rebuilding: set the environment variable
// CHATCLIENT_HOST (for example, to a test server)
const QString host = qEnvironmentVariable("CHATCLIENT_HOST", "zloypes.com");

class QListWidgetItem;

namespace {

std::vector<UserInfo> ParseUsers(QByteArray reply) {
    qDebug() << reply;
    QJsonDocument itemDoc = QJsonDocument::fromJson(reply);
    QJsonObject rootObject = itemDoc.object();
    QJsonArray array = rootObject.value("users").toArray();
    std::vector<UserInfo> answer;
    int currUserId = getCurrUserId();
    for (const auto& value : std::as_const(array)) {
        QJsonObject obj = value.toObject();
        if (obj["id"].toInt() != currUserId)
            answer.emplace_back(obj["id"].toInt(), obj["nickname"].toString());
    }
    return answer;
}

}  // namespace

ChatClient::ChatClient(std::shared_ptr<ContactsModel> contactsModel,
                       std::shared_ptr<SearchModel> searchModel,
                       std::shared_ptr<ChatHistoryModel> chatHistoryModel,
                       QObject* parent)
    : QObject(parent),
      m_httpClient(std::make_shared<HttpClient>()),
      m_dialogsManager(std::make_shared<DialogsManager>()),
      m_contactsModel(contactsModel),
      m_searchModel(searchModel),
      m_chatHistoryModel(chatHistoryModel) {
    Q_ASSERT_X(!s_instance, "ChatClient",
               "ChatClient must be created only once");
    s_instance = this;

    loadDialogs();
    // The saved dialogs must belong to the registered user
    if (isUserRegistered())
        m_dialogsManager->ClaimFor(getCurrUserId());

    m_contactsModel->SetDataSource(m_dialogsManager);
    m_searchModel->SetDataSource(std::vector<UserInfo>());
    connect(m_searchModel.get(), &SearchModel::userSelected, this,
            &ChatClient::SetNewDialog);

    // A new message of the open chat is shown by inserting one row into the
    // history. (ContactsModel subscribes to the manager by itself)
    connect(m_dialogsManager.get(), &DialogsManager::messageAboutToBeAdded,
            m_chatHistoryModel.get(),
            &ChatHistoryModel::OnMessageAboutToBeAdded);
    connect(m_dialogsManager.get(), &DialogsManager::messageAdded,
            m_chatHistoryModel.get(), &ChatHistoryModel::OnMessageAdded);
}

// need because of std::unique_ptr<WebSocket::WebSocketClient> m_client field
ChatClient::~ChatClient() {};

ChatClient* ChatClient::create(QQmlEngine*, QJSEngine*) {
    return ExposeExistingInstance(s_instance.data());
}

void ChatClient::SetUpWSConnection() {
    // QUrlQuery takes care of the special characters of the values
    QUrlQuery query;
    query.addQueryItem("user_id", QString::number(getCurrUserId()));
    query.addQueryItem("device_id", getCurrDeviceId());
    QUrl url;
    url.setScheme("wss");
    url.setHost(host);
    url.setPath("/create");
    url.setQuery(query);

    m_client.reset(new WebSocket::WebSocketClient(
        url,
        std::bind(&ChatClient::GotNewMessage, this, std::placeholders::_1)));
    connect(&m_client->m_socket, &QWebSocket::connected, this,
            []() { qDebug() << "WebSocket connected successfully"; });

    connect(&m_client->m_socket, &QWebSocket::disconnected, this,
            []() { qDebug() << "WebSocket disconnected"; });

    connect(
        &m_client->m_socket,
        QOverload<QAbstractSocket::SocketError>::of(&QWebSocket::errorOccurred),
        this, [](QAbstractSocket::SocketError error) {
            qDebug() << "WebSocket error:" << error;
        });

    // Add state change monitoring
    connect(&m_client->m_socket, &QWebSocket::stateChanged, this,
            [](QAbstractSocket::SocketState state) {
                qDebug() << "WebSocket state changed to:" << state;
            });
}

void ChatClient::loadDialogs() {
    qDebug() << "Start loading dialogs";
    m_dialogsManager->LoadFromMemory();
}

void ChatClient::saveDialogs() const {
    qDebug() << "Start saving dialogs";
    m_dialogsManager->SaveToMemory();
}

void ChatClient::GotNewMessage(WebSocket::Message msg) {
    qDebug() << __FUNCTION__;
    auto processMessage = [this, msg]() {
        qDebug() << "We are inside the lambda";
        if (!m_dialogsManager->IsChatExist(msg.chatTo)) {
            if (!msg.chatName.has_value() || msg.chatName->isEmpty()) {
                qWarning()
                    << "[EMPTY-NAME] GotNewMessage: inbound WebSocket Message "
                       "has empty chatName."
                    << "has_value=" << msg.chatName.has_value()
                    << "userFrom=" << msg.userFrom << "chatTo=" << msg.chatTo;
            }
            m_dialogsManager->CreateNewChat(msg.userFrom, msg.chatTo,
                                            msg.chatName.value());
        }
        qDebug() << "[TIME] ChatClient::GotNewMessage storing msg.time valid="
                 << msg.time.isValid()
                 << "value=" << msg.time.toString(Qt::ISODate)
                 << "chatTo=" << msg.chatTo
                 << "isMyMessage=" << msg.isMyMessage;
        // a message of the open chat doesn't raise the unread counter
        const bool isSelectedDialog =
            m_currChat && m_currChat->m_chatId == msg.chatTo;
        // The manager moves the chat to the top, adds the message and tells the
        // models what has changed, so they are not reset. The highlighted row
        // of the list follows its chat by itself
        m_dialogsManager->AddMessage(
            msg.chatTo, {msg.text, msg.isMyMessage, msg.time, msg.attachments},
            !isSelectedDialog);
#if 0
        OnGotNotification(
            msg.chatName.value(), msg.text,
            (*m_dialogsManager->m_IdToDialog.at(msg.chatTo))->m_unreadCount,
            msg.time);
#endif
        // to prevent double connection? because we invoke void
        // ChatClient::GotNewMessage(WebSocket::Message msg) several times
        QObject::disconnect(this, &ChatClient::AttachmentsDownloaded, this,
                            nullptr);
    };

    if (!msg.attachments.empty()) {
        // Connecting to the download completion signal
        connect(this, &ChatClient::AttachmentsDownloaded, this, processMessage);
        DownLoadAttachments(msg.attachments[0]);
    } else {
        qDebug() << "Invoke lambda";
        processMessage();
    }
}

bool ChatClient::isUserRegistered() {
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    qDebug() << "curr path" << settings.fileName();

    return settings.value("registered", false).toBool();
}

void ChatClient::connectToServer() {
    // No connection is made for an unregistered user, and a connection that
    // already exists is not replaced
    if (!isUserRegistered() || m_client)
        return;

    SetUpWSConnection();
}

void ChatClient::sendNewMessage(const QString& message,
                                QVector<QString> attachments) {
    qDebug() << __FUNCTION__ << " ???? ";
    QJsonObject obj;
    obj["content"] = message;
    obj["user_from_id"] = getCurrUserId();
    obj["chat_to_id"] = m_currChat ? m_currChat->GetChatId() : -1;
    obj["chat_name"] = getCurrUserName();

    QJsonArray jsonArray;

    for (const auto& elem : attachments) {
        jsonArray.append(elem);
    }

    obj["attachments"] = jsonArray;

    QJsonDocument doc(obj);

    m_client->SendTextMessage(doc.toJson(QJsonDocument::Compact));
}

void ChatClient::DownLoadAttachments(const QString& attachedFileName) {
    QString fileName = QString("QCoreApplication::applicationDirPath()") +
                       "/../../../images/" + attachedFileName;
    if (!QFile::exists(fileName)) {
        qDebug() << "Error! File not exist!";
        QNetworkRequest request;

        QJsonObject obj;
        obj["file_id"] = attachedFileName;
        QJsonDocument doc(obj);
        QByteArray data = doc.toJson();

        QUrl url;

        url.setScheme("https");
        url.setHost(host);
        url.setPath("/getFile");
        request.setUrl(url);
        request.setRawHeader("Content-Type", "application/json");
        std::vector<std::pair<std::string, QVariant>> properties = {
            {"attachmentName", attachedFileName}};
        m_httpClient->sendHttpRequest(
            std::move(request), std::move(data), properties,
            std::bind(&ChatClient::DownLoadAttachmentsReply, this,
                      std::placeholders::_1));
    } else {
        qDebug() << "Invoke lambda by signal";
        emit AttachmentsDownloaded();
    }
}

void ChatClient::updateCurrentChat(int index) {
    qDebug() << "update curr Chat: " << index;
    m_currChat = m_dialogsManager->GetDialogByIndex(index);
    m_dialogsManager->MarkAsRead(m_currChat->GetChatId());
    m_chatHistoryModel->SetDataSource(m_currChat);
    emit currentChatNameChanged();
}

QString ChatClient::currentChatName() const {
    return m_currChat ? m_currChat->GetName() : QString();
}

QString ChatClient::currentUserName() const {
    return getCurrUserName();
}

void ChatClient::logout() {
    qDebug() << "logout";
    m_client.reset();
    m_currChat.reset();
    m_dialogsManager
        ->Clear();  // ContactsModel is reset by the manager's signals
    m_chatHistoryModel->SetDataSource(nullptr);
    QFile::remove(settingsFilePath());

#ifdef Q_OS_WIN
    const QString basePath = QCoreApplication::applicationDirPath();
    QFile::remove("dialogs");
    QDir(basePath + "/images").removeRecursively();
#endif
#ifdef Q_OS_MAC
    const QString basePath =
        QCoreApplication::applicationDirPath() + "/../../..";
    QFile::remove(basePath + "/dialogs");
    QDir(basePath + "/images").removeRecursively();
#endif

    emit currentChatNameChanged();
    emit currentUserNameChanged();
    emit goToStartWidget();
}

QString ScaleSizeImage(const QString& filePath) {
    QPixmap pixmap(QUrl(filePath).toLocalFile());
    if (pixmap.width() > 640 || pixmap.height() > 640) {
        // Reducing the image size
        qreal scaleFactor =
            qMin(640.0 / pixmap.width(), 640.0 / pixmap.height());
        pixmap =
            pixmap.scaled(pixmap.size() * scaleFactor, Qt::KeepAspectRatio);
    }
    // Saving an image
    QFileInfo originalFileInfo(filePath);
    QString originalFileName = originalFileInfo.fileName();

    // Create a new path with the same file name
    QString fileName = QString(QCoreApplication::applicationDirPath()) +
                       "/../../../images/" + originalFileName;

    QFileInfo fileInfo(fileName);
    QDir().mkpath(
        fileInfo.absolutePath());  // Create a folder if it doesn't exist.

    if (!pixmap.toImage().save(fileName))
        qDebug() << "Alarm";
    return fileName;
}

void ChatClient::sendImage(const QString& path, const QString& message) {
    if (path.isEmpty() && message.isEmpty())
        return;
    QString scalesPath = path;
    if (!path.isEmpty()) {
        scalesPath = ScaleSizeImage(path);
    }

    QHttpMultiPart* multiPart =
        new QHttpMultiPart(QHttpMultiPart::FormDataType);

    QHttpPart filePart;
    filePart.setHeader(
        QNetworkRequest::ContentDispositionHeader,
        QVariant("form-data; name=\"file\"; filename=\"" + scalesPath + "\""));

    QFile* file = new QFile(scalesPath, multiPart);  // Parent immediately
    if (!file->open(QIODevice::ReadOnly)) {
        qWarning() << "sendImage: cannot open" << scalesPath
                   << file->errorString();
        delete multiPart;  // Will delete file as a child
        return;
    }
    filePart.setBodyDevice(file);
    filePart.setBodyDevice(file);
    file->setParent(multiPart);

    multiPart->append(filePart);

    QUrl url;
    url.setScheme("https");
    url.setHost(host);
    url.setPath("/uploadFile");

    QUrlQuery urlQuery;
    urlQuery.addQueryItem("userId", QString::number(getCurrUserId()));
    urlQuery.addQueryItem("chatId", QString::number(m_currChat->m_chatId));

    url.setQuery(urlQuery);

    QNetworkRequest request(url);

    std::vector<std::pair<std::string, QVariant>> properties = {
        {"message", message}};
    m_httpClient->sendHttpRequest(
        std::move(request), multiPart, properties,
        std::bind(&ChatClient::SendImageReply, this, std::placeholders::_1));
}

void ChatClient::SendImageReply(QNetworkReply* reply) {
    if (reply->error() == QNetworkReply::NoError) {
        QJsonDocument itemDoc = QJsonDocument::fromJson(reply->readAll());
        QJsonObject rootObject = itemDoc.object();
        qDebug() << "got fileId" << rootObject.value("file_id").toString();
        QString message = reply->property("message").toString();
        sendNewMessage(message, {rootObject.value("file_id").toString()});
    } else {
        qDebug() << "Failure" << reply->errorString();
    }
}

void ChatClient::LookingForPeople(const QString& prefix) {
    if (prefix.isEmpty())
        return;

    QNetworkRequest request;

    QJsonObject obj;
    obj["search_prefix"] = prefix;
    obj["this_user_id"] = getCurrUserId();
    QJsonDocument doc(obj);
    QByteArray data = doc.toJson();

    QUrl url;

    url.setScheme("https");
    url.setHost(host);
    url.setPath("/get_users_by_prefix");
    request.setUrl(url);
    request.setRawHeader("Content-Type", "application/json");

    qDebug() << "send search request with prefix: " << prefix;
    m_httpClient->sendHttpRequest(std::move(request), std::move(data), {},
                                  std::bind(&ChatClient::LookingForPeopleReply,
                                            this, std::placeholders::_1));
}

void ChatClient::LookingForPeopleReply(QNetworkReply* reply) {
    if (reply->error() == QNetworkReply::NoError) {
        qDebug() << "got search reques";
        SetSearchResults(ParseUsers(reply->readAll()));
    } else {
        qDebug() << "Failure" << reply->errorString();
    }
}

void ChatClient::SetSearchResults(std::vector<UserInfo>&& results) {
    m_searchModel->SetDataSource(std::move(results));
}

void ChatClient::SetNewDialog(int index_) {
    QString login =
        m_searchModel
            ->data(m_searchModel->index(index_), SearchModel::ChatNameRole)
            .toString();
    int userId =
        m_searchModel
            ->data(m_searchModel->index(index_), SearchModel::UserIdRole)
            .toInt();

    if (login.isEmpty()) {
        qWarning()
            << "[EMPTY-NAME] SetNewDialog: SearchModel ChatNameRole is empty."
            << "searchIndex=" << index_ << "userId=" << userId;
    }

    if (!m_dialogsManager->IsDialogWithUserExist(userId)) {
        SendCreateDialogReq(getCurrUserId(), userId, login);
    } else {
        // set curr dialiog with userId
        m_currChat =
            *m_dialogsManager
                 ->m_IdToDialog[m_dialogsManager->m_UserToChat[userId]];
        int indexDialog = std::distance(
            m_dialogsManager->m_modelData.begin(),
            m_dialogsManager
                ->m_IdToDialog[m_dialogsManager->m_UserToChat[userId]]);
        qDebug() << "chat already created: " << indexDialog;
        emit dialogIndexChanged(indexDialog);
        m_chatHistoryModel->SetDataSource(m_currChat);
        emit currentChatNameChanged();
    }
}

void ChatClient::SendCreateDialogReq(int fromUser,
                                     int toUser,
                                     const QString& toUserName) {
    QNetworkRequest request;

    QJsonObject obj;
    obj["from_user"] = fromUser;
    obj["to_user"] = toUser;
    QJsonDocument doc(obj);
    QByteArray data = doc.toJson();

    QUrl url;

    url.setScheme("https");
    url.setHost(host);
    url.setPath("/chats");
    request.setUrl(url);
    request.setRawHeader("Content-Type", "application/json");

    std::vector<std::pair<std::string, QVariant>> properties = {
        {"toUserId", toUser}, {"toUserName", toUserName}};
    m_httpClient->sendHttpRequest(
        std::move(request), std::move(data), properties,
        std::bind(&ChatClient::CreateChatReply, this, std::placeholders::_1));
}

void ChatClient::CreateChatReply(QNetworkReply* reply) {
    if (reply->error() == QNetworkReply::NoError) {
        QJsonDocument itemDoc = QJsonDocument::fromJson(reply->readAll());
        QJsonObject rootObject = itemDoc.object();
        const QString toUserName = reply->property("toUserName").toString();
        if (toUserName.isEmpty()) {
            qWarning() << "[EMPTY-NAME] CreateChatReply: "
                          "reply->property(\"toUserName\") is empty."
                       << "toUserId=" << reply->property("toUserId").toInt()
                       << "chatId=" << rootObject.value("chatId").toInt();
        }
        // the chat is not always a new one, so it is not always in the first
        // row
        const int row = m_dialogsManager->CreateNewChat(
            reply->property("toUserId").toInt(),
            rootObject.value("chatId").toInt(), toUserName);
        m_currChat = m_dialogsManager->GetDialogByIndex(row);
        qDebug() << "changed index by new dialog";
        emit dialogIndexChanged(row);
        m_chatHistoryModel->SetDataSource(m_currChat);
        emit currentChatNameChanged();
    } else {
        qDebug() << "Failure" << reply->errorString();
    }
}

void ChatClient::DownLoadAttachmentsReply(QNetworkReply* reply) {
    if (reply->error() == QNetworkReply::NoError) {
        QByteArray data = reply->readAll();
        qDebug() << "size byteArray" << data.size();
        QDir().mkpath(QCoreApplication::applicationDirPath() +
                      "/../../../images/");
        QFile file(QString(QCoreApplication::applicationDirPath()) +
                   "/../../../images/" +
                   reply->property("attachmentName").toString());
        qDebug() << "file path: =====>" << file.fileName();
        if (file.open(QIODevice::WriteOnly)) {
            file.write(data);
            file.close();
            qDebug() << "File downloaded successfully.";
        } else {
            qDebug() << "Failed to save the file.";
        }
        qDebug() << "file downloaded success";
        emit AttachmentsDownloaded();
        qDebug() << "Invoke lambda by signal reply";
    } else {
        qDebug() << "Failure" << reply->errorString();
    }
}
#if 0
void ChatClient::OnGotNotification(const QString &name, const QString &text,
                                   int64_t unreadCount, const QDateTime &time) {
    /*m_popUp->setPopupText(name, text, unreadCount, time);
m_popUp->show();*/
}
#endif

QString ChatClient::SearchPrefix() const {
    return m_SearchPrefix;
}

void ChatClient::setSearchPrefix(const QString& newSearchPrefix) {
    if (m_SearchPrefix == newSearchPrefix)
        return;
    m_SearchPrefix = newSearchPrefix;
    LookingForPeople(m_SearchPrefix);
    emit SearchPrefixChanged();
}

void ChatClient::registerUser(const QString& login, const QString& password) {
    QNetworkRequest request;

    QJsonObject requestData;
    requestData["deviceId"] = QString(QSysInfo::machineUniqueId());
    requestData["deviceType"] = QSysInfo::productType();
    requestData["login"] = login;
    requestData["password"] = password;

    QJsonDocument doc(requestData);
    QByteArray data = doc.toJson();

    QUrl url;

    url.setScheme("https");
    url.setHost(host);
    url.setPath("/user/register");
    request.setUrl(url);
    qDebug() << url.toString();
    request.setRawHeader("Content-Type", "application/json");
    // without it a silent server would keep the registration screen waiting
    // forever
    request.setTransferTimeout(15000);

    m_httpClient->sendHttpRequest(
        std::move(request), std::move(data), {{"currUserName", login}},
        std::bind(&ChatClient::RegisterUserReply, this, std::placeholders::_1));
}

void ChatClient::RegisterUserReply(QNetworkReply* reply) {
    if (reply->error() != QNetworkReply::NoError) {
        qDebug() << "Failure" << reply->errorString();
        // The details are in the log, the user gets a short explanation
        const int status =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        emit registrationFailed(
            status > 0
                ? tr("Registration failed: the server answered with the error "
                     "%1")
                      .arg(status)
                : tr("Registration failed: cannot connect to the server"));
        return;
    }

    const QJsonObject rootObject =
        QJsonDocument::fromJson(reply->readAll()).object();
    qDebug() << rootObject;

    // Nothing is saved until the answer is complete: a user with the id 0
    // would be "registered" and would connect to the server as nobody
    const int userId = rootObject.value("userId").toInt();
    const QString deviceId = rootObject.value("deviceId").toString();
    if (userId <= 0 || deviceId.isEmpty()) {
        qWarning() << "RegisterUserReply: the answer of the server has no "
                      "userId or deviceId";
        emit registrationFailed(
            tr("Registration failed: unexpected answer of the server"));
        return;
    }

    SaveUserInfo(userId, deviceId, reply->property("currUserName").toString());
    // The saved dialogs may belong to another user (settings.ini was deleted)
    if (!m_dialogsManager->ClaimFor(userId)) {
        m_currChat.reset();
        m_chatHistoryModel->SetDataSource(nullptr);
    }
    SetUpWSConnection();
    emit currentUserNameChanged();
    emit goToMainWidget();
}

void ChatClient::SaveUserInfo(int userId,
                              const QString& deviceId,
                              const QString& userName) {
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    settings.setValue("userId", userId);
    settings.setValue("deviceId", deviceId);
    settings.setValue("registered", true);
    settings.setValue("currUserName", userName);
}
