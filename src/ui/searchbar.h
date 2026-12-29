#pragma once

#include <QRegularExpression>
#include <QTextCursor>
#include <QTimer>
#include <QWidget>
#include <atomic>
#include <memory>

class QLabel;
class QLineEdit;
class QTextEdit;
class QToolButton;

namespace inkk {

class SearchBar : public QWidget
{
    Q_OBJECT

public:
    explicit SearchBar(QTextEdit *editor, QWidget *parent = nullptr);
    ~SearchBar() override;
    void open(bool replace, QTextEdit *readPane = nullptr);
    void dismiss();
    void step(bool backwards);
    void previewChanged();
    bool searchesPreview() const { return editor_!=source_ && !isHidden(); }
    int heightForWidth(int width) const override;
    QSize sizeHint() const override;

protected:
    void hideEvent(QHideEvent *event) override;
    void resizeEvent(QResizeEvent *event) override;
    void changeEvent(QEvent *event) override;

private:
    struct Hit { int start, end; };
    struct Matches {
        QList<Hit> positions;
        bool limited=false;
    };
    static Matches findAll(const QString &text,const QRegularExpression &pattern,int from,int until,
                           const std::atomic_bool &cancel);
    int layoutControls(int width,bool measureOnly) const;
    void updateButtons();
    void refresh(bool reveal);
    void cancelSearch();
    void runSearch();
    void display(Matches matches);
    void navigate(int from, bool previous = false);
    void replaceMatches(bool all);
    void clearMatch();
    void cursorMoved();
    void setSearchCursor(const QTextCursor &cursor);
    void rememberInitial();
    void restoreInitial();

    QTextEdit *editor_;
    QTextEdit *source_;
    QToolButton *matchCase_, *words_, *regex_, *selection_;
    QTextCursor begin_,end_;
    QRegularExpression pattern_;
    bool changing_ = false;
    bool placingCursor_ = false;
    QMetaObject::Connection positionChanged_,selectionChanged_;
    bool limited_ = false;
    QLineEdit *query_;
    QLineEdit *replacement_;
    QToolButton *toggle_,*up_,*down_,*replace_,*replaceAll_;
    QWidget *options_, *navigation_, *replaceRow_;
    QLabel *count_;
    QList<Hit> positions_;
    QTextCursor match_;
    QTextCursor initial_,origin_;
    int initialScroll_ = 0;
    int initialRevision_ = -1;
    QTimer delay_;
    std::shared_ptr<std::atomic_bool> cancelled_;
    bool reveal_ = false;
    int pendingSteps_ = 0;
    QString snapshot_;
    int revision_ = -1;
};

} // namespace inkk
