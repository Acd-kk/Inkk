#include "vault.h"
#include <QCoreApplication>
#include <QVariant>
#include <QCryptographicHash>
#include <QHash>
#include <QDir>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <wincred.h>
#endif

namespace inkk::vault {
namespace {
QHash<QString,QString> ephemeral;
QString key(const QString &service,const QString &account)
{
    const auto root=qEnvironmentVariable("INKK_PROFILE");
    const auto prefix=QDir::isAbsolutePath(root) ? QCryptographicHash::hash(
        QDir::cleanPath(root).toUtf8(),QCryptographicHash::Sha256).toHex()+"/" : QByteArray();
    return "Inkk/"+QString::fromLatin1(prefix)+service+"/"+QString::fromLatin1(
        QCryptographicHash::hash(account.toUtf8(),QCryptographicHash::Sha256).toHex());
}
} // namespace

bool persistent()
{
#ifdef Q_OS_WIN
    return !QCoreApplication::instance() || !QCoreApplication::instance()->property("inkkDemo").toBool();
#else
    return false;
#endif
}

QString read(const QString &service,const QString &account)
{
    const auto id = key(service,account);
    if (ephemeral.contains(id)) return ephemeral.value(id);
    if (!persistent()) return {};
#ifdef Q_OS_WIN
    PCREDENTIALW raw = nullptr;
    const auto name = id.toStdWString();
    if (!CredReadW(name.c_str(),CRED_TYPE_GENERIC,0,&raw)) return {};
    auto result = QString::fromUtf8(reinterpret_cast<const char *>(raw->CredentialBlob),raw->CredentialBlobSize);
    CredFree(raw);
    return result;
#else
    return {};
#endif
}

bool write(const QString &service,const QString &account,const QString &value,bool remember)
{
    const auto id = key(service,account);
    if (!persistent()) {
        if (value.isEmpty()) ephemeral.remove(id);
        else ephemeral.insert(id,value);
        return true;
    }
#ifdef Q_OS_WIN
    auto name = id.toStdWString();
    if (remember && !value.isEmpty()) {
        auto bytes = value.toUtf8();
        if (bytes.size()>CRED_MAX_CREDENTIAL_BLOB_SIZE) return false;
        CREDENTIALW cred{};
        cred.Type = CRED_TYPE_GENERIC;
        cred.TargetName = name.data();
        cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
        cred.CredentialBlobSize = DWORD(bytes.size());
        cred.CredentialBlob = reinterpret_cast<unsigned char *>(bytes.data());
        const bool ok = CredWriteW(&cred,0);
        SecureZeroMemory(bytes.data(),bytes.size());
        if (ok) ephemeral.remove(id);
        return ok;
    }
    if (!CredDeleteW(name.c_str(),CRED_TYPE_GENERIC,0) && GetLastError()!=ERROR_NOT_FOUND)
        return false;
#endif
    if (value.isEmpty()) ephemeral.remove(id);
    else ephemeral.insert(id,value);
    return true;
}
} // namespace inkk::vault
