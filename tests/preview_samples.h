#pragma once

#include "export/export.h"
#include "formula_tables.h"
#include "documents/package.h"
#include <QFile>
#include <QPainter>
#include <QPdfWriter>

namespace samples {
inline bool write(const QString &path,const QByteArray &data)
{
    QFile output(path);
    return output.open(QIODevice::WriteOnly) && output.write(data)==data.size() && output.flush();
}

inline QByteArray lecture(const inkk::WritingStyle &style)
{
    return inkk::wordFile(inkk::compose(QStringLiteral(
        "# 工程经济学复习笔记\n\n"
        "## 名义利率与有效利率\n\n"
        "名义年利率为 **12%** 时，计息周期越短，有效年利率越高。"
        "计算前，先将年利率换算成每个计息周期的利率。\n\n")
        +rates+QStringLiteral("\n\n## 资金的时间价值\n\n"
        "先确定现金流发生的时间，再根据已知量选择对应的换算公式。\n\n")+conversions,
        {},style));
}

inline QByteArray spreadsheet()
{
    inkk::Package book;
    book.add("xl/workbook.xml",R"(<workbook xmlns="urn:sheet"><sheets><sheet name="还款计划"/></sheets></workbook>)");
    book.add("xl/sharedStrings.xml",R"(<sst xmlns="urn:sheet"><si><t>期数</t></si><si><r><t>本金</t></r></si></sst>)");
    book.add("xl/worksheets/sheet1.xml",R"(<worksheet xmlns="urn:sheet"><sheetData>
        <row><c r="A1" t="s"><v>0</v></c><c r="B1" t="s"><v>1</v></c><c r="C1" t="inlineStr"><is><t>备注</t></is></c></row>
        <row><c r="A2"><v>1</v></c><c r="B2"><v>12000</v></c><c r="C2" t="inlineStr"><is><t>首次还款</t></is></c></row>
        <row><c r="A3"><v>2</v></c><c r="C3" t="inlineStr"><is><t>&lt;更新&gt;</t></is></c></row>
        </sheetData></worksheet>)");
    return book.finish();
}

inline QByteArray slides()
{
    inkk::Package deck;
    deck.add("ppt/presentation.xml","<presentation/>");
    for (const int n:{10,2,1}) {
        deck.add(QString("ppt/slides/slide%1.xml").arg(n),
                 QString(R"(<p:sld xmlns:p="urn:presentation" xmlns:a="urn:drawing"><a:p><a:r><a:t>课程 %1 讲义</a:t></a:r></a:p></p:sld>)").arg(n).toUtf8());
    }
    return deck.finish();
}

inline QByteArray materials()
{
    inkk::Package package;
    package.add("历年试题/计算题.md","# 利率");
    package.add("历年试题/选择题.txt","初始投资");
    package.add("复习提纲.md","复习提纲");
    return package.finish();
}

inline bool pdf(const QString &path)
{
    QPdfWriter writer(path);
    writer.setResolution(96);
    writer.setPageSize(QPageSize(QPageSize::A4));
    QPainter painter(&writer);
    if (!painter.isActive()) return false;
    for (int i=0;i<2;++i) {
        if (i && !writer.newPage()) return false;
        const QColor tint(i ? "#256252" : "#356097");
        painter.fillRect(52,64,writer.width()-104,6,tint);
        auto font=inkk::interfaceFont({},31);
        font.setBold(true);
        painter.setFont(font);
        painter.setPen(QColor("#273343"));
        painter.drawText(52,137,i ? "第二周   现金流量分析" : "第一周   资金的时间价值");
        painter.setFont(inkk::interfaceFont({},20));
        painter.setPen(tint);
        painter.drawText(52,190,"工程经济学  /  课程安排");
        for (int j=0;j<4;++j) {
            const QStringList lessons=i ? QStringList{"绘制现金流量图","确定折现率","计算净现值","课堂讨论"}
                                        : QStringList{"资金的等值计算","名义利率与有效利率","现值与终值的换算","课后练习"};
            painter.setPen(QColor("#273343"));
            painter.drawText(54,278+j*74,QString("0%1      %2").arg(j+1).arg(lessons[j]));
            painter.setPen(QColor("#c4cbd5"));
            painter.drawLine(52,301+j*74,writer.width()-52,301+j*74);
        }
    }
    return painter.end();
}
} // namespace samples
