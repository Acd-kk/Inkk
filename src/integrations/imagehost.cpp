#include "imagehost.h"
#include "vault.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QMessageAuthenticationCode>
#include <QRegularExpression>
#include <QSettings>
#include <QStandardPaths>

namespace inkk {
namespace {
QByteArray sha(const QByteArray &text)
{
    return QCryptographicHash::hash(text,QCryptographicHash::Sha256).toHex();
}
QByteArray sign(const QByteArray &key,const QByteArray &text)
{
    return QMessageAuthenticationCode::hash(text,key,QCryptographicHash::Sha256);
}
bool safe(const QUrl &url)
{
    return url.scheme()=="https" && !url.host().isEmpty() && url.userInfo().isEmpty() &&
           !url.hasQuery() && !url.hasFragment() && url.isValid();
}
} // namespace

QString ImageHost::account() const
{
    return QString::number(int(vendor))+"\n"+endpoint+"\n"+bucket+"\n"+key;
}

ImageHost ImageHost::load()
{
    ImageHost c;
    QSettings s;
    c.vendor = StorageVendor(qBound(0,s.value("uploads/vendor").toInt(),2));
    c.endpoint = s.value("uploads/endpoint").toString();
    c.bucket = s.value("uploads/bucket").toString();
    c.region = s.value("uploads/region").toString();
    c.key = s.value("uploads/key").toString();
    c.publicRoot = s.value("uploads/public").toString();
    c.prefix = s.value("uploads/prefix","inkk").toString();
    c.virtualHost = s.value("uploads/virtual").toBool();
    if (!c.key.isEmpty()) c.secret=vault::read("uploads",c.account(),s.value("uploads/remember").toBool());
    return c;
}

QString ImageHost::validate() const
{
    const QUrl end(endpoint,QUrl::StrictMode),root(publicRoot,QUrl::StrictMode);
    if (!safe(end) || (!end.path().isEmpty() && end.path()!="/") || !safe(root))
        return QObject::tr("请填写 HTTPS 服务地址和图片访问域名。服务地址不包含桶名或路径。");
    static const QRegularExpression bucketPattern("^[a-z0-9][a-z0-9.-]{1,61}[a-z0-9]$");
    if (!bucketPattern.match(bucket).hasMatch() || bucket.contains("..")) return QObject::tr("请检查存储桶名称。");
    static const QRegularExpression part("^[a-zA-Z0-9_-]+$");
    if (!part.match(region).hasMatch()) return QObject::tr("请填写正确的区域名称。");
    if (!part.match(key).hasMatch() || secret.isEmpty()) return QObject::tr("请填写访问密钥 ID 和密钥。");
    static const QRegularExpression path("^[a-zA-Z0-9_/-]*$");
    if (!path.match(prefix).hasMatch() || prefix.contains("//") || prefix.startsWith('/'))
        return QObject::tr("前缀可使用英文字母、数字、下划线、短横线和路径分隔符。");
    return {};
}

Upload prepareUpload(const ImageHost &c,const QByteArray &bytes,const QByteArray &mime,
                     const QString &fileName,const QDateTime &time)
{
    Upload out;
    out.error=c.validate();
    if (!out.error.isEmpty()) return out;
    static const QRegularExpression namePattern("^[a-zA-Z0-9_-]+[.](png|jpg|jpeg|webp|gif)$");
    if (bytes.isEmpty() || !time.isValid() || !namePattern.match(fileName).hasMatch() ||
        !(mime=="image/png" || mime=="image/jpeg" || mime=="image/webp" || mime=="image/gif")) {
        out.error=QObject::tr("图片格式或名称不符合要求。");
        return out;
    }
    const bool oss = c.vendor==StorageVendor::Oss;
    const bool hostStyle = oss || (c.vendor==StorageVendor::S3 && c.virtualHost);
    auto url=QUrl(c.endpoint);
    if (hostStyle) url.setHost(c.bucket+"."+url.host());
    auto prefix = c.prefix;
    if (!prefix.isEmpty() && !prefix.endsWith('/')) prefix+="/";
    const auto object=prefix+fileName;
    url.setPath("/"+(hostStyle?QString():c.bucket+"/")+object);
    const auto bucketPath=("/"+c.bucket+"/"+object).toUtf8();
    const auto timestamp=time.toUTC().toString("yyyyMMdd'T'HHmmss'Z'").toLatin1();
    const auto date=timestamp.left(8);
    const auto region=c.vendor==StorageVendor::R2?QByteArray("auto"):c.region.toUtf8();
    const auto algorithm=QByteArray(oss?"OSS4-HMAC-SHA256":"AWS4-HMAC-SHA256");
    const auto service=QByteArray(oss?"oss":"s3");
    const auto end=QByteArray(oss?"aliyun_v4_request":"aws4_request");
    const auto scope=date+"/"+region+"/"+service+"/"+end;
    const auto payload=oss?QByteArray("UNSIGNED-PAYLOAD"):sha(bytes);
    const auto name=QByteArray(oss?"x-oss-":"x-amz-");
    const auto host=url.authority(QUrl::FullyEncoded).toUtf8();
    const auto headers="content-type:"+mime+"\n"+(oss ? QByteArray() : "host:"+host+"\n")+
        name+"content-sha256:"+payload+"\n"+name+"date:"+timestamp+"\n";
    const auto signedNames=oss ? QByteArray() : QByteArray("content-type;host;x-amz-content-sha256;x-amz-date");
    const auto path=oss?bucketPath:url.path(QUrl::FullyEncoded).toUtf8();
    const auto canonical="PUT\n"+path+"\n\n"+headers+"\n"+signedNames+"\n"+payload;
    const auto toSign=algorithm+"\n"+timestamp+"\n"+scope+"\n"+sha(canonical);
    const auto dateKey=sign((oss ? "aliyun_v4" : "AWS4")+c.secret.toUtf8(),date);
    const auto scopeKey=sign(sign(sign(dateKey,region),service),end);
    const auto signature=sign(scopeKey,toSign).toHex();
    const auto auth=algorithm+" Credential="+c.key.toUtf8()+"/"+scope+
        (oss ? QByteArray() : ", SignedHeaders="+signedNames)+", Signature="+signature;
    auto &request=out.request;
    request.setUrl(url);
    request.setTransferTimeout(60000);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,QNetworkRequest::ManualRedirectPolicy);
    request.setRawHeader("Content-Type",mime);
    request.setRawHeader("Host",host);
    request.setRawHeader(name+"date",timestamp);
    request.setRawHeader(name+"content-sha256",payload);
    request.setRawHeader("Authorization",auth);
    auto address=QUrl(c.publicRoot);
    auto root=address.path();
    if (!root.endsWith('/')) root+="/";
    address.setPath(root+object);
    out.address=address.toString(QUrl::FullyEncoded);
    return out;
}

QString uploadCachePath(const QString &url)
{
    const QUrl address(url);
    if (!safe(address)) return {};
    const auto ext=QFileInfo(address.path()).suffix().toLower();
    if (!QStringList{"png","jpg","jpeg","webp","gif"}.contains(ext)) return {};
    const auto profile=qEnvironmentVariable("INKK_PROFILE");
    const auto cache=QDir::isAbsolutePath(profile) ? QDir(profile).filePath("cache") :
        QStandardPaths::writableLocation(QStandardPaths::CacheLocation);
    if (cache.isEmpty()) return {};
    return QDir(cache).filePath("uploads/"+QString::fromLatin1(sha(url.toUtf8()))+"."+ext);
}
} // namespace inkk
