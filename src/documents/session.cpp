#include "session.h"
#include "guides.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QSettings>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>

namespace inkk {

QString fileIdentity(const QString &path)
{
    if (path.isEmpty()) return {};
    const QFileInfo info(path);
    auto name = info.canonicalFilePath();
    if (name.isEmpty()) name = info.absoluteFilePath();
#ifdef Q_OS_WIN
    name = QDir::fromNativeSeparators(name);
    if (name.startsWith("//?/")) name.remove(0, 4);
    name = name.toCaseFolded();
#endif
    return QDir::cleanPath(name);
}

bool isMarkdown(const QString &path)
{
    static const QStringList extensions{"md", "markdown", "mdx", "mdown", "mkd", "mkdn", "mdwn", "qmd", "rmd"};
    return extensions.contains(QFileInfo(path).suffix().toLower());
}

QString textLanguage(const QString &path)
{
    const auto suffix = QFileInfo(path).suffix().toLower();
    if (suffix == "mjs" || suffix == "cjs") return QStringLiteral("js");
    if (suffix == "mts" || suffix == "cts") return QStringLiteral("ts");
    if (suffix == "htm") return QStringLiteral("html");
    if (suffix == "env" || suffix == "properties") return QStringLiteral("ini");
    static const QSet<QString> languages{
        "c","cpp","cc","cxx","h","hpp","hh","hxx","cs","java","kt","kts","swift","go","rs","dart",
        "js","ts","jsx","tsx","php","qml","py","pyw","rb","lua","hs","pl","r","sql","sh","bash",
        "zsh","fish","ps1","yaml","yml","toml","ini","conf","json","jsonc","json5","xml","html",
        "svg","xhtml","vue","css","scss","less","diff","patch"
    };
    return languages.contains(suffix) ? suffix : QStringLiteral("plaintext");
}

bool Note::markdown() const
{
    return !previewOnly && (guide >= 0 || (path.isEmpty() && display.isEmpty()) || isMarkdown(title()));
}

QString Note::title() const
{
    if (!path.isEmpty()) return QFileInfo(path).fileName();
    if (guide >= 0 && guide < guides().size()) return guides()[guide].title;
    return display.isEmpty() ? QObject::tr("未命名.md") : display;
}

bool Note::dirty() const
{
    return !previewOnly && doc && doc->isModified();
}

QString Note::text() const
{
    if (!doc) return file.text;
    return doc->toRawText().replace(QChar::ParagraphSeparator, '\n');
}

QString Note::directory() const
{
    return path.isEmpty() ? home : QFileInfo(path).absolutePath();
}

QJsonObject Note::snapshot() const
{
    QByteArray breaks;
    for (auto ending : file.breaks)
        breaks.append(char('0' + int(ending)));
    return {
        {"version", 1}, {"path", path}, {"display", title()}, {"home", home},
        {"text", text()}, {"bom", file.bom}, {"ending", int(file.ending)}, {"encoding", int(file.encoding)},
        {"digest", QString::fromLatin1(file.digest.toHex())}, {"baseline", file.baseline},
        {"breaks", QString::fromLatin1(breaks)}, {"position", cursor}, {"anchor", anchor},
        {"scroll", scroll}, {"view", mode}
    };
}

Note Note::restore(const QJsonObject &obj)
{
    Note note;
    note.path = obj.value("path").toString();
    note.display = obj.value("display").toString();
    note.home = obj.value("home").toString();
    note.cursor = obj.value("position").toInt();
    note.anchor = obj.value("anchor").toInt(note.cursor);
    note.scroll = obj.value("scroll").toInt();
    note.mode = qBound(0, obj.value("view").toInt(), 3);
    note.file.text = obj.value("text").toString();
    note.file.bom = obj.value("bom").toBool();
    note.file.encoding = TextEncoding(qBound(0,obj.value("encoding").toInt(),int(TextEncoding::Gb18030)));
    const int lastEnding=int(LineEnding::Paragraph);
    note.file.ending = LineEnding(qBound(0, obj.value("ending").toInt(), lastEnding));
    note.file.digest = QByteArray::fromHex(obj.value("digest").toString().toLatin1());
    note.file.baseline = obj.value("baseline").toString();
    const auto data = obj.value("breaks").toString().toLatin1();
    for (const char c : data)
        if (c >= '0' && c <= '0'+lastEnding) note.file.breaks.append(LineEnding(c - '0'));
    return note;
}

Journal::Journal(QString base)
{
    if (base.isEmpty()) {
        base = QSettings::defaultFormat() == QSettings::IniFormat
            ? QFileInfo(QSettings().fileName()).absolutePath()
            : QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    }
    root = QDir(base).filePath("recovery");
    current = QDir(root).filePath(QUuid::createUuid().toString(QUuid::WithoutBraces));
}

bool Journal::checkpoint(const Note &note)
{
    lastError.clear();
    if (note.draftId.isEmpty() || note.draftId.contains('/') || note.draftId.contains('\\'))
        return false;
    if (!lock) {
        if (!QDir().mkpath(current)) {
            lastError = QObject::tr("无法创建草稿目录");
            return false;
        }
        auto own = std::make_unique<QLockFile>(current + "/active.lock");
        own->setStaleLockTime(0);
        if (!own->tryLock()) {
            lastError = QObject::tr("无法锁定草稿目录");
            return false;
        }
        lock = std::move(own);
    }
    const auto bytes = QJsonDocument(note.snapshot()).toJson(QJsonDocument::Compact);
    QSaveFile output(current + "/" + note.draftId + ".json");
    if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.commit()) {
        lastError = output.errorString();
        return false;
    }
    return true;
}

QList<Recovery> Journal::available() const
{
    QList<Recovery> items;
    const auto dirs = QDir(root).entryInfoList(QDir::NoDotAndDotDot | QDir::Dirs | QDir::NoSymLinks);
    for (const auto &dir : dirs) {
        if (dir.absoluteFilePath() == current || QUuid(dir.fileName()).isNull()) continue;
        QLockFile other(dir.absoluteFilePath() + "/active.lock");
        other.setStaleLockTime(0);
        if (!other.tryLock()) continue;
        auto files = QDir(dir.absoluteFilePath()).entryInfoList({"*.json"}, QDir::Files | QDir::NoSymLinks);
        for (const auto &entry : files) {
            QFile source(entry.absoluteFilePath());
            if (entry.size() > 128 * 1024 * 1024 || !source.open(QIODevice::ReadOnly)) continue;
            const auto object = QJsonDocument::fromJson(source.readAll()).object();
            if (object.value("version").toInt() != 1 || !object.value("text").isString()) continue;
            items.append({entry.absoluteFilePath(), Note::restore(object), entry.lastModified()});
        }
    }
    std::sort(items.begin(), items.end(), [](const auto &a, const auto &b){ return a.modified > b.modified; });
    return items;
}

void Journal::forget(const QString &id)
{
    if (!id.isEmpty() && !id.contains('/') && !id.contains('\\'))
        QFile::remove(QDir(current).filePath(id + ".json"));
}

bool Journal::discard(const Recovery &item)
{
    const QFileInfo info(item.path);
    if (info.absoluteDir().absolutePath() == current || info.suffix() != "json" || info.isSymLink()
        || info.lastModified() != item.modified || QUuid(info.absoluteDir().dirName()).isNull())
        return false;
    auto parent = info.absoluteDir();
    if (!parent.cdUp() || parent.canonicalPath() != QDir(root).canonicalPath()) return false;
    if (!QFile::remove(item.path)) return false;
    QDir().rmdir(info.absolutePath()); // succeeds only if this session folder is empty
    return true;
}

void Journal::finish()
{
    lock.reset();
    QDir().rmdir(current);
}
} // namespace inkk
