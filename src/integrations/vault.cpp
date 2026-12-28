#ifdef INKK_LIBSECRET
// GLib headers use "signals" as a field name. Include them before Qt's macros.
#include <libsecret/secret.h>
#endif
#include "vault.h"
#include <QCoreApplication>
#include <QVariant>
#include <QCryptographicHash>
#include <QHash>
#include <QDir>
#include <QScopeGuard>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#include <wincred.h>
#elif defined(Q_OS_MACOS)
#include <CoreFoundation/CFData.h>
#include <CoreFoundation/CFString.h>
#include <Security/SecItem.h>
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
#ifdef Q_OS_WIN
QString lookup(const QString &id)
{
    PCREDENTIALW raw = nullptr;
    const auto name = id.toStdWString();
    if (!CredReadW(name.c_str(),CRED_TYPE_GENERIC,0,&raw)) return {};
    auto result = QString::fromUtf8(reinterpret_cast<const char *>(raw->CredentialBlob),raw->CredentialBlobSize);
    CredFree(raw);
    return result;
}

bool store(const QString &id,const QString &value)
{
    auto name = id.toStdWString();
    if (!value.isEmpty()) {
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
        return ok;
    }
    return CredDeleteW(name.c_str(),CRED_TYPE_GENERIC,0) || GetLastError()==ERROR_NOT_FOUND;
}
#elif defined(Q_OS_MACOS)
CFMutableDictionaryRef keychainQuery(const QString &id)
{
    auto query=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(query,kSecClass,kSecClassGenericPassword);
    CFDictionarySetValue(query,kSecAttrService,CFSTR("org.inkk.Inkk"));
    const auto account=id.toCFString();
    CFDictionarySetValue(query,kSecAttrAccount,account);
    CFRelease(account);
    return query;
}

QString lookup(const QString &id)
{
    const auto query=keychainQuery(id);
    const auto cleanup=qScopeGuard([query]{ CFRelease(query); });
    CFDictionarySetValue(query,kSecReturnData,kCFBooleanTrue);
    CFTypeRef raw=nullptr;
    if (SecItemCopyMatching(query,&raw)!=errSecSuccess || !raw) return {};
    const auto release=qScopeGuard([raw]{ CFRelease(raw); });
    if (CFGetTypeID(raw)!=CFDataGetTypeID()) return {};
    return QString::fromUtf8(QByteArray::fromCFData(static_cast<CFDataRef>(raw)));
}

bool store(const QString &id,const QString &value)
{
    const auto query=keychainQuery(id);
    const auto cleanup=qScopeGuard([query]{ CFRelease(query); });
    if (value.isEmpty()) {
        const auto status=SecItemDelete(query);
        return status==errSecSuccess || status==errSecItemNotFound;
    }
    const auto data=value.toUtf8().toCFData();
    auto changes=CFDictionaryCreateMutable(nullptr,0,&kCFTypeDictionaryKeyCallBacks,&kCFTypeDictionaryValueCallBacks);
    CFDictionarySetValue(changes,kSecValueData,data);
    const auto status=SecItemUpdate(query,changes);
    CFRelease(changes);
    CFDictionarySetValue(query,kSecValueData,data);
    CFRelease(data);
    if (status==errSecItemNotFound) return SecItemAdd(query,nullptr)==errSecSuccess;
    return status==errSecSuccess;
}
#elif defined(INKK_LIBSECRET)
const SecretSchema schema{"org.inkk.Inkk",SECRET_SCHEMA_NONE,{{"id",SECRET_SCHEMA_ATTRIBUTE_STRING}}};

QString lookup(const QString &id)
{
    auto *password=secret_password_lookup_sync(&schema,nullptr,nullptr,"id",qUtf8Printable(id),nullptr);
    if (!password) return {};
    const auto result=QString::fromUtf8(password);
    secret_password_free(password);
    return result;
}

bool store(const QString &id,const QString &value)
{
    if (!value.isEmpty()) {
        if (value.contains(QChar::Null)) return false;
        return secret_password_store_sync(&schema,SECRET_COLLECTION_DEFAULT,"Inkk",qUtf8Printable(value),
                                          nullptr,nullptr,"id",qUtf8Printable(id),nullptr);
    }
    GError *error=nullptr;
    secret_password_clear_sync(&schema,nullptr,&error,"id",qUtf8Printable(id),nullptr);
    if (!error) return true; // Also succeeds when no matching item existed.
    g_error_free(error);
    return false;
}
#else
QString lookup(const QString &) { return {}; }
bool store(const QString &,const QString &) { return false; }
#endif
} // namespace

bool persistent()
{
    if (QCoreApplication::instance() && QCoreApplication::instance()->property("inkkDemo").toBool()) return false;
#if defined(Q_OS_WIN) || defined(Q_OS_MACOS)
    return true;
#elif defined(INKK_LIBSECRET)
    auto *service=secret_service_get_sync(SECRET_SERVICE_NONE,nullptr,nullptr);
    if (!service) return false;
    auto *owner=g_dbus_proxy_get_name_owner(G_DBUS_PROXY(service));
    const bool available=owner!=nullptr;
    g_free(owner);
    g_object_unref(service);
    return available;
#else
    return false;
#endif
}

QString read(const QString &service,const QString &account,bool remembered)
{
    const auto id=key(service,account);
    if (ephemeral.contains(id)) return ephemeral.value(id);
    return remembered && persistent() ? lookup(id) : QString();
}

bool write(const QString &service,const QString &account,const QString &value,bool remember,
           const PreviousKey &previous)
{
    const auto id=key(service,account);
    const bool save=remember && !value.isEmpty();
    // A session-only key must not touch the system keyring. If an earlier
    // key was saved, never report it as removed while the service is offline.
    if ((save || previous.remembered) && !persistent()) return false;
    if (save && !store(id,value)) return false;
    if (!previous.account.isEmpty()) {
        const auto old=key(service,previous.account);
        if (previous.remembered && (!save || old!=id) && !store(old,{})) {
            if (save) store(id,{});
            return false;
        }
        ephemeral.remove(old);
    }
    if (!save && !value.isEmpty()) ephemeral.insert(id,value);
    else ephemeral.remove(id);
    return true;
}
} // namespace inkk::vault
