#include "fileopenevents.h"
#include "mainwindow.h"

#include <QApplication>
#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QDir>
#include <QFileInfo>
#include <QFileOpenEvent>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocalServer>
#include <QLocalSocket>
#include <QLockFile>
#include <QPointer>
#include <QSettings>
#include <QStandardPaths>
#include <utility>

namespace inkk {
namespace {
constexpr int MaxRequest=256*1024;
constexpr int MaxFiles=512;
constexpr int ReplyTimeout=700;

struct Endpoint {
    QString name,directory;
};

Endpoint endpoint()
{
    auto app=QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
    auto settings=QSettings().fileName();
#ifdef Q_OS_WIN
    auto folder=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    app=app.toCaseFolded();
    settings=settings.toCaseFolded();
#else
    auto folder=QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
#endif
    if (app.isEmpty() || settings.isEmpty() || folder.isEmpty()) return {};
    const auto scope=app.toUtf8()+'\0'+settings.toUtf8()+'\0'+folder.toUtf8();
    auto name="inkk-docs-v1-"+QString::fromLatin1(QCryptographicHash::hash(scope,QCryptographicHash::Sha256)
                                               .toHex().left(32));
#ifndef Q_OS_WIN
    name=QDir(folder).filePath(name);
#endif
    return {name,folder};
}

bool localDocument(const QString &path)
{
    if (path.contains(QChar::Null) || path.startsWith("//")) return false;
#ifdef Q_OS_WIN
    if (path.size()<4 || path[1]!=':' || path[2]!='/' || path.contains('\\')) return false;
#else
    if (!path.startsWith('/')) return false;
#endif
    const QFileInfo info(path);
    return info.isFile() && info.isReadable();
}
}

struct FileOpenEvents::Receiver {
    explicit Receiver(const Endpoint &address)
        : lock(QDir(address.directory).filePath(QFileInfo(address.name).fileName()+".lock")) {}
    QLockFile lock;
    QLocalServer server;
    QPointer<MainWindow> window;
    bool closing=false;
    bool delivering=false;
};

FileOpenEvents::FileOpenEvents()
{
    dispatch.setSingleShot(true);
    qApp->installEventFilter(this);
}

FileOpenEvents::~FileOpenEvents()=default;

bool FileOpenEvents::listenForDocuments()
{
    if (receiver) return true;
    const auto address=endpoint();
    if (address.name.isEmpty() || !QDir().mkpath(address.directory)) return false;
    auto inbox=std::make_unique<Receiver>(address);
    // On Windows several servers can listen on the same named pipe. Own
    // the endpoint for its lifetime and recover stale Unix sockets only
    // while holding that same lock.
    inbox->lock.setStaleLockTime(0);
    if (!inbox->lock.tryLock()) return false;
    auto &server=inbox->server;
    server.setSocketOptions(QLocalServer::UserAccessOption);
#ifndef Q_OS_WIN
    QLocalServer::removeServer(address.name);
#endif
    if (!server.listen(address.name)) return false;
    connect(&server,&QLocalServer::newConnection,this,[this]{
        while (auto *socket=receiver->server.nextPendingConnection()) {
            if (receiver->closing) {
                socket->abort();
                socket->deleteLater();
                continue;
            }
            socket->setReadBufferSize(MaxRequest+1);
            connect(socket,&QLocalSocket::disconnected,socket,&QObject::deleteLater);
            QTimer::singleShot(2500,socket,&QLocalSocket::abort);
            // The sender falls back to a separate window after a timeout.
            // Never enqueue a late batch after a slow filesystem check.
            const QDeadlineTimer limit(ReplyTimeout-100,Qt::PreciseTimer);
            connect(socket,&QLocalSocket::readyRead,this,[this,socket,limit] {
                if (receiver->closing || limit.hasExpired() ||
                    socket->state()!=QLocalSocket::ConnectedState) {socket->abort();return;}
                if (!socket->canReadLine()) {
                    if (socket->bytesAvailable()>MaxRequest) socket->abort();
                    return;
                }
                const auto line=socket->readLine();
                if (line.size()>MaxRequest) {socket->abort();return;}
                const auto files=QJsonDocument::fromJson(line).array();
                if (files.isEmpty() || files.size()>MaxFiles) {socket->abort();return;}
                QStringList batch;
                for (const auto &value:files) {
                    const auto path=value.toString();
                    if (!localDocument(path) || limit.hasExpired()) {socket->abort();return;}
                    batch.append(path);
                }
                pending.append(batch);
                dispatch.start(0);
                socket->write("K",1);
                socket->disconnectFromServer();
            });
            socket->write("R",1);
        }
    });
    receiver=std::move(inbox);
    return true;
}

bool FileOpenEvents::forwardDocuments(const QStringList &paths)
{
    if (paths.isEmpty() || paths.size()>MaxFiles) return false;
    const auto address=endpoint();
    if (address.name.isEmpty()) return false;
    QJsonArray files;
    for (const auto &argument:paths) {
        const auto path=QFileInfo(argument).absoluteFilePath();
        if (!localDocument(path)) return false;
        files.append(path);
    }
    const auto payload=QJsonDocument(files).toJson(QJsonDocument::Compact)+'\n';
    if (payload.size()>MaxRequest) return false;
    QLocalSocket socket;
    socket.connectToServer(address.name);
    // Wait for a live event loop before transmitting paths. If the other
    // window is busy the caller can still open the entire batch locally.
    auto reply=[&](char expected,int timeout) {
        char received=0;
        return (socket.bytesAvailable() || socket.waitForReadyRead(timeout)) &&
            socket.getChar(&received) && received==expected;
    };
    if (!socket.waitForConnected(150) || !reply('R',400)) return false;
    if (socket.write(payload)!=payload.size()) return false;
    socket.flush();
    return reply('K',ReplyTimeout);
}

bool FileOpenEvents::eventFilter(QObject *object,QEvent *event)
{
    if (event->type()==QEvent::Close && receiver && receiver->window.data()==object) {
        // Acknowledged documents belong to this window now. Finish opening
        // them before allowing this instance to exit.
        if (receiver->delivering || hasPendingFiles()) {
            event->ignore();
            dispatch.start(0);
            return true;
        }
        // A save confirmation runs a nested event loop. Decline new requests
        // until the window has actually stayed open or hidden in the tray.
        receiver->closing=true;
        dispatch.start(0);
    }
    if (object!=qApp || event->type()!=QEvent::FileOpen) return false;
    const auto url=static_cast<QFileOpenEvent *>(event)->url();
    if (!url.isLocalFile() || !url.host().isEmpty()) return false;
    const QFileInfo info(url.toLocalFile());
    if (!info.isFile() && !info.isDir()) return false;
    pending.append(info.absoluteFilePath());
    dispatch.start(0);
    event->accept();
    return true;
}

void FileOpenEvents::attach(MainWindow &window,bool restoreIfEmpty)
{
    if (receiver) {
        receiver->window=&window;
        connect(qApp,&QGuiApplication::lastWindowClosed,this,[this] {
            if (receiver->closing && QGuiApplication::quitOnLastWindowClosed()) receiver->server.close();
        });
    }
    connect(&dispatch,&QTimer::timeout,&window,[this,&window,restoreIfEmpty]() mutable {
        // Don't change tabs behind a save prompt or file chooser.
        if (QApplication::activeModalWidget() || QApplication::activePopupWidget() ||
            (receiver && receiver->delivering)) {
            dispatch.start(100);
            return;
        }
        if (receiver) {
            if (!receiver->server.isListening()) return;
            receiver->closing=false;
        }
        const auto paths=std::exchange(pending,{});
        // A cold launch from Finder can supply the first document as the
        // event loop starts. Restore only when there was no explicit request.
        if (std::exchange(restoreIfEmpty,false) && paths.isEmpty()) window.resumeSession();
        if (receiver) receiver->delivering=true;
        for (const auto &path : paths) window.openExternalFile(path);
        if (receiver) receiver->delivering=false;
    });
    if (restoreIfEmpty || hasPendingFiles()) dispatch.start(0);
}
} // namespace inkk
