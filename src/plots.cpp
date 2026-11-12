// SPDX-License-Identifier: LGPL-3.0-or-later
#include "plots.h"
#include "dsp.h"
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QWheelEvent>
#include <cmath>
#include <numbers>
#include <algorithm>
RadioPlot::RadioPlot(QQuickItem *parent):QQuickPaintedItem(parent) {
    setAntialiasing(true);setAcceptedMouseButtons(Qt::LeftButton);
    connect(this,&RadioPlot::paletteChanged,this,[this]{update();});
}
void RadioPlot::setReceiver(Receiver *receiver) {
    if(m_receiver==receiver)return;
    if(m_receiver)disconnect(m_receiver,nullptr,this,nullptr);
    m_receiver=receiver;
    if(receiver) {
        connect(receiver,&Receiver::changed,this,[this]{update();});
        connect(receiver,&Receiver::resetPlot,this,[this]{m_bins.clear();m_waterfall=QImage();m_zoom=1;m_colorFloor=-120;update();});
        connect(receiver,&Receiver::spectrumFrame,this,[this](const QVector<double>&bins){
            m_bins=bins;
            if(m_waterfall.isNull()) {
                m_waterfall=QImage(Sdr::fftSize,480,QImage::Format_RGB32);
                m_waterfall.fill(m_background);
            }
            // Raster history is signal content; the colormap encodes relative FFT power.
            auto prior=m_waterfall.copy(0,0,Sdr::fftSize,479);
            QPainter p(&m_waterfall);p.drawImage(0,1,prior);p.end();
            auto *row=reinterpret_cast<QRgb*>(m_waterfall.scanLine(0));
            auto sorted=bins;
            const int percentile=sorted.size()/5;
            std::nth_element(sorted.begin(),sorted.begin()+percentile,sorted.end());
            m_colorFloor=m_colorFloor<=-120?sorted[percentile]:m_colorFloor*0.95+sorted[percentile]*0.05;
            for(int i=0;i<bins.size();++i) {
                const double v=std::clamp((bins[i]-m_colorFloor+3)/35,0.0,1.0);
                row[i]=QColor::fromHsvF(0.69-v*0.60,0.82,0.08+0.92*std::pow(v,0.8)).rgb();
            }
            update();
        });
    }
    emit receiverChanged();update();
}
void RadioPlot::paint(QPainter*p) {
    p->fillRect(boundingRect(),m_background);
    if(!m_receiver)return;
    p->setRenderHint(QPainter::Antialiasing);
    if(m_receiver->mode()=="sky")paintSky(p);else paintSpectrum(p);
}
void RadioPlot::paintSpectrum(QPainter*p) {
    const QRectF plot(54,25,std::max(1.0,width()-76),std::max(1.0,height()*0.34));
    QFont font=p->font();font.setPixelSize(11);p->setFont(font);
    for(int db=-100;db<=0;db+=20) {
        double y=plot.top()-db/100.0*plot.height();
        p->setPen(m_grid);p->drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));
        p->setPen(m_foreground);p->drawText(QRectF(0,y-8,46,16),Qt::AlignRight|Qt::AlignVCenter,QString::number(db));
    }
    const QRectF waterfall(plot.left(),plot.bottom()+34,plot.width(),std::max(1.0,height()-plot.bottom()-58));
    if(!m_waterfall.isNull())p->drawImage(waterfall,m_waterfall);
    for(int i=0;i<=8;++i) {
        double x=plot.left()+i*plot.width()/8;
        p->setPen(m_grid);p->drawLine(QPointF(x,plot.top()),QPointF(x,waterfall.bottom()));
        p->setPen(m_foreground);
        const double f=m_receiver->frequency()+(i/8.0-0.5)*Sdr::sampleRate/1e6;
        p->drawText(QRectF(x-38,plot.bottom()+6,76,20),Qt::AlignCenter,QString::number(f,'f',3));
    }
    p->setPen(m_foreground);p->drawText(QPointF(plot.left(),17),"FFT POWER / dBFS");
    p->drawText(QRectF(plot.left(),height()-23,plot.width(),18),Qt::AlignRight,"MHz  ·  auto contrast  ·  newest at top  ·  history ≈ 38 seconds");
    if(m_bins.isEmpty()) {
        p->drawText(waterfall,Qt::AlignCenter,"Waiting for I/Q samples from the receiver");return;
    }
    QPainterPath line;
    for(int i=0;i<m_bins.size();++i) {
        double x=plot.left()+double(i)/(m_bins.size()-1)*plot.width();
        double y=plot.top()-std::clamp(m_bins[i],-100.0,0.0)/100*plot.height();
        if(i==0)line.moveTo(x,y);else line.lineTo(x,y);
    }
    p->setPen(QPen(m_accent,1.3));p->drawPath(line);
    line.lineTo(plot.bottomRight());line.lineTo(plot.bottomLeft());line.closeSubpath();
    QColor fill=m_accent;fill.setAlpha(25);p->fillPath(line,fill);
}
void RadioPlot::paintSky(QPainter*p) {
    m_targets.clear();
    const QRectF area(50,45,std::max(1.0,width()-100),std::max(1.0,height()-110));
    QFont font=p->font();font.setPixelSize(11);p->setFont(font);
    QList<Aircraft> aircraft;
    double lat=0,sinLon=0,cosLon=0;
    for(const auto&a:m_receiver->store().aircraft())if(a.position){
        aircraft.append(a);lat+=a.lat;
        sinLon+=std::sin(a.lon*std::numbers::pi/180);cosLon+=std::cos(a.lon*std::numbers::pi/180);
    }
    if(!aircraft.isEmpty())lat/=aircraft.size();
    const double lon=std::atan2(sinLon,cosLon)*180/std::numbers::pi;
    const double cosLat=std::max(0.05,std::cos(lat*std::numbers::pi/180));
    auto project=[&](QPointF point){return QPointF(std::remainder(point.x()-lon,360.0)*cosLat*60,-(point.y()-lat)*60);};
    double spanX=20,spanY=20;
    for(const auto&a:aircraft){auto xy=project({a.lon,a.lat});spanX=std::max(spanX,std::abs(xy.x())*1.4);spanY=std::max(spanY,std::abs(xy.y())*1.4);}
    const double scale=std::min(area.width()/(2*spanX),area.height()/(2*spanY))*m_zoom;
    auto screen=[&](QPointF point){return area.center()+project(point)*scale;};
    double step=std::pow(10.0,std::floor(std::log10(std::max(0.001,100/scale))));
    if(step*scale<45)step*=5;
    p->setPen(m_grid);
    for(double x=std::fmod(area.center().x(),step*scale);x<width();x+=step*scale)
        p->drawLine(QPointF(x,25),QPointF(x,height()-38));
    for(double y=std::fmod(area.center().y(),step*scale);y<height()-38;y+=step*scale)
        p->drawLine(QPointF(20,y),QPointF(width()-20,y));
    p->setPen(m_foreground);p->drawText(QRectF(width()-55,12,30,25),Qt::AlignCenter,"N ↑");
    p->drawText(QPointF(24,23),"DIRECT FROM YOUR ANTENNA");
    if(aircraft.isEmpty()) {
        p->setPen(m_accent);
        for(int i=1;i<=3;++i)p->drawEllipse(area.center(),i*35,i*35);
        p->setPen(m_foreground);
        p->drawText(QRectF(30,area.center().y()+125,width()-60,58),Qt::AlignHCenter|Qt::TextWordWrap,
            "Waiting for a complete position broadcast\nDetected aircraft appear in the list as messages arrive.");
    }
    p->save();p->setClipRect(QRectF(20,30,width()-40,height()-70));
    for(const auto&a:aircraft) {
        const bool selected=a.hex==m_receiver->selected();
        QColor color=m_accent;color.setAlphaF(a.seen>15?0.4:1.0);
        QPainterPath trail;
        for(int i=0;i<a.trail.size();++i){auto xy=screen(a.trail[i]);if(i==0)trail.moveTo(xy);else trail.lineTo(xy);}
        QColor faded=color;faded.setAlphaF(selected?0.65:0.3);
        p->setPen(QPen(faded,selected?2:1));p->drawPath(trail);
        auto xy=screen({a.lon,a.lat});m_targets.insert(a.hex,xy);
        if(selected){p->setPen(QPen(color,1));p->setBrush(Qt::NoBrush);p->drawEllipse(xy,17,17);}
        p->save();p->translate(xy);p->rotate(a.hasTrack?a.track:0);
        QPolygonF plane;plane<<QPointF(0,-10)<<QPointF(3,-2)<<QPointF(10,4)<<QPointF(10,6)<<QPointF(2,3)<<QPointF(2,8)<<QPointF(5,10)<<QPointF(-5,10)<<QPointF(-2,8)<<QPointF(-2,3)<<QPointF(-10,6)<<QPointF(-10,4)<<QPointF(-3,-2);
        p->setPen(Qt::NoPen);p->setBrush(color);p->drawPolygon(plane);p->restore();
        QString label=a.flight.isEmpty()?a.hex.toUpper():a.flight;
        QString altitude=a.altitude.isValid()?a.altitude.toString()+" ft":"Altitude —";
        const double labelX=xy.x()>width()-150?xy.x()-140:xy.x()+22;
        QRectF rect(labelX,xy.y()-22,120,44);
        QColor bg=m_background;bg.setAlpha(230);p->fillRect(rect,bg);
        p->setPen(color);p->drawText(rect.adjusted(4,0,0,-20),Qt::AlignVCenter,label);
        p->setPen(m_foreground);p->drawText(rect.adjusted(4,22,0,0),Qt::AlignVCenter,altitude);
    }
    p->restore();
    p->setPen(m_foreground);
    p->drawLine(QPointF(24,height()-25),QPointF(24+step*scale,height()-25));
    p->drawText(QPointF(24,height()-31),QString::number(step,'g',3)+" NM");
    const QString footer=aircraft.isEmpty()?"Position plots appear only after decoding latitude and longitude"
        :QString("Auto-centered %1°, %2°  ·  wheel to zoom  ·  click aircraft").arg(lat,0,'f',3).arg(lon,0,'f',3);
    p->drawText(QRectF(130,height()-32,width()-150,24),Qt::AlignRight|Qt::AlignVCenter,footer);
}
void RadioPlot::mousePressEvent(QMouseEvent*event) {
    if(!m_receiver)return;
    if(m_receiver->mode()=="sky") {
        double distance=28;QString hex;
        for(auto it=m_targets.begin();it!=m_targets.end();++it){double d=QLineF(event->position(),it.value()).length();if(d<distance){distance=d;hex=it.key();}}
        if(!hex.isEmpty())m_receiver->setSelected(hex);
    } else {
        const double ratio=(event->position().x()-54)/(width()-76);
        if(ratio>=0&&ratio<=1)m_receiver->tune(m_receiver->frequency()+(ratio-0.5)*Sdr::sampleRate/1e6);
    }
}
void RadioPlot::wheelEvent(QWheelEvent*event) {
    if(m_receiver&&m_receiver->mode()=="sky") {
        m_zoom=std::clamp(m_zoom*std::pow(1.001,event->angleDelta().y()),0.3,12.0);update();event->accept();
    }
}
