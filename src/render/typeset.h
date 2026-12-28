#pragma once

#include "ui/theme.h"
#include <QCache>
#include <QImage>
#include <QSet>
#include <QThreadPool>
#include <memory>

namespace inkk {

enum class FigureType { Math, InlineMath, Diagram, Image };

struct Figure {
    QImage pixels;
    QSizeF size;
    QByteArray svg;
    QString mathml;
    QString error;
    bool pending = false;
    // A displayed figure is still available after LRU eviction. The canonical
    // value never holds a pointer back to itself.
    std::shared_ptr<const Figure> lease;
    bool valid() const { return !pixels.isNull(); }
};

// Immediate path for batch export and tests. No network access.
Figure renderFigure(FigureType type, const QString &source, const QString &directory, const Theme &theme);
QSizeF inlineMathSize(QSizeF natural, qreal pixels, qreal available);
QString localAssetPath(const QString &directory, const QString &relativeUrl);

// The canvas never waits for TeX, layout or disk decoding. Identical requests
// share one background task, including between writing and reading modes.
class Typesetter final : public QObject
{
    Q_OBJECT
public:
    static Typesetter &instance();
    Figure request(FigureType type, const QString &source, const QString &directory, const Theme &theme);
    void clearImages();
    ~Typesetter() override;

signals:
    void ready();

private:
    explicit Typesetter(QObject *parent);
    using Result = std::shared_ptr<const Figure>;
    QCache<QString, Result> cache;
    QHash<QString,std::weak_ptr<const Figure>> visible;
    quint64 imageVersion = 0;
    QSet<QString> pending;
    QThreadPool worker;
};
} // namespace inkk
