#include "searchbar.h"
#include "appearance.h"

#include <QAction>
#include <QEvent>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QScopedValueRollback>
#include <QScrollBar>
#include <QShortcut>
#include <QTextEdit>
#include <QToolButton>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace inkk {
namespace {
constexpr int MaxMatches=50000;
constexpr int MaxHighlights=2000;
constexpr int AsyncThreshold=128*1024;

QHBoxLayout *row(QWidget *parent,int spacing)
{
    auto *layout=new QHBoxLayout(parent);
    layout->setContentsMargins(0,0,0,0);
    layout->setSpacing(spacing);
    return layout;
}
}

SearchBar::SearchBar(QTextEdit *editor, QWidget *parent)
    : QWidget(parent), editor_(editor), source_(editor), query_(new QLineEdit(this)), replacement_(new QLineEdit(this)),
      toggle_(toolButton(Glyph::Right, tr("展开或收起替换"))),
      options_(new QWidget(this)), navigation_(new QWidget(this)), replaceRow_(new QWidget(this)), count_(new QLabel(this))
{
    setObjectName("searchbar");
    setAttribute(Qt::WA_StyledBackground);
    QSizePolicy policy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    policy.setHeightForWidth(true);
    setSizePolicy(policy);
    toggle_->setParent(this);
    toggle_->setCheckable(true);
    toggle_->setObjectName("toggleReplace");
    query_->setObjectName("query");
    query_->setPlaceholderText(tr("在文档中查找"));
    replacement_->setObjectName("replacement");
    replacement_->setPlaceholderText(tr("替换为"));
    replacement_->setToolTip(tr("正则替换支持 $1、$2 等捕获组"));
    for (auto *field:{query_,replacement_}) {
        field->setAccessibleName(field->placeholderText());
        field->setMinimumWidth(72);
        field->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    }
    count_->setObjectName("status");
    count_->setAlignment(Qt::AlignCenter);
    up_=toolButton(Glyph::Up,tr("上一个\tShift+Enter"));
    down_=toolButton(Glyph::Down,tr("下一个\tEnter"));
    auto *close=toolButton(Glyph::Close,tr("关闭查找\tEsc"),16);
    up_->setObjectName("previousMatch");
    down_->setObjectName("nextMatch");
    close->setObjectName("closeSearch");
    auto *arrows=row(navigation_,1);
    for (auto *button:{toggle_,up_,down_,close}) {
        button->setFixedWidth(28);
        button->setFocusPolicy(Qt::TabFocus);
        if (button!=toggle_) arrows->addWidget(button);
    }
    auto *clear=query_->addAction(inkk::icon(Glyph::Close,palette().text().color(),13),QLineEdit::TrailingPosition);
    clear->setVisible(false);
    clear->setText(tr("清空查找内容"));
    connect(clear,&QAction::triggered,query_,&QLineEdit::clear);
    connect(query_,&QLineEdit::textChanged,this,[clear](const QString &s){clear->setVisible(!s.isEmpty());});

    auto *controls=row(options_,1);
    options_->setObjectName("searchOptions");
    auto option=[&](const QString &text,const QString &id,const QString &label) {
        auto *button=new QToolButton;
        button->setText(text);
        button->setObjectName(id);
        button->setToolTip(label);
        button->setAccessibleName(label);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::TabFocus);
        button->setCursor(Qt::PointingHandCursor);
        controls->addWidget(button);
        connect(button,&QToolButton::toggled,this,[this]{refresh(true);});
        return button;
    };
    matchCase_=option("Aa","matchCase",tr("区分大小写"));
    words_=option("ab","wholeWords",tr("全词匹配"));
    auto wordFont=words_->font();
    wordFont.setUnderline(true);
    words_->setFont(wordFont);
    regex_=option(".*","regex",tr("使用正则表达式"));
    selection_=option("","inSelection",tr("仅在打开查找时的选区内搜索"));
    selection_->setIconSize({16,16});
    setGlyph(selection_,Glyph::Block);

    auto *replacements=row(replaceRow_,5);
    auto makeReplace=[&](bool all) {
        auto *button=new QToolButton;
        button->setObjectName(all ? "replaceAll" : "replaceOne");
        button->setText(all ? tr("全部替换") : tr("替换"));
        button->setToolTip(button->text());
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::TabFocus);
        replacements->addWidget(button);
        connect(button,&QToolButton::clicked,this,[this,all]{replaceMatches(all);});
        return button;
    };
    replace_=makeReplace(false);
    replaceAll_=makeReplace(true);
    replacement_->hide();
    replaceRow_->hide();
    QWidget::setTabOrder(query_,replacement_);
    QWidget::setTabOrder(replacement_,replace_);
    QWidget::setTabOrder(replace_,replaceAll_);
    connect(toggle_,&QToolButton::toggled,this,[this](bool on){
        setGlyph(toggle_,on ? Glyph::Down : Glyph::Right);
        replacement_->setVisible(on);
        replaceRow_->setVisible(on);
        updateGeometry();
        layoutControls(width(),false);
        query_->setFocus();
    });
    connect(close,&QToolButton::clicked,this,&SearchBar::dismiss);
    connect(up_,&QToolButton::clicked,this,[this]{step(true);});
    connect(down_,&QToolButton::clicked,this,[this]{step(false);});
    connect(query_,&QLineEdit::returnPressed,this,[this]{step(false);});
    connect(replacement_,&QLineEdit::returnPressed,this,[this]{replaceMatches(false);});
    new QShortcut(Qt::Key_Escape,this,this,&SearchBar::dismiss,Qt::WidgetWithChildrenShortcut);
    for (auto key:{Qt::Key_Return,Qt::Key_Enter})
        new QShortcut(Qt::ShiftModifier | key,query_,[this]{step(true);},Qt::WidgetShortcut);
    delay_.setSingleShot(true);
    delay_.setInterval(65);
    connect(&delay_,&QTimer::timeout,this,&SearchBar::runSearch);
    connect(query_,&QLineEdit::textChanged,this,[this]{refresh(true);});
    connect(source_,&QTextEdit::textChanged,this,[this]{
        if (source_!=editor_) return;
        revision_=-1;
        refresh(false);
    });
    hide();
}

SearchBar::~SearchBar()
{
    cancelSearch();
}

QSize SearchBar::sizeHint() const
{
    return {width(),heightForWidth(width())};
}

int SearchBar::heightForWidth(int width) const
{
    return layoutControls(width,true);
}

int SearchBar::layoutControls(int width,bool measureOnly) const
{
    // Let the parent reserve the right height before it positions the editor.
    // Changing fixed heights from a resize event left a blank row when both
    // the sidebar and result count changed layout in the same pass.
    constexpr int edge=10,gap=5,top=5;
    const int field=qMax(32,query_->sizeHint().height());
    const int side=qBound(30,fontMetrics().horizontalAdvance("Aa")+8,38);
    const int height=qMax(side,field);
    const int pitch=height+4;
    const int left=edge+(toggle_->isHidden() ? 0 : toggle_->width()+gap);
    const int right=width-edge;
    const int arrows=3*28+2;
    const int tools=4*side+3;
    const int room=right-left;
    const auto metrics=count_->fontMetrics();
    const int counter=qBound(76,std::max({metrics.horizontalAdvance("50000 / 50000+"),
        metrics.horizontalAdvance(tr("表达式错误")),metrics.horizontalAdvance(tr("请缩小范围"))})+8,152);
    const bool expanded=toggle_->isChecked();
    const int one=qMax(56,replace_->fontMetrics().horizontalAdvance(replace_->text())+20);
    const int all=qMax(70,replaceAll_->fontMetrics().horizontalAdvance(replaceAll_->text())+20);
    const int available=room-arrows-tools-2*gap;
    const bool narrow=available-counter-gap<150;
    const bool below=narrow && expanded && available>=140 && room-counter-one-all-3*gap>=112;
    const bool wrapped=narrow && !below;
    const int rows=1+int(expanded)+int(wrapped);
    const int total=top*2+rows*pitch-4;
    if (measureOnly) return total;

    for (auto *button:{matchCase_,words_,regex_,selection_}) button->setFixedSize(side,side);
    toggle_->move(edge,top+(height-toggle_->height())/2);
    navigation_->setGeometry(right-arrows,top,arrows,height);
    const int controlsY=top+(wrapped ? pitch : 0);
    const int countRight=wrapped ? right : right-arrows-gap;
    const int controlsX=wrapped ? left : countRight-tools-(below ? 0 : counter+gap);
    options_->setGeometry(controlsX,controlsY,tools,height);
    query_->setGeometry(left,top,(wrapped ? right-arrows : controlsX)-left-gap,height);
    if (!below) count_->setGeometry(countRight-counter,controlsY,counter,height);

    if (!expanded) return total;
    const int y=top+(rows-1)*pitch;
    const int actionSpace=qMax(2*gap,room-104-2*gap-(below ? counter+gap : 0));
    const int first=one+all>actionSpace ? actionSpace*one/(one+all) : one;
    const int last=qMin(all,actionSpace-first);
    replace_->setFixedSize(first,height-2);
    replaceAll_->setFixedSize(last,height-2);
    const int actions=first+last+gap;
    replaceRow_->setGeometry(right-actions,y,actions,height);
    if (below) count_->setGeometry(right-actions-gap-counter,y,counter,height);
    replacement_->setGeometry(left,y,room-actions-gap-(below ? counter+gap : 0),height);
    return total;
}

void SearchBar::resizeEvent(QResizeEvent *event)
{
    QWidget::resizeEvent(event);
    layoutControls(width(),false);
}

void SearchBar::changeEvent(QEvent *event)
{
    QWidget::changeEvent(event);
    if (isVisible() && event->type()==QEvent::FontChange) {
        updateGeometry();
        layoutControls(width(),false);
    }
}

void SearchBar::open(bool replace, QTextEdit *readPane)
{
    auto *target=readPane ? readPane : source_;
    if (editor_!=target && !isHidden()) dismiss();
    editor_=target;
    if (isHidden()) {
        positionChanged_=connect(editor_,&QTextEdit::cursorPositionChanged,this,&SearchBar::cursorMoved);
        selectionChanged_=connect(editor_,&QTextEdit::selectionChanged,this,&SearchBar::cursorMoved);
        rememberInitial();
        const auto &cursor=initial_;
        begin_=end_=cursor;
        begin_.setPosition(cursor.selectionStart());
        begin_.setKeepPositionOnInsert(true);
        origin_=begin_;
        end_.setPosition(cursor.selectionEnd());
        selection_->setEnabled(cursor.hasSelection());
        selection_->setChecked(false);
        if (cursor.hasSelection() && cursor.selectionEnd()-cursor.selectionStart()<200) {
            const auto text=cursor.selectedText();
            if (!text.contains(QChar::ParagraphSeparator))
                query_->setText(regex_->isChecked() ? QRegularExpression::escape(text) : text);
        }
    }
    toggle_->setVisible(!readPane);
    toggle_->setChecked(replace && !readPane);
    show();
    updateGeometry();
    layoutControls(width(),false);
    if (const auto actions=query_->actions(); !actions.isEmpty())
        actions.first()->setIcon(inkk::icon(Glyph::Close,palette().text().color(),14));
    query_->setFocus();
    query_->selectAll();
    refresh(true);
}

void SearchBar::dismiss()
{
    hide();
    editor_->setFocus();
}

void SearchBar::cursorMoved()
{
    if (placingCursor_ || changing_ || isHidden()) return;
    // A click or an external jump wins over an earlier find request. Keep
    // collecting highlights but leave the new selection and scroll alone.
    reveal_=false;
    pendingSteps_=0;
    initial_=match_={};
    origin_=editor_->textCursor();
    origin_.setPosition(origin_.selectionStart());
    origin_.setKeepPositionOnInsert(true);
}

void SearchBar::setSearchCursor(const QTextCursor &cursor)
{
    QScopedValueRollback guard(placingCursor_,true);
    editor_->setTextCursor(cursor);
}

void SearchBar::rememberInitial()
{
    initial_=editor_->textCursor();
    initialRevision_=editor_->document()->revision();
    initialScroll_=editor_->verticalScrollBar()->value();
}

void SearchBar::restoreInitial()
{
    if (initial_.isNull() || initial_.document()!=editor_->document() ||
        initialRevision_!=editor_->document()->revision() || changing_) return;
    setSearchCursor(initial_);
    editor_->verticalScrollBar()->setValue(initialScroll_);
}

void SearchBar::hideEvent(QHideEvent *event)
{
    QWidget::hideEvent(event);
    // Hiding the window (to the tray or during QWidget teardown) is not a
    // dismissal. Moving its cursor then would signal a partially destroyed owner.
    if (!isHidden()) return;
    disconnect(positionChanged_);
    disconnect(selectionChanged_);
    cancelSearch();
    clearMatch();
    if (positions_.isEmpty()) restoreInitial();
    initial_=origin_=begin_=end_={};
    positions_.clear();
    snapshot_.clear();
    revision_=-1;
    editor_->setExtraSelections({});
}

void SearchBar::clearMatch()
{
    if (!match_.isNull() && match_==editor_->textCursor()) {
        match_.setPosition(match_.selectionStart());
        setSearchCursor(match_);
    }
    match_={};
}

void SearchBar::cancelSearch()
{
    delay_.stop();
    if (cancelled_) cancelled_->store(true,std::memory_order_relaxed);
    cancelled_.reset();
    pendingSteps_=0;
}

void SearchBar::updateButtons()
{
    const bool found=!positions_.isEmpty();
    up_->setEnabled(found);
    down_->setEnabled(found);
    replace_->setEnabled(found && !editor_->isReadOnly());
    replaceAll_->setEnabled(replace_->isEnabled() && !limited_);
    replaceAll_->setToolTip(limited_ ? tr("请缩小范围") : QString{});
}

void SearchBar::refresh(bool reveal)
{
    if (isHidden() || changing_) return;
    cancelSearch();
    reveal_=reveal;
    if (reveal && initial_.isNull()) rememberInitial();
    if (reveal) clearMatch();
    positions_.clear();
    limited_=false;
    count_->clear();
    count_->setToolTip({});
    editor_->setExtraSelections({});
    updateButtons();
    const auto needle=query_->text();
    if (needle.isEmpty()) {
        if (reveal) restoreInitial();
        return;
    }
    auto expression=regex_->isChecked() ? needle : QRegularExpression::escape(needle);
    if (words_->isChecked()) expression="\\b(?:"+expression+")\\b";
    auto flags=QRegularExpression::UseUnicodePropertiesOption | QRegularExpression::MultilineOption;
    if (!matchCase_->isChecked()) flags|=QRegularExpression::CaseInsensitiveOption;
    pattern_=QRegularExpression(expression,flags);
    if (!pattern_.isValid()) {
        count_->setText(tr("表达式错误"));
        count_->setToolTip(pattern_.errorString());
        return;
    }
    if (editor_->document()->characterCount()>AsyncThreshold) {
        count_->setText(tr("查找中…"));
        delay_.start();
    } else runSearch();
}

SearchBar::Matches SearchBar::findAll(const QString &text,const QRegularExpression &pattern,
                                     int from,int until,const std::atomic_bool &cancel)
{
    Matches matches;
    if (from>=until || cancel.load(std::memory_order_relaxed)) return matches;
    const auto subject=text.mid(from,until-from);
    auto it=pattern.globalMatch(subject);
    while (it.hasNext()) {
        if (cancel.load(std::memory_order_relaxed)) return {};
        const auto match=it.next();
        if (match.capturedLength()==0) continue;
        if (matches.positions.size()>=MaxMatches) {
            matches.limited=true;
            break;
        }
        matches.positions.append({from+int(match.capturedStart()),from+int(match.capturedEnd())});
    }
    return matches;
}

void SearchBar::runSearch()
{
    const auto *doc=editor_->document();
    if (revision_!=doc->revision()) {
        snapshot_=doc->toRawText().replace(QChar::ParagraphSeparator,'\n');
        revision_=doc->revision();
    }
    const bool selection=selection_->isChecked();
    const int from=selection ? begin_.position() : 0;
    const int until=selection ? end_.position() : int(snapshot_.size());
    if (snapshot_.size()<AsyncThreshold) {
        const std::atomic_bool stop=false;
        display(findAll(snapshot_,pattern_,from,until,stop));
        return;
    }
    auto *watch=new QFutureWatcher<Matches>(this);
    cancelled_=std::make_shared<std::atomic_bool>(false);
    connect(watch,&QFutureWatcher<Matches>::finished,this,[this,watch,stop=cancelled_]{
        watch->deleteLater();
        if (stop!=cancelled_) return;
        cancelled_.reset();
        if (revision_!=editor_->document()->revision()) {
            refresh(reveal_);
            return;
        }
        display(watch->result());
    });
    watch->setFuture(QtConcurrent::run([text=snapshot_,pattern=pattern_,from,until,stop=cancelled_]{
        return findAll(text,pattern,from,until,*stop);
    }));
}

void SearchBar::display(Matches matches)
{
    positions_=std::move(matches.positions);
    limited_=matches.limited;
    updateButtons();
    count_->setText(tr("%1 处").arg(QString::number(positions_.size())+(limited_ ? "+" : "")));
    if (positions_.isEmpty()) return;
    QList<QTextEdit::ExtraSelection> highlights;
    QTextEdit::ExtraSelection hit{QTextCursor(editor_->document()),{}};
    hit.format.setBackground(QColor(242,181,51,96));
    for (const auto &m:std::as_const(positions_)) {
        if (highlights.size()>=MaxHighlights) break;
        hit.cursor.setPosition(m.start);
        hit.cursor.setPosition(m.end,QTextCursor::KeepAnchor);
        highlights.append(hit);
    }
    editor_->setExtraSelections(highlights);
    if (reveal_) navigate(origin_.position());
    const int steps=std::exchange(pendingSteps_,0);
    for (int i=0;i<qAbs(steps);++i) step(steps<0);
}

void SearchBar::step(bool backwards)
{
    if (delay_.isActive() || cancelled_) {
        pendingSteps_+=backwards ? -1 : 1;
        if (delay_.isActive()) {
            delay_.stop();
            runSearch();
        }
        return;
    }
    const auto c=editor_->textCursor();
    navigate(backwards ? c.selectionStart() : c.selectionEnd(),backwards);
    if (!match_.isNull()) origin_.setPosition(match_.selectionStart());
}

void SearchBar::previewChanged()
{
    if (editor_!=source_ && !isHidden()) {
        revision_=-1;
        refresh(false);
    }
}

void SearchBar::navigate(int from, bool previous)
{
    if (positions_.isEmpty()) return;
    if (initial_.isNull()) rememberInitial();
    const auto first = positions_.cbegin();
    auto it = std::lower_bound(first,positions_.cend(),from,[](const Hit &hit,int target) {
        return hit.start < target;
    });
    if (previous) it = (it == first ? positions_.cend() : it)-1;
    else if (it == positions_.cend()) it = first;
    match_ = QTextCursor(editor_->document());
    match_.setPosition(it->start);
    match_.setPosition(it->end,QTextCursor::KeepAnchor);
    setSearchCursor(match_);
    editor_->ensureCursorVisible();
    count_->setText(tr("%1 / %2").arg(it-first+1).arg(positions_.size())+(limited_ ? "+" : ""));
}

static QString substitute(const QString &format,const QRegularExpressionMatch &match)
{
    QString result;
    for (int i=0;i<format.size();++i) {
        const auto ch = format[i];
        if ((ch == '$' || ch == '\\') && i+1<format.size()) {
            const auto next = format[i+1];
            if (next == ch) {
                result += ch;
                ++i;
                continue;
            }
            if (next.isDigit() || (ch == '$' && next == '&')) {
                int id = next.isDigit() ? next.digitValue() : 0;
                const int groups=match.regularExpression().captureCount();
                if (id>groups) {
                    result+=ch;
                    continue;
                }
                ++i;
                if (i+1<format.size() && format[i+1].isDigit() && id>0) {
                    const int pair=id*10+format[i+1].digitValue();
                    if (pair<=groups) {id=pair; ++i;}
                }
                result += match.captured(id);
                continue;
            }
            if (ch == '\\' && (next == 'n' || next == 't')) {
                result += next == 'n' ? '\n' : '\t';
                ++i;
                continue;
            }
        }
        result += ch;
    }
    return result;
}

void SearchBar::replaceMatches(bool all)
{
    if (positions_.isEmpty() || editor_->isReadOnly() || (all && limited_)) return;
    if (revision_!=editor_->document()->revision()) {
        refresh(true);
        return;
    }
    auto cursor=editor_->textCursor();
    const Hit current{cursor.selectionStart(),cursor.selectionEnd()};
    if (!all && std::none_of(positions_.cbegin(),positions_.cend(),[&](const Hit &h) {
            return h.start==current.start && h.end==current.end;
        })) {
        navigate(current.start);
        return;
    }
    const auto targets=all ? positions_ : QList<Hit>{current};
    const QString replacement=replacement_->text();
    QList<QString> expanded;
    // Capture groups must come from the same match as the highlight. Rematching
    // at the captured start is incorrect for patterns that reset it with \K.
    if (regex_->isChecked()) {
        const int from=selection_->isChecked() ? begin_.position() : 0;
        const auto subject=selection_->isChecked() ? snapshot_.mid(from,end_.position()-from) : snapshot_;
        auto it=pattern_.globalMatch(subject);
        while (it.hasNext() && expanded.size()<targets.size()) {
            const auto match=it.next();
            const auto &target=targets.at(expanded.size());
            if (from+match.capturedStart()==target.start && from+match.capturedEnd()==target.end)
                expanded.append(substitute(replacement,match));
        }
        if (expanded.size()!=targets.size()) return;
    }
    const auto value=[&](int i)->const QString &{return expanded.isEmpty() ? replacement : expanded.at(i);};
    editor_->setExtraSelections({});
    match_={};
    changing_=true;
    cursor.beginEditBlock();
    if (targets.size()>128) {
        // One contiguous edit avoids repeatedly moving text and adjusting
        // all remaining cursors for thousands of replacements.
        QString combined;
        int last=targets.first().start;
        for (int i=0;i<targets.size();++i) {
            const auto &target=targets.at(i);
            combined+=QStringView(snapshot_).mid(last,target.start-last);
            combined+=value(i);
            last=target.end;
        }
        cursor.setPosition(targets.first().start);
        cursor.setPosition(last,QTextCursor::KeepAnchor);
        cursor.insertText(combined);
    } else {
        for (int i=int(targets.size())-1;i>=0;--i) {
            const auto &target=targets.at(i);
            cursor.setPosition(target.start);
            cursor.setPosition(target.end,QTextCursor::KeepAnchor);
            cursor.insertText(value(i));
        }
    }
    cursor.endEditBlock();
    changing_=false;
    if (!all) {
        setSearchCursor(cursor);
        origin_=cursor;
        origin_.setKeepPositionOnInsert(true);
    }
    refresh(!all);
}

} // namespace inkk
