// SPDX-License-Identifier: LGPL-3.0-or-later
#include "aircraft_map.h"
#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QQuickWindow>
#include <QSettings>
#include <cmath>
#include <numbers>
#include <algorithm>
AircraftMap::AircraftMap(QQuickItem*parent):GeographicMapCanvas(parent){
    setZoomLevel(9);setClip(true);
    m_saveCamera.setSingleShot(true);m_saveCamera.setInterval(700);
    m_refresh.setSingleShot(true);m_refresh.setInterval(80);
    connect(&m_refresh,&QTimer::timeout,this,&AircraftMap::refreshTiles);
    connect(this,&GeographicMapCanvas::viewportChanged,this,[this]{m_refresh.start();m_saveCamera.start();update();});
    connect(&m_tiles,&MapTiles::changed,this,[this]{update();emit mapStatusChanged();});
    connect(this,&AircraftMap::paletteChanged,this,[this]{update();});
    connect(&m_saveCamera,&QTimer::timeout,this,[this]{
        if(!m_viewReady||!m_settings||m_settings->testing())return;
        QSettings s;s.setValue("map/cameraSet",true);s.setValue("map/cameraLat",centerLatitude());
        s.setValue("map/cameraLon",centerLongitude());s.setValue("map/cameraZoom",zoomLevel());
    });
    connect(this,&QQuickItem::windowChanged,this,[this](QQuickWindow*w){
        if(w)connect(w,&QWindow::visibilityChanged,this,[this]{m_refresh.start();});
        m_refresh.start();
    });
}
void AircraftMap::setReceiver(Receiver*value){
    if(m_receiver==value)return;
    if(m_receiver)disconnect(m_receiver,nullptr,this,nullptr);
    m_receiver=value;
    if(value)connect(value,&Receiver::changed,this,&AircraftMap::receiverUpdate);
    emit receiverChanged();receiverUpdate();
}
void AircraftMap::setSettings(MapSettings*value){
    if(m_settings==value)return;
    if(m_settings)disconnect(m_settings,nullptr,this,nullptr);
    m_settings=value;
    if(value){
        connect(value,&MapSettings::changed,this,[this]{m_refresh.start();update();});
        connect(value,&MapSettings::locationChanged,this,&AircraftMap::centerReceiver);
        QSettings s;
        const double lat=s.value("map/cameraLat",0).toDouble(),lon=s.value("map/cameraLon",0).toDouble();
        if(!value->testing()&&s.value("map/cameraSet",false).toBool()&&Geo::valid(lat,lon)){
            setCenterLatitude(lat);setCenterLongitude(lon);setZoomLevel(s.value("map/cameraZoom",9).toDouble());m_viewReady=true;
        }else if(value->configured())centerReceiver();
    }
    emit settingsChanged();receiverUpdate();
}
void AircraftMap::receiverUpdate(){
    if(!m_viewReady&&m_receiver&&m_settings){
        if(m_settings->configured())centerReceiver();
        else if(m_receiver->located()>0)fitAircraft();
    }
    update();emit mapStatusChanged();
}
void AircraftMap::centerReceiver(){
    if(!m_settings||!m_settings->configured())return;
    m_viewReady=true;setCenterLatitude(m_settings->latitude());setCenterLongitude(m_settings->longitude());m_refresh.start();update();
}
void AircraftMap::fitAircraft(){
    QList<QPointF>points;
    if(m_settings&&m_settings->configured())points.append(m_settings->location());
    if(m_receiver)for(const auto&a:m_receiver->store().aircraft())if(a.position)points.append({a.lon,a.lat});
    if(points.isEmpty())return;
    double anchor=Geo::mercator(points.first()).x(),xmin=anchor,xmax=anchor,ymin=1,ymax=0;
    for(const auto&p:points){auto w=Geo::mercator(p);double x=anchor+std::remainder(w.x()-anchor,1.0);xmin=std::min(xmin,x);xmax=std::max(xmax,x);ymin=std::min(ymin,w.y());ymax=std::max(ymax,w.y());}
    auto center=Geo::unproject({(xmin+xmax)/2,(ymin+ymax)/2});
    m_viewReady=true;setCenterLongitude(center.x());setCenterLatitude(center.y());
    const double scale=std::min(std::max(100.0,width()-150)/std::max(0.002,xmax-xmin),std::max(100.0,height()-150)/std::max(0.002,ymax-ymin));
    setZoomLevel(std::clamp(std::log2(scale/256),3.0,10.0));m_refresh.start();update();
}
QString AircraftMap::mapStatus()const{
    if(m_receiver&&!m_receiver->running())return "Receiver stopped · map and last positions retained";
    if(!m_viewReady)return "Set receiver location or wait for an aircraft position";
    return m_tiles.status();
}
void AircraftMap::geometryChange(const QRectF&now,const QRectF&before){GeographicMapCanvas::geometryChange(now,before);m_refresh.start();}
void AircraftMap::refreshTiles(){
    m_visible.clear();QSet<QString>keys;
    if(m_viewReady&&width()>0&&height()>0){
        const int z=int(std::floor(zoomLevel())),n=1<<z;
        const double side=256*std::pow(2.0,zoomLevel()-z);
        const auto center=Geo::mercator({centerLongitude(),centerLatitude()})*n;
        int left=int(std::floor(center.x()-width()/2/side)),right=int(std::floor(center.x()+width()/2/side));
        int top=std::max(0,int(std::floor(center.y()-height()/2/side))),bottom=std::min(n-1,int(std::floor(center.y()+height()/2/side)));
        if((right-left+1)*(bottom-top+1)<=256){
            for(int y=top;y<=bottom;++y)for(int x=left;x<=right;++x){
                const QString key=QString("%1/%2/%3").arg(z).arg((x%n+n)%n).arg(y);
                keys.insert(key);m_visible.append({key,{width()/2+(x-center.x())*side,height()/2+(y-center.y())*side,side,side}});
            }
        }
    }
    const bool visible=window()&&window()->isVisible()&&window()->visibility()!=QWindow::Minimized&&isVisible();
    m_tiles.setVisible(keys,m_settings&&m_settings->online()&&visible);update();emit mapStatusChanged();
}
QPointF AircraftMap::point(QPointF p)const{const auto s=screenPosition(p.x(),p.y());return {s.value("x").toDouble(),s.value("y").toDouble()};}
void AircraftMap::paint(QPainter*p){
    GeographicMapCanvas::paint(p);p->setRenderHint(QPainter::SmoothPixmapTransform);
    for(const auto&t:m_visible){auto image=m_tiles.image(t.key);if(!image.isNull())p->drawImage(t.rect,image);}
    p->setRenderHint(QPainter::Antialiasing);QFont font=p->font();font.setPixelSize(11);p->setFont(font);
    paintStation(p);paintTracks(p);
    if(!m_viewReady){p->setPen(m_foreground);p->drawText(boundingRect().adjusted(40,40,-40,-40),Qt::AlignCenter|Qt::TextWordWrap,mapStatus());}
    const double nmPerPixel=std::cos(centerLatitude()*std::numbers::pi/180)*40030228.88/1852/(256*std::pow(2.0,zoomLevel()));
    const double desired=100*nmPerPixel,base=std::pow(10.0,std::floor(std::log10(std::max(0.0001,desired))));
    const double nm=desired/base>=5?5*base:desired/base>=2?2*base:base;
    QRectF scale(14,height()-34,nm/nmPerPixel+14,25);p->fillRect(scale,m_labelBackground);p->setPen(m_foreground);
    p->drawText(scale.adjusted(7,0,0,-7),QString::number(nm,'g',3)+" NM");p->drawLine(QPointF(21,height()-15),QPointF(21+nm/nmPerPixel,height()-15));
}
void AircraftMap::paintStation(QPainter*p){
    if(!m_settings||!m_settings->configured())return;
    QColor rings=m_accent;rings.setAlpha(145);p->setPen(QPen(rings,1,Qt::DashLine));p->setBrush(Qt::NoBrush);
    for(double nm:{10,25,50}){
        QPainterPath path;
        for(int b=0;b<=360;b+=3){auto xy=point(Geo::destination(m_settings->location(),nm,b));if(b==0)path.moveTo(xy);else path.lineTo(xy);}
        p->drawPath(path);auto north=point(Geo::destination(m_settings->location(),nm,0));
        p->drawText(north+QPointF(5,-4),QString::number(nm)+" NM");
    }
    auto xy=point(m_settings->location());p->setPen(QPen(m_labelBackground,4));p->setBrush(m_accent);p->drawEllipse(xy,7,7);
    label(p,xy+QPointF(15,10),m_settings->label(),"SDR receiver");
}
void AircraftMap::label(QPainter*p,QPointF at,const QString&text,const QString&secondary){
    const double w=std::max(p->fontMetrics().horizontalAdvance(text),p->fontMetrics().horizontalAdvance(secondary))+14;
    if(at.x()+w>width())at.setX(at.x()-w-30);
    const QRectF box(at,QSizeF(w,secondary.isEmpty()?23:40));p->fillRect(box,m_labelBackground);
    p->setPen(m_accent);p->drawText(box.adjusted(7,2,-3,secondary.isEmpty()?0:-18),Qt::AlignVCenter,text);
    if(!secondary.isEmpty()){p->setPen(m_foreground);p->drawText(box.adjusted(7,20,-3,0),Qt::AlignVCenter,secondary);}
}
void AircraftMap::paintTracks(QPainter*p){
    m_targets.clear();if(!m_receiver)return;
    for(const auto&a:m_receiver->store().aircraft())if(a.position){
        const bool selected=a.hex==m_receiver->selected();QColor color=m_accent;color.setAlphaF(a.seen>15?0.45:1);
        p->setBrush(Qt::NoBrush);
        QPainterPath trail;QPointF last;
        for(int i=0;i<a.trail.size();++i){const auto xy=point(a.trail[i]);if(i==0||std::abs(xy.x()-last.x())>width())trail.moveTo(xy);else trail.lineTo(xy);last=xy;}
        p->setPen(QPen(m_labelBackground,selected?5:3));p->drawPath(trail);p->setPen(QPen(color,selected?2.5:1.5));p->drawPath(trail);
        auto xy=point({a.lon,a.lat});m_targets[a.hex]=xy;
        if(!boundingRect().adjusted(-80,-80,80,80).contains(xy))continue;
        if(selected){p->setPen(QPen(color,2));p->setBrush(Qt::NoBrush);p->drawEllipse(xy,18,18);}
        p->save();p->translate(xy);p->rotate(a.hasTrack?a.track:0);p->setPen(QPen(m_labelBackground,2));p->setBrush(color);
        if(a.hasTrack){QPolygonF plane;plane<<QPointF(0,-12)<<QPointF(3,-2)<<QPointF(11,5)<<QPointF(2,3)<<QPointF(2,9)<<QPointF(5,11)<<QPointF(-5,11)<<QPointF(-2,9)<<QPointF(-2,3)<<QPointF(-11,5)<<QPointF(-3,-2);p->drawPolygon(plane);}else p->drawEllipse(QPointF{},6,6);
        p->restore();label(p,xy+QPointF(22,-24),a.flight.isEmpty()?a.hex.toUpper():a.flight,a.altitudeLabel());
    }
}
void AircraftMap::mousePressEvent(QMouseEvent*event){m_press=event->position();GeographicMapCanvas::mousePressEvent(event);}
void AircraftMap::mouseReleaseEvent(QMouseEvent*event){
    GeographicMapCanvas::mouseReleaseEvent(event);
    if(!m_receiver||QLineF(m_press,event->position()).length()>4)return;
    double distance=28;QString chosen;
    for(auto it=m_targets.begin();it!=m_targets.end();++it){double d=QLineF(it.value(),event->position()).length();if(d<distance){distance=d;chosen=it.key();}}
    if(!chosen.isEmpty())m_receiver->setSelected(chosen);
}
