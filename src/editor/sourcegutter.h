#pragma once

#include <QWidget>

namespace inkk {
class MarkdownEditor;

// Lives in the viewport margin, so horizontal scrolling only moves the text.
class SourceGutter final : public QWidget
{
public:
    explicit SourceGutter(MarkdownEditor *editor);
    int preferredWidth() const;

protected:
    void paintEvent(QPaintEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    void mouseReleaseEvent(QMouseEvent *) override;
    void wheelEvent(QWheelEvent *) override;

private:
    void selectThrough(int y);
    int rowAt(int y) const;
    MarkdownEditor *const editor;
    int anchor=-1;
};

} // namespace inkk
