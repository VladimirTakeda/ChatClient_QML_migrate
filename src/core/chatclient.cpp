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
const QString host = "zloypes.com";
// const QString host = "localhost";

class QListWidgetItem;

namespace {

std::vector<UserInfo> ParseUsers(QByteArray reply) {
    qDebug() << reply;
    QJsonDocument itemDoc = QJsonDocument::fromJson(reply);
    QJsonObject rootObject = itemDoc.object();
    QJsonArray array = rootObject.value("users").toArray();
    std::vector<UserInfo> answer;
    int currUserId = getCurrUserId();
    for (const auto &value : std::as_const(array)) {
        QJsonObject obj = value.toObject();
        if (obj["id"].toInt() != currUserId)
            answer.emplace_back(obj["id"].toInt(), obj["nickname"].toString());
    }
    return answer;
}

} // namespace

ChatClient::ChatClient(std::shared_ptr<ContactsModel> contactsModel,
                       std::shared_ptr<SearchModel> searchModel,
                       std::shared_ptr<ChatHistoryModel> chatHistoryModel,
                       QObject *parent)
    : QObject(parent), m_httpClient(std::make_shared<HttpClient>()),
    m_dialogsManager(std::make_shared<DialogsManager>()),
    m_contactsModel(contactsModel), m_searchModel(searchModel),
    m_chatHistoryModel(chatHistoryModel) {
    Q_ASSERT_X(!s_instance, "ChatClient", "ChatClient must be created only once");
    s_instance = this;

    loadDialogs();

    m_contactsModel->SetDataSource(m_dialogsManager);
    m_searchModel->SetDataSource(std::vector<UserInfo>());
    connect(m_searchModel.get(), &SearchModel::ItemClicked, this,
            &ChatClient::SetNewDialog);
}

// need because of std::unique_ptr<WebSocket::WebSocketClient> m_client field
ChatClient::~ChatClient() {};

ChatClient *ChatClient::create(QQmlEngine *, QJSEngine *) {
    return ExposeExistingInstance(s_instance.data());
}

void ChatClient::SetUpWSConnection() {
    QString url = QString("wss://%1/create?user_id=%2&device_id=%3")
    .arg(host)
        .arg(getCurrUserId())
        .arg(getCurrDeviceId());
    m_client.reset(new WebSocket::WebSocketClient(
        QUrl(url),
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
                qWarning() << "[EMPTY-NAME] GotNewMessage: inbound WebSocket Message "
                              "has empty chatName."
                           << "has_value=" << msg.chatName.has_value()
                           << "userFrom=" << msg.userFrom << "chatTo=" << msg.chatTo;
            }
            m_dialogsManager->CreateNewChat(msg.userFrom, msg.chatTo,
                                            msg.chatName.value());
        }
        qDebug() << "[TIME] ChatClient::GotNewMessage storing msg.time valid="
                 << msg.time.isValid() << "value=" << msg.time.toString(Qt::ISODate)
                 << "chatTo=" << msg.chatTo << "isMyMessage=" << msg.isMyMessage;
        m_dialogsManager->AddMessage(
            msg.chatTo, {msg.text, msg.isMyMessage, msg.time, msg.attachments});
        // if it's current dialog then update otherwise no
        bool IsSelectedDialog = false;
        if (m_currChat && m_currChat->m_chatId == msg.chatTo)
            IsSelectedDialog = true;

        [&](int userId, [[maybe_unused]] const QString &lastMessage, bool NeedIncrement,
            [[maybe_unused]] const QDateTime &localMsgTime) {
            if (NeedIncrement) {
                (*(m_dialogsManager->m_IdToDialog.at(userId)))->m_unreadCount++;
            }
        }(msg.chatTo, msg.text, !IsSelectedDialog, msg.time);

        // hack
        if (m_currChat)
            m_chatHistoryModel->SetDataSource(m_currChat);
        m_contactsModel->SetDataSource(m_dialogsManager);
        // update qml index
        qDebug() << "new message changes the index";
        if (m_currChat)
            emit dialogIndexChanged(
                std::distance(m_dialogsManager->m_modelData.begin(),
                              m_dialogsManager->m_IdToDialog[m_currChat->m_chatId]));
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
        // Подключаемся к сигналу о завершении загрузки
        connect(this, &ChatClient::AttachmentsDownloaded, this, processMessage);
        DownLoadAttachments(msg.attachments[0]);
    } else {
        qDebug() << "Invoke lambda";
        processMessage();
    }
}

bool ChatClient::isUserRegistered() {
#ifdef Q_OS_WIN
    QSettings settings(QCoreApplication::applicationDirPath() + "/settings.ini",
                       QSettings::IniFormat);
#endif

#ifdef Q_OS_MAC
    QSettings settings(QCoreApplication::applicationDirPath() +
                           "/../../../settings.ini",
                       QSettings::IniFormat);
#endif

    qDebug() << "curr path" << settings.fileName();

    bool IsRegistered = settings.value("registered", false).toBool();
    if (IsRegistered)
        SetUpWSConnection();

    return IsRegistered;
}

void ChatClient::sendNewMessage(const QString &message,
                                QVector<QString> attachments) {
    qDebug() << __FUNCTION__ << " ???? ";
    QJsonObject obj;
    obj["content"] = message;
    obj["user_from_id"] = getCurrUserId();
    obj["chat_to_id"] = m_currChat ? m_currChat->GetChatId() : -1;
    obj["chat_name"] = getCurrUserName();

    QJsonArray jsonArray;

    for (const auto &elem : attachments) {
        jsonArray.append(elem);
    }

    obj["attachments"] = jsonArray;

    QJsonDocument doc(obj);

    m_client->SendTextMessage(doc.toJson(QJsonDocument::Compact));
}

void ChatClient::DownLoadAttachments(const QString &attachedFileName) {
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
    m_currChat->m_unreadCount = 0;
    m_contactsModel->SetDataSource(m_dialogsManager);
    m_chatHistoryModel->SetDataSource(m_currChat);
    emit currentChatNameChanged();
}

QString ChatClient::currentChatName() const {
    return m_currChat ? m_currChat->GetName() : QString();
}

QString ChatClient::currentUserName() const { return getCurrUserName(); }

void ChatClient::logout() {
    qDebug() << "logout";
    m_client.reset();
    m_currChat.reset();
    m_dialogsManager->Clear();
    m_contactsModel->SetDataSource(m_dialogsManager);
    m_chatHistoryModel->SetDataSource(nullptr);

#ifdef Q_OS_WIN
    const QString basePath = QCoreApplication::applicationDirPath();
    QFile::remove(basePath + "/settings.ini");
    QFile::remove("dialogs");
    QDir(basePath + "/images").removeRecursively();
#endif
#ifdef Q_OS_MAC
    const QString basePath = QCoreApplication::applicationDirPath() + "/../../..";
    QFile::remove(basePath + "/settings.ini");
    QFile::remove(basePath + "/dialogs");
    QDir(basePath + "/images").removeRecursively();
#endif

    emit currentChatNameChanged();
    emit currentUserNameChanged();
    emit goToStartWidget();
}

QString ScaleSizeImage(const QString &filePath) {
    QPixmap pixmap(QUrl(filePath).toLocalFile());
    if (pixmap.width() > 640 || pixmap.height() > 640) {
        // Уменьшение изображения
        qreal scaleFactor = qMin(640.0 / pixmap.width(), 640.0 / pixmap.height());
        pixmap = pixmap.scaled(pixmap.size() * scaleFactor, Qt::KeepAspectRatio);
    }
    // Сохранение изображения
    QFileInfo originalFileInfo(filePath);
    QString originalFileName = originalFileInfo.fileName();

    // Создаем новый путь с тем же именем файла
    QString fileName = QString(QCoreApplication::applicationDirPath()) +
                       "/../../../images/" + originalFileName;

    QFileInfo fileInfo(fileName);
    QDir().mkpath(fileInfo.absolutePath()); // Создаем папку, если её нет

    if (!pixmap.toImage().save(fileName))
        qDebug() << "Alarm";
    return fileName;
}

void ChatClient::sendImage(const QString &path, const QString &message) {
    if (path.isEmpty() && message.isEmpty())
        return;
    QString scalesPath = path;
    if (!path.isEmpty()) {
        scalesPath = ScaleSizeImage(path);
    }

    QHttpMultiPart *multiPart = new QHttpMultiPart(QHttpMultiPart::FormDataType);

    QHttpPart filePart;
    filePart.setHeader(
        QNetworkRequest::ContentDispositionHeader,
        QVariant("form-data; name=\"file\"; filename=\"" + scalesPath + "\""));

    QFile *file = new QFile(scalesPath, multiPart); // parent сразу
    if (!file->open(QIODevice::ReadOnly)) {
        qWarning() << "sendImage: cannot open" << scalesPath << file->errorString();
        delete multiPart; // удалит и file как дочерний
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

void ChatClient::SendImageReply(QNetworkReply *reply) {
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

void ChatClient::LookingForPeople(const QString &prefix) {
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

void ChatClient::LookingForPeopleReply(QNetworkReply *reply) {
    if (reply->error() == QNetworkReply::NoError) {
        qDebug() << "got search reques";
        SetSearchResults(ParseUsers(reply->readAll()));
    } else {
        qDebug() << "Failure" << reply->errorString();
    }
}

void ChatClient::SetSearchResults(std::vector<UserInfo> &&results) {
    m_searchModel->SetDataSource(std::move(results));
}

void ChatClient::SetNewDialog(int index_) {
    QString login =
        m_searchModel
            ->data(m_searchModel->index(index_), ContactsRoles::ChatNameRole)
            .toString();
    int userId =
        m_searchModel
            ->data(m_searchModel->index(index_), ContactsRoles::UserIdRole)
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
            *m_dialogsManager->m_IdToDialog[m_dialogsManager->m_UserToChat[userId]];
        int indexDialog = std::distance(
            m_dialogsManager->m_modelData.begin(),
            m_dialogsManager->m_IdToDialog[m_dialogsManager->m_UserToChat[userId]]);
        qDebug() << "chat already created: " << indexDialog;
        emit dialogIndexChanged(indexDialog);
        m_chatHistoryModel->SetDataSource(m_currChat);
        emit currentChatNameChanged();
    }
}

void ChatClient::SendCreateDialogReq(int fromUser, int toUser,
                                     const QString &toUserName) {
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

void ChatClient::CreateChatReply(QNetworkReply *reply) {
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
        m_dialogsManager->CreateNewChat(reply->property("toUserId").toInt(),
                                        rootObject.value("chatId").toInt(),
                                        toUserName);
        m_contactsModel->SetDataSource(m_dialogsManager);
        m_currChat = m_dialogsManager->GetDialogByIndex(0);
        qDebug() << "changed index by new dialog";
        emit dialogIndexChanged(0);
        m_chatHistoryModel->SetDataSource(m_currChat);
        emit currentChatNameChanged();
    } else {
        qDebug() << "Failure" << reply->errorString();
    }
}

void ChatClient::DownLoadAttachmentsReply(QNetworkReply *reply) {
    if (reply->error() == QNetworkReply::NoError) {
        QByteArray data = reply->readAll();
        qDebug() << "size byteArray" << data.size();
        QDir().mkpath(QCoreApplication::applicationDirPath() + "/../../../images/");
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

QString ChatClient::SearchPrefix() const { return m_SearchPrefix; }

void ChatClient::setSearchPrefix(const QString &newSearchPrefix) {
    if (m_SearchPrefix == newSearchPrefix)
        return;
    m_SearchPrefix = newSearchPrefix;
    LookingForPeople(m_SearchPrefix);
    emit SearchPrefixChanged();
}

void ChatClient::registerUser(const QString &login, const QString &password) {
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

    m_httpClient->sendHttpRequest(
        std::move(request), std::move(data), {{"currUserName", login}},
        std::bind(&ChatClient::RegisterUserReply, this, std::placeholders::_1));
}

void ChatClient::RegisterUserReply(QNetworkReply *reply) {
    if (reply->error() == QNetworkReply::NoError) {
        QJsonDocument itemDoc = QJsonDocument::fromJson(reply->readAll());
        QJsonObject rootObject = itemDoc.object();
        qDebug() << rootObject;
        SaveUserInfo(rootObject.value("userId").toInt(),
                     rootObject.value("deviceId").toString(),
                     reply->property("currUserName").toString());
        SetUpWSConnection();
        emit currentUserNameChanged();
        emit goToMainWidget();
    } else {
        qDebug() << "Failure" << reply->errorString();
    }
}

void ChatClient::SaveUserInfo(int userId, const QString &deviceId,
                              const QString &userName) {
#ifdef Q_OS_WIN
    QSettings settings(QCoreApplication::applicationDirPath() + "/settings.ini",
                       QSettings::IniFormat);
#endif

#ifdef Q_OS_MAC
    QSettings settings(QCoreApplication::applicationDirPath() +
                           "/../../../settings.ini",
                       QSettings::IniFormat);
#endif
    settings.setValue("userId", userId);
    settings.setValue("deviceId", deviceId);
    settings.setValue("registered", true);
    settings.setValue("currUserName", userName);
}
