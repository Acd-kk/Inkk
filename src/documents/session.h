#pragma once

#include "documentio.h"
#include <QDateTime>
#include <QJsonObject>
#include <QLockFile>
#include <QTextDocument>
#include <memory>

namespace inkk {

struct Note
{
    TextFile file;
    QString path;
    QString display;
    QString home;
    QTextDocument *doc = nullptr;
    int guide = -1;
    int cursor = 0;
    int anchor = 0;
    int scroll = 0;
    int horizontalScroll = 0;
    int previewScroll = 0;
    int previewAnchor = 0;
    int previewCursor = 0;
    int mode = 0;
    int editMode = 0;
    bool conflict = false;
    QString draftId;
    int lastDraftRevision = -1;
    bool automaticSaveFailed = false;
    bool previewOnly = false;
    int filePage = 0;
    qint64 fileBytes = 0;
    qint64 fileModified = 0;

    QString title() const;
    QString text() const;
    QString directory() const;
    bool markdown() const;
    bool dirty() const;
    QJsonObject snapshot() const;
    static Note restore(const QJsonObject &object);
};

QString fileIdentity(const QString &path);
// Compare paths already normalized by the workspace index without a disk
// lookup per node. Unix volumes may contain both Note.md and note.md.
#ifdef Q_OS_WIN
inline constexpr auto pathCase=Qt::CaseInsensitive;
#else
inline constexpr auto pathCase=Qt::CaseSensitive;
#endif
bool isMarkdown(const QString &path);
QString textLanguage(const QString &path);

struct Recovery {
    QString path;
    Note note;
    QDateTime modified;
};

class Journal
{
public:
    explicit Journal(QString base = {});
    QList<Recovery> available() const;
    bool checkpoint(const Note &note);
    void forget(const QString &id);
    bool discard(const Recovery &recovery);
    void finish();
    QString error() const { return lastError; }

private:
    QString root;
    QString current;
    QString lastError;
    std::unique_ptr<QLockFile> lock;
};

} // namespace inkk
