#include "textmetrics.h"

#include <QChar>
#include <algorithm>

namespace inkk {

int characterCount(QStringView text)
{
    return int(text.size()-std::count_if(text.cbegin(),text.cend(),[](QChar c){return c.isLowSurrogate();}));
}

int columnOffset(QStringView text,int column)
{
    int at=0;
    while (column>1 && at<text.size()) {
        if (text.at(at).isHighSurrogate() && at+1<text.size() && text.at(at+1).isLowSurrogate())
            ++at;
        ++at;
        --column;
    }
    return at;
}

TextMetrics measureText(QStringView text)
{
    TextMetrics result;
    bool word=false,paragraph=false,hasText=false;
    for (qsizetype i=0;i<text.size();++i) {
        const auto ch=text.at(i);
        char32_t cp=ch.unicode();
        if (ch.isHighSurrogate() && i+1<text.size() && text.at(i+1).isLowSurrogate())
            cp=QChar::surrogateToUcs4(ch,text.at(++i));
        ++result.characters;
        if (cp=='\n' || cp==QChar::ParagraphSeparator) {
            ++result.lines;
            if (!hasText) paragraph=false;
            hasText=false;
        }
        if (QChar::isSpace(cp)) {
            word=false;
            continue;
        }
        if (!paragraph) ++result.paragraphs;
        hasText=paragraph=true;
        ++result.nonSpace;
        if (QChar::isMark(cp)) continue;
        const auto script=cp<128 ? QChar::Script_Latin : QChar::script(cp);
        const bool east=script==QChar::Script_Han || script==QChar::Script_Hiragana ||
            script==QChar::Script_Katakana || script==QChar::Script_Hangul;
        const bool letter=QChar::isLetterOrNumber(cp);
        if (east || (!word && letter)) ++result.words;
        word=!east && letter;
    }
    return result;
}

} // namespace inkk
