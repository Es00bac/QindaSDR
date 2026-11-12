// SPDX-License-Identifier: LGPL-3.0-or-later
#include "esp_plot.h"
#include <QPainter>
#include <QPainterPath>
#include <algorithm>
#include <cmath>
EspPlot::EspPlot(QQuickItem*parent):QQuickPaintedItem(parent){setAntialiasing(true);connect(this,&EspPlot::paletteChanged,this,[this]{update();});}
void EspPlot::setReceiver(EspSpectrum*r){
    if(m_receiver==r)return;
    if(m_receiver)disconnect(m_receiver,nullptr,this,nullptr);
    m_receiver=r;
    if(r){connect(r,&EspSpectrum::changed,this,[this]{update();});connect(r,&EspSpectrum::spectrumFrame,this,&EspPlot::frame);
        connect(r,&EspSpectrum::resetPlot,this,[this]{m_bins.clear();m_waterfall=QImage();update();});if(!r->bins().isEmpty())frame(r->bins());}
    emit receiverChanged();update();
}
void EspPlot::frame(const QVector<double>&bins){
    if(bins.isEmpty())return;
    m_bins=bins;
    if(m_waterfall.width()!=bins.size()){m_waterfall=QImage(bins.size(),400,QImage::Format_RGB32);m_waterfall.fill(m_background);}
    const auto prior=m_waterfall.copy(0,0,bins.size(),399);QPainter painter(&m_waterfall);painter.drawImage(0,1,prior);painter.end();
    auto sorted=bins;std::nth_element(sorted.begin(),sorted.begin()+sorted.size()/5,sorted.end());m_floor=m_floor*.95+sorted[sorted.size()/5]*.05;
    auto row=reinterpret_cast<QRgb*>(m_waterfall.scanLine(0));for(int i=0;i<bins.size();++i){const auto v=std::clamp((bins[i]-m_floor+2)/45.0,0.0,1.0);row[i]=QColor::fromHsvF(.69-v*.6,.82,.07+.93*std::pow(v,.8)).rgb();}update();
}
void EspPlot::paint(QPainter*p){
    p->fillRect(boundingRect(),m_background);if(!m_receiver)return;
    QFont f=p->font();f.setPixelSize(11);p->setFont(f);
    const QRectF plot(48,26,std::max(1.0,width()-68),std::max(1.0,height()*.30));
    const QRectF water(plot.left(),plot.bottom()+30,plot.width(),std::max(1.0,height()-plot.bottom()-56));
    if(!m_waterfall.isNull())p->drawImage(water,m_waterfall);
    for(int db=-80;db<=0;db+=20){double y=plot.top()-db/90.0*plot.height();p->setPen(m_grid);p->drawLine(QPointF(plot.left(),y),QPointF(plot.right(),y));p->setPen(m_foreground);p->drawText(QRectF(0,y-8,42,16),Qt::AlignRight|Qt::AlignVCenter,QString::number(db));}
    for(int i=0;i<=4;++i){double x=plot.left()+plot.width()*i/4;p->setPen(m_grid);p->drawLine(QPointF(x,plot.top()),QPointF(x,water.bottom()));p->setPen(m_foreground);p->drawText(QRectF(x-35,plot.bottom()+4,70,20),Qt::AlignCenter,QString::number(m_receiver->frequency()+(i/4.0-.5)*m_receiver->sampleRate()/1e6,'f',1));}
    p->setPen(m_foreground);p->drawText(QPointF(plot.left(),16),"ESP32-S3 · RAW RADIO SPECTRUM / relative dBFS");
    p->drawText(QRectF(plot.left(),height()-22,plot.width(),18),Qt::AlignRight,"MHz · newest at top · display updates up to 10 times/sec");
    if(m_bins.isEmpty()){p->drawText(water.adjusted(16,0,-16,0),Qt::AlignCenter|Qt::TextWordWrap,m_receiver->status());return;}
    QPainterPath line;for(int i=0;i<m_bins.size();++i){double x=plot.left()+i*plot.width()/(m_bins.size()-1);double y=plot.top()-std::clamp(m_bins[i],-90.0,0.0)/90*plot.height();if(!i)line.moveTo(x,y);else line.lineTo(x,y);}
    p->setPen(QPen(m_accent,1.3));p->drawPath(line);
    if(!m_receiver->running()){p->fillRect(QRectF(water.left(),water.top(),water.width(),24),m_background);p->setPen(m_foreground);p->drawText(water.adjusted(8,0,-8,0),Qt::AlignTop|Qt::AlignLeft,"Stopped · retained spectrum and history");}
}
