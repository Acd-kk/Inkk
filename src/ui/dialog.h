#pragma once

#include <QDialog>
#include <QPointer>

class QHBoxLayout;
class QLabel;
class QListView;
class QListWidget;
class QProgressBar;
class QPushButton;
class QTextEdit;
class QVBoxLayout;

namespace inkk {

// Prompts and forms share a frame. A caret-anchored popover keeps its
// position in the editor and doesn't shade the whole window.
class Dialog final : public QDialog
{
    Q_OBJECT
public:
    // A popover dismisses on an outside click. The inline rewrite panel
    // keeps a pending edit alive while its settings are being changed.
    enum Kind { Form, Prompt, Busy, Popover, InlinePanel };
    enum Role { Primary, Cancel, Discard, Danger, Extra };
    static constexpr int Alternate = 2;
    static constexpr int Shadow = 16;

    Dialog(QWidget *parent, const QString &title, Kind kind = Form);
    ~Dialog() override;

    QWidget *body() const { return content; }
    QVBoxLayout *column();
    void addText(const QString &message);
    QListWidget *addChecklist(const QString &name);
    void setError(const QString &message);
    void adjustToContent();
    void setPanelSize(QSize size,QListView *rows = nullptr);
    void placeAtCursor(QTextEdit *editor);
    QProgressBar *addProgress(bool determinate = false);
    QPushButton *addButton(Role role, const QString &label = {});
    QPushButton *acceptButton(const QString &label = {});

    static void message(QWidget *parent, const QString &title, const QString &detail);
    static bool confirm(QWidget *parent, const QString &title, const QString &detail,
                        const QString &action);

    void reject() override;

protected:
    void paintEvent(QPaintEvent *) override;
    void showEvent(QShowEvent *) override;
    void hideEvent(QHideEvent *) override;
    void keyPressEvent(QKeyEvent *) override;
    void mousePressEvent(QMouseEvent *) override;
    void mouseMoveEvent(QMouseEvent *) override;
    bool eventFilter(QObject *, QEvent *) override;

private:
    bool isFloatingPanel() const { return kind==Popover || kind==InlinePanel; }
    void clearShade();
    void fitContent(bool center = false);
    void position(bool center);
    Qt::Edges edgesAt(QPoint p) const;

    Kind kind;
    QWidget *content;
    QLabel *error;
    QHBoxLayout *actions;
    QHBoxLayout *mainActions;
    QPointer<QWidget> shade;
};

} // namespace inkk
