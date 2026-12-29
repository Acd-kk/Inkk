#include "chat.h"
#include "integrations/vault.h"

#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSettings>
#include <utility>

namespace inkk {
namespace {
QString geminiModel(const QString &value)
{
    auto model=value.trimmed();
    if (model.startsWith("models/")) model.remove(0,7);
    return model;
}
} // namespace

QUrl ChatConfig::url() const
{
    QUrl url(endpoint.trimmed(),QUrl::StrictMode);
    auto path = url.path();
    while (path.endsWith('/')) path.chop(1);
    if (provider==Provider::Ollama) {
        if (!path.endsWith("/api/chat")) path += path.endsWith("/api") ? "/chat" : "/api/chat";
    } else if (provider==Provider::Anthropic) {
        if (path.isEmpty()) path="/v1";
        if (!path.endsWith("/messages")) path+="/messages";
    } else if (provider==Provider::Gemini) {
        if (path.isEmpty()) path="/v1beta";
        if (!path.endsWith("/models")) path+="/models";
        path+="/"+geminiModel(model)+":streamGenerateContent";
        url.setQuery("alt=sse");
    } else if (!path.endsWith("/chat/completions")) {
        if (path.isEmpty()) path = "/v1";
        path += "/chat/completions";
    }
    url.setPath(path);
    return url;
}

QString ChatConfig::validate() const
{
    const auto dest = url();
    const QUrl base(endpoint.trimmed(),QUrl::StrictMode);
    const auto local = dest.host()=="localhost" || QHostAddress(dest.host()).isLoopback();
    if (!base.isValid() || !dest.isValid() || dest.host().isEmpty() || !dest.userInfo().isEmpty() ||
        base.hasFragment() || base.hasQuery() || (dest.scheme()!="https" && !(local && dest.scheme()=="http")))
        return QObject::tr("请使用 HTTPS 地址。仅本机服务可使用 HTTP。地址不能含账号、参数或片段。");
    if (model.trimmed().isEmpty()) return QObject::tr("请输入模型名称");
    static const QRegularExpression id(R"(^[a-zA-Z0-9][a-zA-Z0-9._-]{0,159}$)");
    if (provider==Provider::Gemini && !id.match(geminiModel(model)).hasMatch())
        return QObject::tr("请填写 Gemini 模型 ID，不要填写网址或参数。");
    if (token.contains('\r') || token.contains('\n')) return QObject::tr("密钥中不能包含换行符");
    return {};
}

QString ChatConfig::account() const
{
    return QString::number(int(provider))+"/"+url().toString(QUrl::FullyEncoded);
}

QByteArray ChatConfig::request(const QJsonArray &messages) const
{
    if (provider==Provider::Gemini || provider==Provider::Anthropic) {
        const bool gemini=provider==Provider::Gemini;
        QStringList instructions;
        QJsonArray turns;
        for (const auto &entry : messages) {
            const auto obj=entry.toObject();
            auto role=obj.value("role").toString();
            const auto text=obj.value("content").toString();
            if (role=="system") instructions.append(text);
            else if (gemini) {
                if (role=="assistant") role="model";
                turns.append(QJsonObject{{"role",role},{"parts",QJsonArray{QJsonObject{{"text",text}}}}});
            } else turns.append(obj);
        }
        const auto system=instructions.join("\n\n");
        QJsonObject body;
        if (gemini) {
            body.insert("contents",turns);
            if (!system.isEmpty()) body.insert("systemInstruction",
                QJsonObject{{"parts",QJsonArray{QJsonObject{{"text",system}}}}});
        } else {
            body={{"model",model.trimmed()},{"messages",turns},{"stream",true},{"max_tokens",4096}};
            if (!system.isEmpty()) body.insert("system",system);
        }
        return QJsonDocument(body).toJson(QJsonDocument::Compact);
    }
    return QJsonDocument(QJsonObject{{"model",model.trimmed()},{"messages",messages},{"stream",true}})
        .toJson(QJsonDocument::Compact);
}

ChatConfig ChatConfig::load(bool credentials)
{
    QSettings settings;
    ChatConfig config;
    const int fallback=settings.value("chat/ollama",false).toBool()?int(Provider::Ollama):0;
    const int id=settings.value("chat/provider",fallback).toInt();
    if (id>=0 && id<=int(Provider::Gemini)) config.provider=Provider(id);
    config.endpoint = settings.value("chat/server").toString();
    config.model = settings.value("chat/model").toString();
    if (credentials && !config.endpoint.isEmpty())
        config.token=vault::read("chat",config.account(),settings.value("chat/remember").toBool());
    return config;
}

void StreamDecoder::feed(const QByteArray &chunk,bool final)
{
    if (complete || !error.isEmpty()) return;
    pending.append(chunk);
    if (final) pending.append('\n');
    qsizetype consumed = 0;
    while (!complete) {
        const auto newline = pending.indexOf('\n',scanned);
        if (newline<0) {
            scanned=pending.size();
            break;
        }
        auto line = pending.mid(consumed,newline-consumed).trimmed();
        consumed = scanned = newline+1;
        if (line.startsWith("\xef\xbb\xbf")) line.remove(0,3);
        if (line.isEmpty() || line.startsWith(':') || line.startsWith("event:") ||
            line.startsWith("id:") || line.startsWith("retry:")) continue;
        if (line.startsWith("data:")) line = line.mid(5).trimmed();
        if (line.isEmpty()) continue;
        if (record.isEmpty() && line=="[DONE]") {complete=true;break;}
        // Some servers send indented JSON instead of NDJSON, or split one
        // SSE event across several data fields. A quoted brace is ordinary text.
        bool quoted=false,escape=false;
        for (const auto c : std::as_const(line)) {
            if (escape) {escape=false;continue;}
            if (quoted && c=='\\') escape=true;
            else if (c=='"') quoted=!quoted;
            else if (!quoted && (c=='{' || c=='[')) ++depth;
            else if (!quoted && (c=='}' || c==']')) --depth;
        }
        if (!record.isEmpty()) record.append('\n');
        record.append(line);
        if (depth>0 && !quoted) continue;
        const auto doc = QJsonDocument::fromJson(record);
        record.clear();
        if (!doc.isObject()) {
            error = QObject::tr("返回内容不是可识别的聊天数据。请检查接口地址。");
            break;
        }
        const auto obj = doc.object();
        const auto type=obj.value("type").toString();
        if (obj.contains("error") || type=="error" ||
            obj.value("promptFeedback").toObject().contains("blockReason")) {
            error = QObject::tr("模型服务返回错误，请检查模型名称、密钥或服务状态。");
            break;
        }
        const auto incomplete=[] {
            return QObject::tr("输出不完整，未创建改稿。请缩小范围后重试。");
        };
        if (obj.contains("candidates")) {
            const auto choices=obj.value("candidates").toArray();
            if (choices.isEmpty()) continue;
            const auto candidate=choices.first().toObject();
            const auto parts=candidate.value("content").toObject().value("parts").toArray();
            for (const auto &part : parts) {
                const auto data=part.toObject();
                if (!data.value("thought").toBool()) text+=data.value("text").toString();
            }
            const auto reason=candidate.value("finishReason").toString();
            if (reason=="STOP") complete=true;
            else if (!reason.isEmpty() && reason!="FINISH_REASON_UNSPECIFIED") error=incomplete();
        } else if (type=="content_block_start") {
            const auto block=obj.value("content_block").toObject();
            if (block.value("type").toString()=="text") text+=block.value("text").toString();
        } else if (type=="content_block_delta") {
            const auto delta=obj.value("delta").toObject();
            if (delta.value("type").toString()=="text_delta") text+=delta.value("text").toString();
        } else if (type=="message_delta" || type=="message") {
            const auto meta=type=="message"?obj:obj.value("delta").toObject();
            const auto reason=meta.value("stop_reason").toString();
            if (!reason.isEmpty() && reason!="end_turn" && reason!="stop_sequence") error=incomplete();
            if (type=="message") {
                const auto blocks=obj.value("content").toArray();
                for (const auto &block : blocks) if (block.toObject().value("type").toString()=="text")
                    text+=block.toObject().value("text").toString();
                complete=true;
            }
        } else if (type=="message_stop") complete=true;
        else if (type=="message_start") continue;
        else if (obj.contains("choices")) {
            const auto choices = obj.value("choices").toArray();
            if (choices.isEmpty()) continue;
            const auto item = choices.first().toObject();
            const auto key = item.contains("delta") ? "delta" : "message";
            text += item.value(key).toObject().value("content").toString();
            const auto reason = item.value("finish_reason").toString();
            if (!reason.isEmpty() && reason!="stop") error=incomplete();
            else if (reason=="stop" || item.contains("message")) complete=true;
        } else if (obj.contains("message") || obj.contains("response") || obj.contains("done")) {
            text += obj.value("message").toObject().value("content").toString(obj.value("response").toString());
            complete = obj.value("done").toBool();
            if (obj.value("done_reason").toString()=="length") error=QObject::tr("模型的输出长度不足。");
        }
        if (!error.isEmpty()) break;
    }
    pending.remove(0,consumed);
    scanned-=consumed;
    if (complete && error.isEmpty() && (!text.isValidUtf16() || text.contains(QChar::Null)))
        error=QObject::tr("返回内容不是可识别的聊天数据。请检查接口地址。");
    if (final && error.isEmpty() && !complete) error = QObject::tr("连接提前结束，未应用任何修改。");
    if (complete && text.trimmed().isEmpty() && error.isEmpty()) error = QObject::tr("模型没有返回文字。");
}

QNetworkRequest ChatConfig::networkRequest() const
{
    QNetworkRequest request(url());
    request.setTransferTimeout(120000);
    request.setHeader(QNetworkRequest::ContentTypeHeader,"application/json");
    request.setRawHeader("Accept","text/event-stream, application/x-ndjson, application/json");
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,QNetworkRequest::Manual);
    if (provider==Provider::Anthropic) {
        request.setRawHeader("anthropic-version","2026-10-21");
        if (!token.isEmpty()) request.setRawHeader("x-api-key",token.toUtf8());
    } else if (provider==Provider::Gemini) {
        if (!token.isEmpty()) request.setRawHeader("x-goog-api-key",token.toUtf8());
    } else if (!token.isEmpty()) request.setRawHeader("Authorization","Bearer "+token.toUtf8());
    return request;
}

ChatClient::ChatClient(QObject *parent) : QObject(parent)
{
    // Avoid laying out and repainting a long paragraph for every token.
    update.setInterval(32);
    update.setSingleShot(true);
    connect(&update,&QTimer::timeout,this,&ChatClient::flush);
}

ChatClient::~ChatClient()
{
    stop();
}

void ChatClient::send(const ChatConfig &config,const QJsonArray &messages)
{
    if (busy()) return;
    const auto err = config.validate();
    if (!err.isEmpty()) { emit finished({},err);return; }
    decoder = {};
    received = 0;
    delivered = 0;
    reply = manager.post(config.networkRequest(),config.request(messages));
    auto *job = reply.data();
    connect(job,&QIODevice::readyRead,this,[this,job] {
        if (reply == job) receive(false);
    });
    connect(job,&QNetworkReply::finished,this,[this,job] {
        job->deleteLater();
        if (reply!=job) return;
        receive(true);
    });
}

void ChatClient::receive(bool final)
{
    auto *job=reply.data();
    if (!job) return;
    const auto status=job->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const auto bytes = job->isOpen() ? job->readAll() : QByteArray{};
    received += bytes.size();
    if (status && (status<200 || status>=300))
        decoder.error=tr("请求未成功，服务返回 HTTP %1。").arg(status);
    else if (job->error()!=QNetworkReply::NoError)
        decoder.error=tr("无法连接模型服务，请检查网络、证书和地址。");
    else if (received > 8*1024*1024)
        decoder.error = tr("模型返回内容过长，已停止接收。");
    else decoder.feed(bytes,final);
    if (!final && !decoder.complete && decoder.error.isEmpty()) {
        if (delivered<decoder.text.size() && !update.isActive()) update.start();
        return;
    }
    // A terminal marker is sufficient, even when the SSE transport stays open.
    // A receiver may cancel or start a different job from the final fragment.
    QPointer<ChatClient> guard(this);
    flush();
    if (!guard || reply!=job) return;
    const auto text=decoder.text,error=decoder.error;
    stop();
    emit finished(text,error);
}

void ChatClient::flush()
{
    if (!reply || !decoder.error.isEmpty() || delivered>=decoder.text.size()) return;
    const auto offset=delivered;
    delivered=decoder.text.size();
    emit fragment(decoder.text.mid(offset));
}

void ChatClient::stop()
{
    update.stop();
    auto *job = reply.data();
    reply = nullptr;
    if (job) {
        disconnect(job,nullptr,this,nullptr);
        if (job->isRunning()) job->abort();
        job->deleteLater();
    }
    decoder = {};
}

void ChatClient::cancel()
{
    if (!reply) return;
    stop();
    emit finished({},tr("已停止，原文保持不变。"));
}

} // namespace inkk
