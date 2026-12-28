#include "searchbar.h"

#include "appearance.h"
#include <QAction>

#include <QGridLayout>
#include <QLabel>
#include <QLineEdit>
#include <QShortcut>
#include <QScrollBar>
#include <QTextEdit>
#include <QToolButton>
#include <algorithm>

namespace inkk {

SearchBar::SearchBar(QTextEdit *editor, QWidget *parent)
    : QWidget(parent), editor_(editor), source_(editor), query_(new QLineEdit), replacement_(new QLineEdit),
      toggle_(toolButton(Glyph::Right, tr("展开或收起替换"))), count_(new QLabel)
{
    setObjectName("searchbar");
    setAttribute(Qt::WA_StyledBackground);
    auto *grid = new QGridLayout(this);
    grid->setContentsMargins(10, 6, 10, 6);
    grid->setHorizontalSpacing(3);
    grid->setVerticalSpacing(5);
    grid->setColumnStretch(1, 1);
    toggle_->setCheckable(true);
    query_->setObjectName("query");
    query_->setPlaceholderText(tr("在文档中查找"));
    query_->setAccessibleName(query_->placeholderText());
    replacement_->setObjectName("replacement");
    replacement_->setPlaceholderText(tr("替换为"));
    replacement_->setAccessibleName(replacement_->placeholderText());
    count_->setObjectName("status");
    count_->setAlignment(Qt::AlignCenter);
    count_->setMinimumWidth(68);
    auto *up = toolButton(Glyph::Up, tr("上一个\tShift+Enter"));
    auto *down = toolButton(Glyph::Down, tr("下一个\tEnter"));
    auto *close = toolButton(Glyph::Close, tr("关闭查找\tEsc"), 16);
    close->setObjectName("closeSearch");
    for (auto *button : {toggle_, up, down, close}) button->setFixedWidth(28);
    // A large UI font or a long match count must not displace the search text.
    query_->setMinimumWidth(104);
    replacement_->setMinimumWidth(104);
    grid->addWidget(toggle_, 0, 0);
    grid->addWidget(query_, 0, 1);
    auto *clear=query_->addAction(inkk::icon(Glyph::Close,palette().text().color(),13),QLineEdit::TrailingPosition);
    clear->setVisible(false);
    clear->setText(tr("清空查找内容"));
    connect(clear,&QAction::triggered,query_,&QLineEdit::clear);
    connect(query_,&QLineEdit::textChanged,this,[clear](const QString &s){clear->setVisible(!s.isEmpty());});
    auto *controls = new QHBoxLayout;
    controls->setSpacing(1);
    auto option = [&](const QString &text,const QString &id,const QString &label) {
        auto *button = new QToolButton;
        button->setText(text);
        button->setObjectName(id);
        button->setToolTip(label);
        button->setAccessibleName(label);
        button->setCheckable(true);
        button->setFocusPolicy(Qt::NoFocus);
        button->setFixedSize(30,30);
        button->setCursor(Qt::PointingHandCursor);
        controls->addWidget(button);
        connect(button,&QToolButton::toggled,this,[this]{refresh(true);});
        return button;
    };
    matchCase_ = option("Aa","matchCase",tr("区分大小写"));
    words_ = option("ab","wholeWords",tr("全词匹配"));
    auto wordFont=words_->font();
    wordFont.setUnderline(true);
    words_->setFont(wordFont);
    regex_ = option(".*","regex",tr("使用正则表达式"));
    selection_ = option("","inSelection",tr("仅在打开查找时的选区内搜索"));
    selection_->setIconSize({16,16});
    setGlyph(selection_,Glyph::Block);
    controls->addWidget(count_);
    grid->addLayout(controls,0,2);
    grid->addWidget(up, 0, 3);
    grid->addWidget(down, 0, 4);
    grid->addWidget(close, 0, 5);
    grid->addWidget(replacement_, 1, 1);
    replacement_->setToolTip(tr("正则替换支持 $1、$2 等捕获组"));
    for (bool all : {false, true}) {
        auto *button = new QToolButton;
        button->setObjectName(all ? "replaceAll" : "replaceOne");
        button->setText(all ? tr("全部替换") : tr("替换"));
        button->setCursor(Qt::PointingHandCursor);
        button->setFixedHeight(32);
        button->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        grid->addWidget(button, 1, all ? 3 : 2, 1, all ? 3 : 1);
        connect(button, &QToolButton::clicked, this, [this, all] { replaceMatches(all); });
        connect(toggle_, &QToolButton::toggled, button, &QWidget::setVisible);
        button->hide();
    }
    replacement_->hide();
    QWidget::setTabOrder(query_,replacement_);
    connect(toggle_, &QToolButton::toggled, this, [this](bool on) {
        setGlyph(toggle_, on ? Glyph::Down : Glyph::Right);
        replacement_->setVisible(on);
        query_->setFocus();
    });
    connect(close, &QToolButton::clicked, this, &SearchBar::dismiss);
    connect(up, &QToolButton::clicked, this, [this] { navigate(editor_->textCursor().selectionStart(), true); });
    connect(down, &QToolButton::clicked, this, [this] { navigate(editor_->textCursor().selectionEnd()); });
    connect(query_, &QLineEdit::returnPressed, down, &QToolButton::click);
    connect(replacement_, &QLineEdit::returnPressed, this, [this] { replaceMatches(false); });
    new QShortcut(Qt::Key_Escape, this, this, &SearchBar::dismiss, Qt::WidgetWithChildrenShortcut);
    for (auto key : {Qt::Key_Return, Qt::Key_Enter})
        new QShortcut(Qt::ShiftModifier | key, query_, up, &QToolButton::click, Qt::WidgetShortcut);
    connect(query_, &QLineEdit::textChanged, this, [this] { refresh(true); });
    connect(source_, &QTextEdit::textChanged, this, [this] { if (source_ == editor_) refresh(false); });
    hide();
}

void SearchBar::open(bool replace, QTextEdit *readPane)
{
    auto *target = readPane ? readPane : source_;
    if (editor_ != target && isVisible()) dismiss();
    editor_ = target;
    if (isHidden()) {
        const auto cursor = editor_->textCursor();
        initial_=cursor;
        initialRevision_=editor_->document()->revision();
        initialScroll_=editor_->verticalScrollBar()->value();
        begin_ = end_ = cursor;
        begin_.setPosition(cursor.selectionStart());
        begin_.setKeepPositionOnInsert(true);
        end_.setPosition(cursor.selectionEnd());
        selection_->setEnabled(cursor.hasSelection());
        selection_->setChecked(false);
        const auto selection = cursor.selectedText();
        if (!selection.isEmpty() && !selection.contains(QChar::ParagraphSeparator) && selection.size() < 200)
            query_->setText(selection);
    }
    toggle_->setVisible(!readPane);
    toggle_->setChecked(replace && !readPane);
    show();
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

void SearchBar::hideEvent(QHideEvent *event)
{
    const bool restore=positions_.isEmpty() && !initial_.isNull() && initial_.document()==editor_->document()
        && initialRevision_==editor_->document()->revision() && !changing_;
    clearMatch();
    if (restore) {
        editor_->setTextCursor(initial_);
        editor_->verticalScrollBar()->setValue(initialScroll_);
    }
    initial_={};
    positions_.clear();
    begin_ = end_ = {};
    editor_->setExtraSelections({});
    QWidget::hideEvent(event);
}

void SearchBar::clearMatch()
{
    if (!match_.isNull() && match_ == editor_->textCursor()) {
        match_.setPosition(match_.selectionStart());
        editor_->setTextCursor(match_);
    }
    match_ = {};
}

void SearchBar::refresh(bool reveal)
{
    if (isHidden() || changing_) return;
    if (reveal) clearMatch();
    positions_.clear();
    limited_ = false;
    const auto needle = query_->text();
    QList<QTextEdit::ExtraSelection> highlights;
    count_->clear();
    count_->setToolTip({});
    if (!needle.isEmpty()) {
        auto expression = regex_->isChecked() ? needle : QRegularExpression::escape(needle);
        if (words_->isChecked()) expression = "\\b(?:"+expression+")\\b";
        auto flags = QRegularExpression::UseUnicodePropertiesOption | QRegularExpression::MultilineOption;
        if (!matchCase_->isChecked()) flags |= QRegularExpression::CaseInsensitiveOption;
        pattern_ = QRegularExpression(expression,flags);
        if (!pattern_.isValid()) {
            count_->setText(tr("表达式错误"));
            count_->setToolTip(pattern_.errorString());
            editor_->setExtraSelections({});
            return;
        }
        auto *doc = editor_->document();
        const auto text = doc->toRawText().replace(QChar::ParagraphSeparator,'\n');
        const int from = selection_->isChecked() ? begin_.position() : 0;
        const int until = selection_->isChecked() ? end_.position() : int(text.size());
        QTextEdit::ExtraSelection hit{QTextCursor(doc),{}};
        hit.format.setBackground(QColor(242,181,51,96));
        auto it = pattern_.globalMatch(text,from);
        while (it.hasNext()) {
            const auto match = it.next();
            if (match.capturedEnd() > until) break;
            if (match.capturedLength() == 0) continue;
            if (positions_.size() >= 50000) {
                limited_ = true;
                break;
            }
            const Hit m{int(match.capturedStart()),int(match.capturedEnd())};
            positions_.append(m);
            if (highlights.size() < 2000) {
                hit.cursor.setPosition(m.start);
                hit.cursor.setPosition(m.end,QTextCursor::KeepAnchor);
                highlights.append(hit);
            }
        }
        count_->setText(tr("%1 处").arg(positions_.size()));
    }
    editor_->setExtraSelections(highlights);
    if (reveal) navigate(editor_->textCursor().selectionStart());
}

void SearchBar::step(bool backwards)
{
    const auto c=editor_->textCursor();
    navigate(backwards ? c.selectionStart() : c.selectionEnd(),backwards);
}

void SearchBar::previewChanged()
{
    if (editor_!=source_ && isVisible()) refresh(false);
}

void SearchBar::navigate(int from, bool previous)
{
    if (positions_.isEmpty()) return;
    const auto first = positions_.cbegin();
    auto it = std::lower_bound(first,positions_.cend(),from,[](const Hit &hit,int target) {
        return hit.start < target;
    });
    if (previous) it = (it == first ? positions_.cend() : it)-1;
    else if (it == positions_.cend()) it = first;
    match_ = QTextCursor(editor_->document());
    match_.setPosition(it->start);
    match_.setPosition(it->end,QTextCursor::KeepAnchor);
    editor_->setTextCursor(match_);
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
                ++i;
                if (i+1<format.size() && format[i+1].isDigit() && id > 0)
                    id = id*10+format[++i].digitValue();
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
    if (positions_.isEmpty() || editor_->isReadOnly()) return;
    if (all && limited_) {
        count_->setText(tr("请缩小范围"));
        return;
    }
    auto cursor = editor_->textCursor();
    const Hit current{cursor.selectionStart(),cursor.selectionEnd()};
    if (!all && std::none_of(positions_.cbegin(),positions_.cend(),[&](const Hit &h) {
            return h.start == current.start && h.end == current.end;
        })) {
        navigate(current.start);
        return;
    }
    const auto targets = all ? positions_ : QList<Hit>{current};
    const auto text = editor_->document()->toRawText().replace(QChar::ParagraphSeparator,'\n');
    const auto replacement = replacement_->text();
    editor_->setExtraSelections({});
    match_ = {};
    changing_ = true;
    cursor.beginEditBlock();
    for (auto it = targets.crbegin(); it != targets.crend(); ++it) {
        cursor.setPosition(it->start);
        cursor.setPosition(it->end,QTextCursor::KeepAnchor);
        if (regex_->isChecked()) {
            const auto match = pattern_.match(text,it->start,QRegularExpression::NormalMatch,
                QRegularExpression::AnchorAtOffsetMatchOption);
            cursor.insertText(substitute(replacement,match));
        } else cursor.insertText(replacement);
    }
    cursor.endEditBlock();
    changing_ = false;
    refresh(false);
    if (!all) navigate(cursor.position());
}
} // namespace inkk
