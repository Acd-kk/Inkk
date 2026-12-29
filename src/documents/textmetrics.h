#pragma once

#include <QStringView>

namespace inkk {

// User-facing characters and columns are Unicode code points. QTextCursor
// offsets remain UTF-16, so both directions share a single conversion here.
int characterCount(QStringView text);
int columnOffset(QStringView text,int column);

struct TextMetrics {
    int characters=0;
    int nonSpace=0;
    int words=0;
    int lines=1;
    int paragraphs=0;
    int readingMinutes() const { return (words+299)/300; }
};

TextMetrics measureText(QStringView text);

} // namespace inkk
