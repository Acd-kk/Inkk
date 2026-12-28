#pragma once
#include <QDateTime>
#include <QNetworkRequest>

namespace inkk {
enum class StorageVendor { S3, R2, Oss };

struct ImageHost {
    StorageVendor vendor = StorageVendor::S3;
    QString endpoint, bucket, region, key, secret, prefix, publicRoot;
    bool virtualHost = false;
    QString validate() const;
    QString account() const;
    static ImageHost load();
};

struct Upload {
    QNetworkRequest request;
    QString address;
    QString error;
};

Upload prepareUpload(const ImageHost &config,const QByteArray &bytes,const QByteArray &mime,
                     const QString &fileName,const QDateTime &utc);
QString uploadCachePath(const QString &url);
} // namespace inkk
