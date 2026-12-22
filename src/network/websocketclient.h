#pragma once

#include <functional>
#include <optional>

#include <QDateTime>
#include <QDebug>
#include <QList>
#include <QObject>
#include <QSslError>
#include <QString>
#include <QUrl>
#include <QVector>
#include <QtWebSockets/QWebSocket>

namespace WebSocket {

/// A struct for websocket message
struct Message {
    QString text;
    std::optional<QString> chatName;
    int userFrom = 0;
    int chatTo = 0;
    bool isMyMessage = false;
    QVector<QString> attachments;  // vector of path (1 right now)
    QDateTime time;
};

/// A class to provide websocket (bidirectional) connection
class WebSocketClient : public QObject {
    Q_OBJECT
public:
    /// @brief Creates a socket and set up the slots for connection
    WebSocketClient(const QUrl& url,
                    std::function<void(Message)> callBack,
                    QObject* parent = nullptr);
    ~WebSocketClient();
    /// @brief send text message to socket
    void SendTextMessage(const QString& msg);
private slots:
    /// @brief Do nothing (just print some logs)
    void OnNewConnection();
    /// @brief Do nothing (just print some logs)
    void OnCloseConnection();
    /// @brief Parse the message and pass it to the callback. A frame that is
    /// not a JSON object, or has no sender or no chat, is dropped
    void OnTextMessageRecieved(QString message);
    /// @brief Log the certificate errors. They are ignored only in a Debug
    /// build (a development server with a self-signed certificate), never in a
    /// release build
    void handle_ssl_errors(const QList<QSslError>& errors);

public:
    QWebSocket m_socket;

private:
    std::function<void(Message)> m_callBack;
};

}  // namespace WebSocket
