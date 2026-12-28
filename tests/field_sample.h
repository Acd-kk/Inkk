#pragma once

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRandomGenerator>
#include <cmath>

namespace samples {
// A self-contained local picture for exercising thumbnails and the writing
// surface without fetching external media or reading anyone's files.
inline QImage riverMorning()
{
    QImage art(1420,464,QImage::Format_RGB32);
    QPainter p(&art);
    p.setRenderHint(QPainter::Antialiasing);
    QLinearGradient sky(0,0,0,464);
    sky.setColorAt(0,QColor("#93b9c4"));
    sky.setColorAt(.36,QColor("#f5debc"));
    sky.setColorAt(.48,QColor("#ecbd8d"));
    sky.setColorAt(.5,QColor("#f1dec2"));
    sky.setColorAt(1,QColor("#81a7a7"));
    p.fillRect(art.rect(),sky);
    p.setPen(Qt::NoPen);
    p.setBrush(QColor("#fff2d1"));
    p.drawEllipse(QPoint(912,149),56,56);
    QRandomGenerator rng(226);
    auto hill=[&](QColor color,double y,double phase,double scale){
        QPainterPath path;
        path.moveTo(-5,230);
        double noise=0;
        for (int x=-5;x<1428;x+=2) {
            noise=noise*.78+rng.generateDouble()*2.4-1.2;
            const auto curve=std::sin(x*.006+phase)*.72+std::sin(x*.014-phase*1.4)*.18+
                             std::sin(x*.034+phase*.7)*.085+std::cos(x*.087)*.028;
            path.lineTo(x,y+scale*curve+noise);
        }
        path.lineTo(1427,230);
        p.fillPath(path,color);
    };
    hill("#a1ada6",152,4.32,61);
    hill("#799694",178,3.12,42);
    hill("#537779",200,5.13,27);
    p.setBrush(QColor("#405f64"));
    for (int i=0;i<88;++i) {
        const int x=rng.bounded(1430);
        p.drawRect(x,209+rng.bounded(18),rng.bounded(5,35),22);
    }
    for (int i=0;i<1350;++i) {
        const int x=rng.bounded(1420);
        const int y=rng.bounded(230,466);
        const int sheen=qAbs(x-912);
        const auto light=sheen<rng.bounded(180) ? QColor(255,239,199,161) :
            i%3 ? QColor(50,105,109,60) : QColor(255,251,232,92);
        p.fillRect(x,y,rng.bounded(3,34),1+(i%10==0),light);
    }
    const auto deep=QColor("#254951");
    p.setPen(Qt::NoPen);
    p.setBrush(deep);
    p.drawPolygon(QPolygon{{545,334},{755,334},{740,347},{564,347}});
    p.drawRoundedRect(593,301,115,37,3,3);
    p.drawRect(582,298,139,6);
    p.fillRect(637,269,6,33,deep);
    for (int x=600;x<702;x+=18) p.fillRect(x,308,11,16,QColor("#f5d0a3"));
    p.setPen(QPen(deep,3));
    p.drawLine(576,302,576,334);
    p.drawLine(723,302,723,334);
    p.drawLine(576,315,723,315);
    for (int i=0;i<30;++i) p.fillRect(567+rng.bounded(155),349+rng.bounded(28),rng.bounded(6,42),2,QColor(45,75,79,83));
    p.setPen(QPen(deep,3,Qt::SolidLine,Qt::RoundCap));
    for (QPointF at:QList<QPointF>{{716,91},{755,67},{798,89},{820,51}}) {
        QPainterPath bird;
        bird.moveTo(at+QPointF(-12,-4));
        bird.quadTo(at+QPointF(-4,-4),at+QPointF(0,3));
        bird.quadTo(at+QPointF(4,-2),at+QPointF(11,-1));
        p.drawPath(bird);
    }
    for (int i=0;i<380;++i) {
        const int x=rng.bounded(1420);
        const double h=qMax(0.,1.-qMin(x,1420-x)/360.)*rng.bounded(25,218);
        p.setPen(QPen(i%2 ? deep : QColor("#41696a"),rng.bounded(2,6)));
        p.drawLine(QPointF(x,466),QPointF(x-16+rng.bounded(42),462-h));
    }
    p.end();
    return art;
}
} // namespace samples
