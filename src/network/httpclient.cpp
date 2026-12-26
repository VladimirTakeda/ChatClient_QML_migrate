#include "httpclient.h"
#include <QHttpMultiPart>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QVariant>
#include <vector>

HttpClient::HttpClient(QObject* parent) : QObject(parent) {
    m_networkManager = new QNetworkAccessManager(this);
    connect(m_networkManager, &QNetworkAccessManager::finished, this,
            &HttpClient::onRequestFinished);
}

void HttpClient::sendHttpRequest(
    QNetworkRequest&& request,
    QByteArray&& data,
    const std::vector<std::pair<std::string, QVariant>>& properties,
    std::function<void(QNetworkReply*)> callBack) {
    QNetworkReply* reply = m_networkManager->post(request, data);
    for (const auto& [key, value] : properties) {
        reply->setProperty(key.c_str(), value);
    }
    m_reqToFunc[reply] = callBack;

    connect(reply, &QNetworkReply::sslErrors, this, &HttpClient::onSslErrors);
}

void HttpClient::sendHttpRequest(
    QNetworkRequest&& request,
    QHttpMultiPart* multipart,
    const std::vector<std::pair<std::string, QVariant>>& properties,
    std::function<void(QNetworkReply*)> callBack) {
    QNetworkReply* reply = m_networkManager->post(request, multipart);
    // The multipart has to live as long as the request is being sent and has to
    // be deleted afterwards: the reply takes care of both
    multipart->setParent(reply);
    for (const auto& [key, value] : properties) {
        reply->setProperty(key.c_str(), value);
    }
    m_reqToFunc[reply] = callBack;

    connect(reply, &QNetworkReply::sslErrors, this, &HttpClient::onSslErrors);
}

void HttpClient::onRequestFinished(QNetworkReply* reply) {
    // The manager never deletes its replies, it is up to us
    reply->deleteLater();

    // Take the callback out of the table: the entry is not needed any more, and
    // the table must not keep a key of a reply that is going to be deleted
    auto callBack = m_reqToFunc.extract(reply);

    if (reply->error() != QNetworkReply::NoError) {
        qDebug() << "HTTP request error" << ": " << reply->errorString();
    }
    // The callback gets the reply in any case and checks reply->error() itself,
    // so a failed request does not disappear without a trace
    if (callBack && callBack.mapped())
        callBack.mapped()(reply);
}

void HttpClient::onSslErrors(QList<QSslError> errors) {
    for (const QSslError& error : errors) {
        qDebug() << "SSL error: " << error.errorString();
    }
}
