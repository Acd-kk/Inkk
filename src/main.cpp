#include "app/mainwindow.h"
#include "ui/appearance.h"
#include "export/export.h"
#include "app/language.h"
#include <QFileInfo>
#include <QDir>
#include <QTemporaryDir>
#include <optional>
#include <cstdio>

#include <QApplication>
#include <QAction>

int main(int argc, char *argv[])
{
    QApplication app(argc, argv);
    app.setOrganizationName("Inkk");
    app.setApplicationName("Inkk");
    app.setApplicationVersion(INKK_VERSION);
    auto args=app.arguments().mid(1);
    QString language;
    if (args.size()>=2 && args.first()=="--lang") {
        language=args[1];
        args.remove(0,2);
    }
    std::optional<QTemporaryDir> isolated;
    if (args.removeAll("--demo")>0 || (args.size()==1 && args.first()=="--preview")) {
        isolated.emplace(QDir::tempPath()+"/Inkk-demo-XXXXXX");
        if (!isolated->isValid()) return 6;
        qputenv("INKK_PROFILE",isolated->path().toUtf8());
        app.setProperty("inkkDemo",true);
    }
    // An explicit, isolated settings root is useful for portable installs and QA.
    const auto profile=isolated ? isolated->path() : qEnvironmentVariable("INKK_PROFILE");
    if (QDir::isAbsolutePath(profile)) {
        QSettings::setDefaultFormat(QSettings::IniFormat);
        QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,profile);
        QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,profile);
    }
    app.setWindowIcon(inkk::icon(inkk::Glyph::Logo, Qt::white, 64));
    inkk::installInterfaceStyle();
    const QSettings settings;
    app.setFont(inkk::interfaceFont(settings.value("uiFont").toString(),
                                  qBound(12,settings.value("uiSize",14).toInt(),18)));
    if (language.isEmpty()) language=settings.value("language","zh_CN").toString();
    inkk::installLanguage(app,language);
    if (args.value(0) == "--export") {
        const bool overwrite = args.removeAll("--overwrite") > 0;
        if (args.size() != 3) return 2;
        const auto input = args.at(1), output = args.at(2);
        if (inkk::fileIdentity(input) == inkk::fileIdentity(output) ||
            (!overwrite && QFileInfo::exists(output))) return 3;
        inkk::TextFile file;
        QString error;
        if (!inkk::readFile(input,file,error)) {
            fprintf(stderr,"%s\n",qPrintable(error));
            return 4;
        }
        inkk::WritingStyle style;
        style.colors = inkk::themeFor(false);
        inkk::ExportSettings exportSettings;
        if (!inkk::isMarkdown(input)) exportSettings.fileLanguage = inkk::textLanguage(input);
        const auto result = inkk::exportFile(output,file.text,QFileInfo(input).absolutePath(),style,exportSettings);
        if (!result.ok()) fprintf(stderr,"%s\n",qPrintable(result.error));
        for (const auto &warning : result.warnings) fprintf(stderr,"%s\n",qPrintable(warning));
        return result.ok() ? 0 : 5;
    }
    inkk::MainWindow window;
    bool reading = settings.value("readExternal", false).toBool();
    if (args.removeAll("--edit")) reading = false;
    const bool preview = args.removeAll("--preview")>0;
    if (preview) reading=true;
    if (args.removeAll("--new")) {
        if (app.property("inkkDemo").toBool() || !settings.value("emptyStart",true).toBool())
            window.findChild<QAction *>("action.new")->trigger();
    } else if (args.isEmpty()) {
        window.resumeSession();
        if (preview) window.findChild<QAction *>("action.preview")->trigger();
    }
    else for (const auto &path : args) window.openPath(path, reading);
    window.show();
    return app.exec();
}
