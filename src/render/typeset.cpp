#include "typeset.h"
#include "charts.h"
#include "integrations/imagehost.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJSEngine>
#include <QLoggingCategory>
#include <QPainter>
#include <QSvgRenderer>
#include <QThreadStorage>
#include <QUrl>
#include <QXmlStreamReader>
#include <condition_variable>
#include <memory>
#include <thread>

static void initTypesetResources()
{
    Q_INIT_RESOURCE(typeset);
    QLoggingCategory::setFilterRules("qt.qml.usedbeforedeclared=false");
}

namespace inkk {
namespace {

Figure failure(const QString &message)
{
    Figure result;
    result.error = message;
    return result;
}

Figure readImage(const QString &directory, const QString &source)
{
    auto path = localAssetPath(directory, source);
    if (path.isEmpty() && source.startsWith("https://")) {
        const auto local = uploadCachePath(source);
        if (QFileInfo(local).isFile() && !QFileInfo(local).isSymLink()) path = local;
    }
    if (path.isEmpty())
        return failure(QObject::tr("图片不可用，支持当前文档目录及子目录内的图片"));
    const auto suffix = QFileInfo(path).suffix().toLower().toLatin1();
    if (!QList<QByteArray>{"jpg","jpeg","gif","bmp","webp","png","tiff","tif"}.contains(suffix))
        return failure(QObject::tr("不支持的图片类型"));
    QImageReader reader(path, suffix);
    reader.setAutoDetectImageFormat(false);
    reader.setAutoTransform(true);
    const auto size = reader.size();
    if (size.isEmpty() || qint64(size.width()) * size.height() > 32000000)
        return failure(QObject::tr("图片超出限制或无法读取"));
    if (size.width() > 3200 || size.height() > 3200)
        reader.setScaledSize(size.scaled(3200, 3200, Qt::KeepAspectRatio));
    Figure result;
    result.pixels = reader.read();
    if (result.pixels.isNull())
        return failure(reader.errorString());
    result.size = result.pixels.size();
    return result;
}

// The only scripts evaluated are our fixed local bundles. Markdown is passed
// strictly as a string argument. No QObject, filesystem or network bindings.
class Script
{
    QJSEngine engine;
    QJSValue render;
    QString error;
public:
    explicit Script(bool diagram)
    {
        QFile file(diagram ? ":/typeset/diagram.js" : ":/typeset/math.js");
        if (!file.open(QIODevice::ReadOnly)) {
            error = file.errorString();
            return;
        }
        const auto result = engine.evaluate(QString::fromUtf8(file.readAll()), file.fileName());
        render = engine.globalObject().property("inkk").property("render");
        if (result.isError() || !render.isCallable())
            error = result.toString();
    }

    Figure run(FigureType type, const QString &source, const Theme &t)
    {
        if (!error.isEmpty())
            return failure(error);
        QJSValueList args{source};
        if (type == FigureType::Diagram) {
            auto colors = engine.newObject();
            colors.setProperty("paper", t.paper.name());
            colors.setProperty("text", t.ink.name());
            colors.setProperty("accent", t.accent.name());
            colors.setProperty("dim", t.subtle.name());
            colors.setProperty("border", t.mix(t.accent, t.border, .48).name());
            colors.setProperty("line", t.subtle.name());
            colors.setProperty("card", t.tint.name());
            args.append(colors);
        } else {
            args.append(type == FigureType::Math);
            args.append(t.ink.name());
        }

        std::mutex mutex;
        std::condition_variable cv;
        bool done = false;
        std::thread timeout([&] {
            std::unique_lock lock(mutex);
            if (!cv.wait_for(lock, std::chrono::seconds(4), [&]{ return done; }))
                engine.setInterrupted(true);
        });
        const auto result = render.call(args);
        {
            std::lock_guard lock(mutex);
            done = true;
        }
        cv.notify_one();
        timeout.join();
        if (engine.isInterrupted()) {
            engine.setInterrupted(false);
            return failure(QObject::tr("排版超时"));
        }
        if (result.isError())
            return failure(result.toString().left(180));
        Figure out;
        out.svg = result.property("svg").toString().toUtf8();
        if (type != FigureType::Diagram)
            out.mathml = result.property("mathml").toString();
        return out;
    }
};

// Limit the SVG vocabulary before giving data to Qt. The generated forms only
// require local paths, text, groups, markers and simple geometric primitives.
bool selfContained(const QByteArray &data)
{
    if (data.isEmpty() || data.size() > 6 * 1024 * 1024)
        return false;
    QXmlStreamReader reader(data);
    int depth = 0;
    while (!reader.atEnd()) {
        const auto kind = reader.readNext();
        if (kind == QXmlStreamReader::DTD)
            return false;
        if (kind == QXmlStreamReader::EndElement)
            --depth;
        if (kind != QXmlStreamReader::StartElement)
            continue;
        const auto name = reader.name().toString().toLower();
        if (++depth > 96 || name == "image" || name == "script" || name == "style"
            || name == "foreignobject" || name == "use" || name == "a"
            || name.startsWith("animate") || name == "set")
            return false;
        for (const auto &attr : reader.attributes()) {
            const auto key = attr.name().toString().toLower();
            const auto value = attr.value().toString().toLower();
            if (key.startsWith("on") || key == "href" || key == "src" ||
                (value.contains("url(") && !value.startsWith("url(#")))
                return false;
        }
    }
    return !reader.hasError();
}

} // namespace

QSizeF inlineMathSize(QSizeF natural, qreal pixels, qreal available)
{
    // The TeX bundle uses a 16 px em. Keep that scale for short symbols
    // as well as tall fractions, instead of forcing all formulas to 1 line.
    if (natural.isEmpty()) return {};
    return natural*std::min({pixels/16.,qMax(1.,available)/natural.width(),3.25*pixels/natural.height()});
}

QString localAssetPath(const QString &directory, const QString &relativeUrl)
{
    if (directory.isEmpty() || relativeUrl.isEmpty())
        return {};
    const QUrl url(relativeUrl);
    if (!url.isValid() || (!url.isRelative() && !url.isLocalFile()) || !url.authority().isEmpty())
        return {};
    auto path = QDir::fromNativeSeparators(url.isLocalFile()?url.toLocalFile():url.path());
    if (path.startsWith("//") || path.split('/').contains("..") || path.contains(QChar::Null))
        return {};
    if (url.isLocalFile()) {
        // Accept local file URLs only inside the manuscript directory, like
        // relative images. Do not resolve unrelated hosts or absolute paths.
        if (!QDir::isAbsolutePath(path)) return {};
        path=QDir(directory).relativeFilePath(path);
    }
    if (path.startsWith('/') || path.contains(':') || path.split('/').contains("..")) return {};
    auto base = QDir(directory).canonicalPath();
    if (base.isEmpty())
        return {};
    if (!base.endsWith('/'))
        base.append('/');
    const QFileInfo file(QDir(base), path);
    const auto canonical = file.canonicalFilePath();
    return canonical.startsWith(base) && file.isFile() ? canonical : QString();
}

Figure renderFigure(FigureType type, const QString &source, const QString &directory, const Theme &theme)
{
    if (type == FigureType::Image)
        return readImage(directory, source);
    const bool diagram = type == FigureType::Diagram;
    if (source.trimmed().isEmpty() || source.size() > (diagram ? 32768 : 8192) || source.count('\n') > 400)
        return failure(QObject::tr("内容为空或超出排版限制"));
    Figure out;
    if (const auto chart=diagram ? nativeChart(source,theme) : std::nullopt) out=*chart;
    else {
        static const bool loaded = [] { initTypesetResources(); return true; }();
        Q_UNUSED(loaded);
        // QJSEngine must be destroyed while its Qt thread still exists.
        // Native thread_local destructors can run after QThreadPool teardown.
        static QThreadStorage<Script *> scripts[2];
        auto &slot=scripts[int(diagram)];
        if (!slot.hasLocalData()) slot.setLocalData(new Script(diagram));
        out=slot.localData()->run(type,source,theme);
    }
    if (!out.error.isEmpty())
        return out;
    if (!selfContained(out.svg))
        return failure(QObject::tr("无法绘制该内容"));
    QSvgRenderer svg;
    if (!svg.load(out.svg) || svg.defaultSize().isEmpty())
        return failure(QObject::tr("无法解析矢量图形"));
    out.size = svg.defaultSize();
    const auto max = qMax(out.size.width(), out.size.height());
    if (max > 20000)
        return failure(QObject::tr("图形尺寸超出限制"));
    const auto pixels = out.size * qMin(3.0, 3072.0 / max);
    out.pixels = QImage(pixels.toSize(), QImage::Format_ARGB32_Premultiplied);
    out.pixels.fill(Qt::transparent);
    QPainter painter(&out.pixels);
    svg.render(&painter);
    return out;
}

Typesetter &Typesetter::instance()
{
    static Typesetter *queue = new Typesetter(qApp);
    return *queue;
}

Typesetter::Typesetter(QObject *parent) : QObject(parent), cache(96 * 1024)
{
    worker.setMaxThreadCount(1);
    worker.setStackSize(8 * 1024 * 1024);
    worker.setExpiryTimeout(90000);
}

Typesetter::~Typesetter()
{
    worker.clear();
    worker.waitForDone();
}

void Typesetter::clearImages()
{
    ++imageVersion;
    visible.removeIf([](decltype(visible)::iterator i){return i.key().startsWith("img:");});
    for (const auto &key : cache.keys())
        if (key.startsWith("img:"))
            cache.remove(key);
}

Figure Typesetter::request(FigureType type, const QString &source, const QString &directory, const Theme &theme)
{
    const auto key = (type == FigureType::Image ? "img:" + QString::number(imageVersion) + ":" + directory
        : QString::number(int(type)) + theme.paper.name() + theme.ink.name() + theme.accent.name()) + '\n' + source;
    const auto cached=cache.object(key);
    if (auto ptr=cached ? *cached : visible.value(key).lock()) {
        auto value=*ptr;
        value.lease=std::move(ptr);
        return value;
    }
    if (!pending.contains(key) && pending.size() < 128) {
        pending.insert(key);
        worker.start([this, type, key, source, directory, theme] {
            auto result = renderFigure(type, source, directory, theme);
            if (type==FigureType::Image && qMax(result.pixels.width(),result.pixels.height())>2048)
                result.pixels=result.pixels.scaled(2048,2048,Qt::KeepAspectRatio,Qt::SmoothTransformation);
            QMetaObject::invokeMethod(this, [this, key, result] {
                pending.remove(key);
                const int cost = int((result.pixels.sizeInBytes()+result.svg.size()+key.size()*2)/1024)+2;
                const Result ptr=std::make_shared<Figure>(result);
                if (visible.size()>cache.size()+64)
                    visible.removeIf([](decltype(visible)::iterator i){return i.value().expired();});
                visible.insert(key,ptr);
                cache.insert(key,new Result(ptr),cost);
                emit ready();
            }, Qt::QueuedConnection);
        });
    }
    Figure out;
    out.pending = true;
    return out;
}

} // namespace inkk
