#pragma once
#include <QString>

class QApplication;

namespace inkk {
bool installLanguage(QApplication &app,const QString &locale);
}
