// SPDX-License-Identifier: LGPL-3.0-or-later
#include "map_settings.h"
#include <QSettings>
#include <limits>
MapSettings::MapSettings(bool testing,QObject*parent):QObject(parent),m_testing(testing){
    if(testing){m_online=false;return;}
    QSettings s;m_configured=s.value("map/receiverSet",false).toBool();
    m_lat=s.value("map/receiverLat",0).toDouble();m_lon=s.value("map/receiverLon",0).toDouble();
    m_label=s.value("map/receiverLabel","Receiver").toString();m_online=s.value("map/online",true).toBool();
    if(!Geo::valid(m_lat,m_lon))m_configured=false;
}
bool MapSettings::setLocation(double lat,double lon,const QString&label){
    if(!Geo::valid(lat,lon)){m_error="Enter latitude −90 to 90 and longitude −180 to 180.";emit changed();return false;}
    m_lat=lat;m_lon=lon;m_configured=true;m_label=label.trimmed().left(80);
    if(m_label.isEmpty())m_label="Receiver";
    if(!m_testing){QSettings s;s.setValue("map/receiverSet",true);s.setValue("map/receiverLat",lat);s.setValue("map/receiverLon",lon);s.setValue("map/receiverLabel",m_label);}
    m_error.clear();emit changed();emit locationChanged();return true;
}
void MapSettings::setOnline(bool value){
    if(m_testing)value=false;
    if(value==m_online)return;
    m_online=value;if(!m_testing)QSettings().setValue("map/online",value);emit changed();
}
double MapSettings::distanceTo(double lat,double lon)const{return m_configured&&Geo::valid(lat,lon)?Geo::distanceNm(location(),{lon,lat}):std::numeric_limits<double>::quiet_NaN();}
double MapSettings::bearingTo(double lat,double lon)const{return m_configured&&Geo::valid(lat,lon)?Geo::bearing(location(),{lon,lat}):std::numeric_limits<double>::quiet_NaN();}
