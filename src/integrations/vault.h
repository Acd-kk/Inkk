#pragma once
#include <QString>

namespace inkk::vault {
// No fallback to plaintext preferences. Non-Windows builds use memory only.
bool persistent();
QString read(const QString &service,const QString &account);
bool write(const QString &service,const QString &account,const QString &value,bool remember);
} // namespace inkk::vault
