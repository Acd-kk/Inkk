#pragma once
#include <QString>

namespace inkk::vault {
// Never store secrets in preferences. Demo sessions and desktops without
// a credential store can still use a key for the lifetime of the process.
bool persistent();
QString read(const QString &service,const QString &account,bool remembered);
struct PreviousKey {
    QString account;
    bool remembered = false;
};
bool write(const QString &service,const QString &account,const QString &value,bool remember,
           const PreviousKey &previous = {});
} // namespace inkk::vault
