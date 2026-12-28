#pragma once

#include <QTextCursor>
#include <QRegularExpression>
#include <QWidget>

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
    void open(bool replace, QTextEdit *readPane = nullptr);
    void dismiss();
    void step(bool backwards);
    void previewChanged();

protected:
    void hideEvent(QHideEvent *event) override;

private:
    void refresh(bool reveal);
    void navigate(int from, bool previous = false);
    void replaceMatches(bool all);
    void clearMatch();

    struct Hit { int start, end; };
    QTextEdit *editor_;
    QTextEdit *source_;
    QToolButton *matchCase_, *words_, *regex_, *selection_;
    QTextCursor begin_,end_;
    QRegularExpression pattern_;
    bool changing_ = false;
    bool limited_ = false;
    QLineEdit *query_;
    QLineEdit *replacement_;
    QToolButton *toggle_;
    QLabel *count_;
    QList<Hit> positions_;
    QTextCursor match_;
    QTextCursor initial_;
    int initialScroll_ = 0;
    int initialRevision_ = -1;
};

} // namespace inkk
