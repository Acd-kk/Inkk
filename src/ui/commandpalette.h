#pragma once

#include "dialog.h"
#include "palettesearch.h"
#include "theme.h"

#include <QIcon>
#include <QKeySequence>
#include <QTimer>
#include <array>
#include <functional>
#include <memory>
#include <optional>

class QLineEdit;
class QTabBar;

namespace inkk {

// The three entry points share one popover. Only load note text on demand.
class CommandPalette final : public QObject
{
    Q_OBJECT
public:
    using Collect=std::function<QList<palette::Entry>(palette::Scope)>;
    using Icon=std::function<QIcon(const QString &)>;
    struct Selection {
        palette::Entry entry;
        palette::Query query;
        palette::Match match;
    };
    CommandPalette(QWidget *parent,const Theme &theme,Collect collect,Icon icon,
                   const std::array<QKeySequence,3> &shortcuts);
    ~CommandPalette() override;
    std::optional<Selection> open(palette::Scope scope,int line=0);
    void reload();

private:
    class ResultModel;
    bool eventFilter(QObject *object,QEvent *event) override;
    void setScope(int index);
    void collectEntries();
    void search();
    void runSearch();
    void display(palette::Matches matches);
    void fitResults();
    void move(Qt::Key key);
    void finish();
    void cancel();

    Dialog popup;
    const Theme &colors;
    Collect collect;
    Icon fileIcon;
    QLineEdit *query;
    QTabBar *scopes;
    QListView *results;
    ResultModel *model;
    QLabel *count,*empty;
    QTimer delay;
    palette::Query request{};
    QList<palette::Entry> entries;
    palette::Matches hits;
    struct Anchor {
        QString tabId,path,command;
        int offset;
    };
    std::optional<Anchor> anchor;
    QList<Qt::Key> pendingMoves;
    std::shared_ptr<std::atomic_bool> cancelled;
    qsizetype characters=0;
    int panelLimit=0;
    bool loading=false, acceptFirst=false, composing=false;
};

} // namespace inkk
