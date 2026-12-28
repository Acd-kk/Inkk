#pragma once

#include <QJsonArray>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QUrl>

namespace inkk {

enum class Provider { Compatible, Ollama, Anthropic, Gemini };

struct ChatConfig {
    Provider provider = Provider::Compatible;
    QString endpoint;
    QString model;
    QString token;
    QUrl url() const;
    QString validate() const;
    QNetworkRequest networkRequest() const;
    QByteArray request(const QJsonArray &messages) const;
    QString account() const;
    static ChatConfig load();
};

struct StreamDecoder {
    QByteArray pending;
    QString text;
    QString error;
    bool complete = false;
    void feed(const QByteArray &chunk,bool final = false);
};

class ChatClient : public QObject
{
    Q_OBJECT
public:
    explicit ChatClient(QObject *parent = nullptr);
    void send(const ChatConfig &config,const QJsonArray &messages);
    void cancel();
    bool busy() const { return !reply.isNull(); }
signals:
    void fragment(const QString &content);
    void finished(const QString &content,const QString &error);
private:
    void receive(bool final);
    QNetworkAccessManager manager;
    QPointer<QNetworkReply> reply;
    StreamDecoder decoder;
    qint64 received = 0;
};

} // namespace inkk
