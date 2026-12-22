#include "websocketclient.h"
#include <src/utils/utils.h>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>

namespace WebSocket {

WebSocketClient::WebSocketClient(const QUrl& url,
                                 std::function<void(Message)> callBack,
                                 QObject* parent)
    : QObject(parent), m_socket(), m_callBack(std::move(callBack)) {
    connect(
        &m_socket,
        QOverload<QAbstractSocket::SocketError>::of(&QWebSocket::errorOccurred),
        this, [](QAbstractSocket::SocketError) { qDebug() << "Error"; });

    connect(&m_socket, &QWebSocket::connected, this,
            &WebSocketClient::OnNewConnection);

    connect(&m_socket, &QWebSocket::disconnected, this,
            &WebSocketClient::OnCloseConnection);

    // Connected once, here: if it were connected in OnNewConnection(), every
    // new connection of this socket would add one more handler and each message
    // would be processed several times
    connect(&m_socket, &QWebSocket::textMessageReceived, this,
            &WebSocketClient::OnTextMessageRecieved);

    connect(&m_socket,
            QOverload<const QList<QSslError>&>::of(&QWebSocket::sslErrors),
            this, &WebSocketClient::handle_ssl_errors);

    qDebug() << "websocket path " << url.path();
    qDebug() << "websocket port " << url.port();
    qDebug() << "websocket url " << url.url();
    qDebug() << "websocket host " << url.host();
    m_socket.open(url);
    qDebug() << m_socket.state();
}

WebSocketClient::~WebSocketClient() {};

void WebSocketClient::SendTextMessage(const QString& msg) {
    qDebug() << msg;
    qDebug() << "Sended bytes : " << m_socket.sendTextMessage(msg);
}

void WebSocketClient::OnNewConnection() {
    qDebug() << "New Connection";
}

void WebSocketClient::OnCloseConnection() {
    qDebug() << "Closed Connection";
}

void WebSocketClient::OnTextMessageRecieved(QString message) {
    QJsonParseError parseError;
    const QJsonDocument itemDoc =
        QJsonDocument::fromJson(message.toUtf8(), &parseError);
    if (parseError.error != QJsonParseError::NoError || !itemDoc.isObject()) {
        qWarning() << "WebSocket: a frame is dropped, it is not a JSON object:"
                   << parseError.errorString();
        return;
    }
    const QJsonObject rootObject = itemDoc.object();

    // Without these two numbers it is unknown whose message it is and which
    // chat it belongs to
    for (const char* key : {"user_from_id", "chat_to_id"}) {
        if (!rootObject.value(QLatin1String(key)).isDouble()) {
            qWarning() << "WebSocket: a frame is dropped, there is no number in"
                       << key;
            return;
        }
    }

    Message msg;
    msg.text = rootObject.value("content").toString();
    msg.userFrom = rootObject.value("user_from_id").toInt();
    msg.chatTo = rootObject.value("chat_to_id").toInt();
    msg.chatName = rootObject.value("chat_name").toString();
    msg.isMyMessage = (msg.userFrom == getCurrUserId());

    const QJsonArray array = rootObject.value("attachments").toArray();
    for (const QJsonValue& value : array) {
        msg.attachments.push_back(value.toString());
    }

    msg.time =
        QDateTime::fromString(rootObject.value("time").toString(), Qt::ISODate)
            .toLocalTime();
    if (!msg.time.isValid()) {
        // the server has not sent a usable time
        msg.time = QDateTime::currentDateTime();
    }

    m_callBack(msg);
}

void WebSocketClient::handle_ssl_errors(const QList<QSslError>& errors) {
    for (const QSslError& error : errors)
        qWarning() << "WebSocket SSL error:" << error.errorString();

#ifndef QT_NO_DEBUG
    // Debug builds only: a development server may have a self-signed
    // certificate. A release build must never switch the check off
    m_socket.ignoreSslErrors();
#endif
}
}  // namespace WebSocket
