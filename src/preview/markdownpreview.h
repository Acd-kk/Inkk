#pragma once

#include "render/publication.h"
#include "filepreview.h"
#include <QTextBrowser>
#include <QTimer>
#include <optional>

namespace inkk {

class MarkdownPreview final : public QTextBrowser
{
    Q_OBJECT
public:
    enum class Column { Fill, Centered, Split };
    explicit MarkdownPreview(QWidget *parent = nullptr, Column column = Column::Fill);
    void setColumn(Column column);
    void render(const QString &source, const QString &baseDirectory, bool dark, int fontPixels);
    void display(const QString &source, const QString &directory, const WritingStyle &style,
                 Resolve mode = Resolve::Background, const QString &fileLanguage = {});
    void scrollToHeading(int index);
    void displayFile(const QString &path,const WritingStyle &appearance,int page=0,int scroll=0,
                     int anchor=0,int cursor=0,bool reload=false);
    void clearFile();
    bool loadingFile() const { return fileLoading; }
    const FilePreview &fileContent() const { return file; }
    QString filePath() const { return currentFile; }
    void filePage(int delta);
    void zoomFile(int delta);
    qreal fileZoom() const { return zoom; }
    struct Anchor { int line; int top; };
    const QList<Anchor> &sourceAnchors() const { return anchors; }
    const QList<int> &headingPositions() const { return headings; }
    bool isLayingOut() const { return layingOut; }

signals:
    void linkRequested(const QString &url);
    void figureRequested(const inkk::Figure &figure, const QString &source, int line);
    void laidOut();
    void fileChanged();

protected:
    bool event(QEvent *event) override;
    void paintEvent(QPaintEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void keyPressEvent(QKeyEvent *event) override;
    void wheelEvent(QWheelEvent *event) override;

private:
    void refresh();
    void updateMargins();
    int pagePadding() const;
    QSize layoutExtent() const;
    struct ReadingPosition {
        int line = -1;
        int offset = 0;
        double fraction = 0.;
        int block = -1;
        int character = 0;
        int screenY = 0;
    };
    ReadingPosition readingPosition() const;
    void restorePosition(const ReadingPosition &position);
    std::optional<ReadingPosition> readingAnchor;
    void layoutPage();
    Column column = Column::Fill;
    Publication book;
    FilePreview file;
    QString currentFile;
    quint64 requestId = 0;
    bool fileLoading = false;
    qreal zoom = 1.;
    QString source;
    QString directory;
    QString language;
    WritingStyle style;
    Resolve mode = Resolve::Background;
    QTimer repaintTimer;
    QTimer resizeTimer;
    QSize laidOutExtent;
    bool layingOut = false;
    QList<Anchor> anchors;
    QList<int> headings; // QTextDocument offsets after the last typesetting pass.
};
} // namespace inkk
