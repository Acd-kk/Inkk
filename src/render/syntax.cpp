#include "textstyle.h"

#include <QSet>
#include <QStringView>

namespace inkk {
namespace {
enum class Token { Comment, String, Number, Keyword, Function };
enum class Syntax { C, JavaScript, Python, Shell, PowerShell, Data, Json,
                    Css, Xml, Sql, Lua, Script, Haskell, Diff, Tex, Plain };

Syntax languageOf(QString id)
{
    id=id.toLower().section(' ',0,0);
    if (id=="txt" || id=="plaintext" || id=="text" || id=="plain") return Syntax::Plain;
    if (id=="py" || id=="python" || id=="python3") return Syntax::Python;
    if (id=="sh" || id=="bash" || id=="zsh" || id=="shell" || id=="fish") return Syntax::Shell;
    if (id=="ps1" || id=="powershell" || id=="pwsh") return Syntax::PowerShell;
    if (id=="yaml" || id=="yml" || id=="toml" || id=="ini" || id=="conf") return Syntax::Data;
    if (id=="json" || id=="json5" || id=="jsonc") return Syntax::Json;
    if (id=="xml" || id=="html" || id=="svg" || id=="xhtml" || id=="vue") return Syntax::Xml;
    if (id=="css" || id=="scss" || id=="less") return Syntax::Css;
    if (id=="js" || id=="javascript" || id=="ts" || id=="typescript" || id=="jsx" || id=="tsx") return Syntax::JavaScript;
    if (id.endsWith("sql") || id=="sqlite" || id=="postgres") return Syntax::Sql;
    if (id=="lua") return Syntax::Lua;
    if (id=="hs" || id=="haskell") return Syntax::Haskell;
    if (id=="rb" || id=="r" || id=="ruby" || id=="perl" || id=="pl" || id=="julia") return Syntax::Script;
    if (id=="diff" || id=="patch") return Syntax::Diff;
    if (id=="latex" || id=="tex" || id=="math") return Syntax::Tex;
    return Syntax::C;
}

QSet<QString> words(QStringView section)
{
    const auto list=section.toString().split(' ',Qt::SkipEmptyParts);
    return {list.cbegin(),list.cend()};
}

bool keyword(const QString &word,Syntax syntax)
{
    static const auto sql=words(u"select distinct all where from count join left outer inner right cross union insert update delete returning into create alter drop table index order by group having limit offset use as asc desc on with case when then else end if exists between null true false not like in is values set primary key default varchar int boolean sum min max avg cast and or over partition begin commit rollback");
    static const auto shell=words(u"if then else elif fi case esac for do done while until function return local export break continue echo printf sudo shift in set alias readonly declare source true false exit");
    static const auto powershell=words(u"if elseif else switch for foreach while until do in return begin process end filter function class param try catch throw finally trap break continue exit true false null");
    static const auto python=words(u"and as assert async await break case class continue def del elif else except False finally for from global if import in is lambda match None nonlocal not or pass raise return True try while with yield");
    static const auto js=words(u"abstract as async await boolean break case catch class const constructor continue debugger declare default delete do else enum export extends false finally for from function if implements import in instanceof interface keyof let new null number of private protected public readonly return satisfies static string super switch this throw true try type typeof undefined var void while yield");
    static const auto control=words(u"abstract alignas alignof and as asm assert async auto await bool boolean break byte case catch char class concept const consteval constexpr constinit const_cast continue co_await co_return co_yield crate decltype default def defer delegate delete do double dyn else end enum explicit export extends extern false final finally float fn for foreach friend func function go goto if impl implements import in include inline instanceof int interface internal is lambda let long match mod module move mut mutable namespace native new nil noexcept None not null nullptr of operator or out override package partial pass private protected protocol pub public raise range readonly ref register reinterpret_cast requires return sealed select self short signed sizeof static static_assert static_cast string struct super switch synchronized template this throw throws trait true try type typedef typename typeof union unsafe unsigned use using val var virtual void volatile when where while with yield");
    switch (syntax) {
    case Syntax::Sql: return sql.contains(word.toLower());
    case Syntax::Shell: return shell.contains(word);
    case Syntax::PowerShell: return powershell.contains(word.toLower());
    case Syntax::Python: return python.contains(word);
    case Syntax::JavaScript: return js.contains(word);
    case Syntax::Json: case Syntax::Data: return word=="true" || word=="false" || word=="null";
    case Syntax::Xml: case Syntax::Css: case Syntax::Tex: return false;
    default: return control.contains(word);
    }
}

QColor tokenColor(Token token,const Theme &t)
{
    switch (token) {
    case Token::Comment: return t.subtle;
    case Token::String: return QColor(t.dark ? "#8bdbac" : "#126c51");
    case Token::Number: return QColor(t.dark ? "#ffbb85" : "#a34916");
    case Token::Keyword: return t.accent;
    case Token::Function: return QColor(t.dark ? "#7ecbff" : "#235e9c");
    }
    return t.ink;
}

QStringView terminator(CodeState state)
{
    switch (state) {
    case CodeState::Comment: return u"*/";
    case CodeState::Xml: return u"-->";
    case CodeState::PowerShell: return u"#>";
    case CodeState::Lua: return u"]]";
    case CodeState::Haskell: return u"-}";
    case CodeState::Single: return u"'''";
    case CodeState::Double: return u"\"\"\"";
    case CodeState::Template: return u"\x60";
    default: return {};
    }
}

} // namespace

FormatList codeFormats(const QString &line, const QString &language, const WritingStyle &s, CodeState *state)
{
    const int n=int(line.size());
    const auto syntax=languageOf(language);
    if (line.size()>12000 || syntax==Syntax::Plain) return {};
    FormatList ranges;
    auto add=[&](int start,int end,Token token) {
        if (end<=start) return;
        QTextCharFormat format;
        format.setForeground(tokenColor(token,s.colors));
        ranges.append({start,end-start,format});
    };
    if (syntax==Syntax::Diff) {
        if (line.startsWith("@@") || line.startsWith("diff ")) add(0,n,Token::Keyword);
        else if (line.startsWith('+')) add(0,n,Token::String);
        else if (line.startsWith('-')) add(0,n,Token::Number);
        return ranges;
    }
    const bool xml=syntax==Syntax::Xml;
    const bool hash=syntax==Syntax::Shell || syntax==Syntax::PowerShell || syntax==Syntax::Data ||
                    syntax==Syntax::Python || syntax==Syntax::Script;
    const bool cstyle=syntax==Syntax::C || syntax==Syntax::JavaScript || syntax==Syntax::Json;
    const bool dash=syntax==Syntax::Sql || syntax==Syntax::Lua || syntax==Syntax::Haskell;
    const bool backtick=syntax==Syntax::JavaScript || syntax==Syntax::C;
    auto current=state?*state:CodeState::None;
    int i=0;
    while (i<n) {
        const auto rest=QStringView(line).mid(i);
        const int start=i;
        const auto c=line.at(i);
        if (current==CodeState::None) {
            if (c.isSpace()) {++i;continue;}
            if ((cstyle || syntax==Syntax::Css || syntax==Syntax::Sql) && rest.startsWith(u"/*"))
                {current=CodeState::Comment;i+=2;}
            else if (xml && rest.startsWith(u"<!--")) {current=CodeState::Xml;i+=4;}
            else if (syntax==Syntax::PowerShell && rest.startsWith(u"<#")) {current=CodeState::PowerShell;i+=2;}
            else if (syntax==Syntax::Lua && rest.startsWith(u"--[[")) {current=CodeState::Lua;i+=4;}
            else if (syntax==Syntax::Haskell && rest.startsWith(u"{-")) {current=CodeState::Haskell;i+=2;}
            else if (syntax==Syntax::Python || syntax==Syntax::Data || syntax==Syntax::C) {
                if (rest.startsWith(u"\"\"\"")) { current=CodeState::Double;i+=3; }
                else if (rest.startsWith(u"'''")) { current=CodeState::Single;i+=3; }
            }
            if (backtick && c=='\x60') {current=CodeState::Template;++i;}
        }
        if (current!=CodeState::None) {
            const bool quoted=current==CodeState::Double || current==CodeState::Single || current==CodeState::Template;
            const auto stop=terminator(current);
            while (i<n) {
                if (quoted && line.at(i)=='\\') { i=qMin(n,i+2);continue; }
                if (QStringView(line).mid(i).startsWith(stop)) {
                    i+=int(stop.size());
                    current=CodeState::None;
                    break;
                }
                ++i;
            }
            add(start,i,quoted?Token::String:Token::Comment);
            continue;
        }
        if ((hash && c=='#') || (dash && rest.startsWith(u"--")) || (cstyle && rest.startsWith(u"//")) ||
            (syntax==Syntax::Tex && c=='%') || (language=="ini" && c==';')) {
            add(start,n,Token::Comment);
            break;
        }
        if (c=='"' || c=='\'' || (!backtick && c=='\x60')) {
            ++i;
            while (i<n) {
                const auto v=line.at(i++);
                if (v=='\\' && i<n) ++i;
                else if (v==c) {
                    if (syntax==Syntax::Sql && i<n && line.at(i)==c) {++i;continue;}
                    break;
                }
            }
            int next=i;
            while (next<n && line.at(next).isSpace()) ++next;
            const bool key=syntax==Syntax::Json && next<n && line.at(next)==':';
            add(start,i,key?Token::Function:Token::String);
            continue;
        }
        if (c.isDigit()) {
            ++i;
            while (i<n && (line.at(i).isLetterOrNumber() || line.at(i)=='.' || line.at(i)=='_' ||
                   ((line.at(i)=='+' || line.at(i)=='-') && line.at(i-1).toLower()=='e'))) ++i;
            add(start,i,Token::Number);
            continue;
        }
        const bool variable=c=='$' && (syntax==Syntax::PowerShell || syntax==Syntax::Shell || syntax==Syntax::Script);
        if (c.isLetter() || c=='_' || variable || (syntax==Syntax::Tex && c=='\\')) {
            ++i;
            while (i<n && (line.at(i).isLetterOrNumber() || line.at(i)=='_' ||
                   ((xml || syntax==Syntax::Css || syntax==Syntax::PowerShell || syntax==Syntax::Data) && line.at(i)=='-'))) ++i;
            int next=i;
            while (next<n && line.at(next).isSpace()) ++next;
            const auto trailing=next<n?line.at(next):QChar();
            const auto word=line.mid(start,i-start);
            if (variable || (syntax==Syntax::Tex && c=='\\') ||
                (xml && start && (line.at(start-1)=='<' || line.at(start-1)=='/')) ||
                keyword(word,syntax)) add(start,i,Token::Keyword);
            else if (trailing=='(' || (xml && trailing=='=') ||
                     (syntax==Syntax::Data && (trailing==':' || trailing=='=')) ||
                     (syntax==Syntax::Css && trailing==':') ||
                     (syntax==Syntax::PowerShell && word.contains('-'))) add(start,i,Token::Function);
            continue;
        }
        ++i;
    }
    if (state) *state=current;
    return ranges;
}

} // namespace inkk
