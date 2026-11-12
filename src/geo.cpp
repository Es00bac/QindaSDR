// SPDX-License-Identifier: LGPL-3.0-or-later
#include "geo.h"
#include <algorithm>
#include <cmath>
#include <numbers>
namespace Geo {
constexpr double radians=std::numbers::pi/180.0, earthNm=6371008.8/1852.0;
bool valid(double lat,double lon){return std::isfinite(lat)&&std::isfinite(lon)&&lat>=-90&&lat<=90&&lon>=-180&&lon<=180;}
QPointF mercator(QPointF p){
    const double lat=std::clamp(p.y(),-85.0511287798066,85.0511287798066)*radians;
    return {(p.x()+180)/360,(1-std::asinh(std::tan(lat))/std::numbers::pi)/2};
}
QPointF unproject(QPointF p){
    double x=p.x()-std::floor(p.x());
    return {x*360-180,std::atan(std::sinh(std::numbers::pi*(1-2*std::clamp(p.y(),0.0,1.0))))/radians};
}
double distanceNm(QPointF a,QPointF b){
    const double p1=a.y()*radians,p2=b.y()*radians,dp=p2-p1,dl=(b.x()-a.x())*radians;
    double h=std::pow(std::sin(dp/2),2)+std::cos(p1)*std::cos(p2)*std::pow(std::sin(dl/2),2);
    return 2*earthNm*std::asin(std::sqrt(std::clamp(h,0.0,1.0)));
}
double bearing(QPointF a,QPointF b){
    const double p1=a.y()*radians,p2=b.y()*radians,dl=(b.x()-a.x())*radians;
    const double angle=std::atan2(std::sin(dl)*std::cos(p2),std::cos(p1)*std::sin(p2)-std::sin(p1)*std::cos(p2)*std::cos(dl))/radians;
    return std::fmod(angle+360,360);
}
QPointF destination(QPointF start,double nm,double degrees){
    const double p=start.y()*radians,l=start.x()*radians,d=nm/earthNm,b=degrees*radians;
    const double lat=std::asin(std::sin(p)*std::cos(d)+std::cos(p)*std::sin(d)*std::cos(b));
    const double lon=l+std::atan2(std::sin(b)*std::sin(d)*std::cos(p),std::cos(d)-std::sin(p)*std::sin(lat));
    return {std::remainder(lon/radians,360.0),lat/radians};
}
}
