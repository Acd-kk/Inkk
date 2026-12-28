#include "language.h"
#include <QApplication>
#include <QLibraryInfo>
#include <QTranslator>

static void initLanguages()
{
    Q_INIT_RESOURCE(inkk_lang);
}

namespace inkk {
bool installLanguage(QApplication &app,const QString &locale)
{
    initLanguages();
    const QStringList supported{"zh_CN","zh_TW","en","ja","ko"};
    if (!supported.contains(locale)) return false;
    auto *base=new QTranslator(&app);
    if (base->load("qtbase_"+locale,QLibraryInfo::path(QLibraryInfo::TranslationsPath)))
        app.installTranslator(base);
    if (locale=="zh_CN") return true;
    auto *ui=new QTranslator(&app);
    return ui->load(":/i18n/inkk_"+locale+".qm") && app.installTranslator(ui);
}
} // namespace inkk
