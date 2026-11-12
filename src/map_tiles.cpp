// SPDX-License-Identifier: LGPL-3.0-or-later
#include "map_tiles.h"
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QSettings>
#include <QImageReader>
#include <QBuffer>
#include <QTimer>
#include <memory>
MapTiles::MapTiles(QObject*parent):QObject(parent),m_images(64*1024){
    QSettings settings;
    m_template=settings.value("map/tileTemplate","https://tile.openstreetmap.org/{z}/{x}/{y}.png").toString();
    m_attribution=settings.value("map/tileAttribution","© OpenStreetMap contributors").toString();
    if(!m_template.startsWith("https://")||!m_template.contains("{z}")||!m_template.contains("{x}")||!m_template.contains("{y}")||m_attribution.trimmed().isEmpty()){
        m_template="https://tile.openstreetmap.org/{z}/{x}/{y}.png";m_attribution="© OpenStreetMap contributors";
    }
    m_disk=new QNetworkDiskCache(&m_network);
    m_disk->setCacheDirectory(QStandardPaths::writableLocation(QStandardPaths::CacheLocation)+"/aircraft-map");
    m_disk->setMaximumCacheSize(128*1024*1024);m_network.setCache(m_disk);
}
QUrl MapTiles::url(const QString&key)const{
    const auto parts=key.split('/');if(parts.size()!=3)return {};
    QString value=m_template;value.replace("{z}",parts[0]).replace("{x}",parts[1]).replace("{y}",parts[2]);return QUrl(value);
}
QImage MapTiles::decode(QByteArray bytes)const{
    if(bytes.size()>2*1024*1024)return {};
    QBuffer buffer(&bytes);buffer.open(QIODevice::ReadOnly);QImageReader reader(&buffer);
    return reader.size()==QSize(256,256)?reader.read():QImage{};
}
QImage MapTiles::image(const QString&key)const{const auto*image=m_images.object(key);return image?*image:QImage{};}
void MapTiles::setVisible(const QSet<QString>&keys,bool online){
    if(online&&!m_online)m_failed.clear();
    m_online=online;m_visible=keys;
    QList<QNetworkReply*>cancel;
    for(auto it=m_pending.begin();it!=m_pending.end();){
        if(!online||!keys.contains(it.key())){cancel.append(it.value());it=m_pending.erase(it);}else ++it;
    }
    for(auto*reply:cancel)reply->abort();
    for(auto it=m_failed.begin();it!=m_failed.end();)if(!keys.contains(*it))it=m_failed.erase(it);else ++it;
    if(!online){
        for(const auto&key:keys)if(!m_images.contains(key)){
            std::unique_ptr<QIODevice>data(m_disk->data(url(key)));
            if(data){auto img=decode(data->read(2*1024*1024+1));if(!img.isNull())m_images.insert(key,new QImage(img),256);}
        }
    }
    pump();emit changed();
}
void MapTiles::retry(){m_failed.clear();pump();emit changed();}
QString MapTiles::status()const{
    if(!m_online)return "Cached map · downloads off";
    if(!m_pending.isEmpty())return "Loading map…";
    if(!m_failed.isEmpty())return "Some map tiles unavailable";
    return "Map ready · drag map / scroll to zoom";
}
void MapTiles::pump(){
    if(!m_online)return;
    for(const auto&key:m_visible){
        if(m_pending.size()>=4)break;
        if(m_images.contains(key)||m_pending.contains(key)||m_failed.contains(key))continue;
        QNetworkRequest request(url(key));
        request.setRawHeader("User-Agent","QindaSDR/0.1 (+https://github.com/Es00bac/QindaGentoo)");
        request.setAttribute(QNetworkRequest::CacheLoadControlAttribute,QNetworkRequest::PreferCache);
        request.setAttribute(QNetworkRequest::CacheSaveControlAttribute,true);
        request.setAttribute(QNetworkRequest::Http2AllowedAttribute,true);
        request.setTransferTimeout(12000);
        auto*reply=m_network.get(request);m_pending.insert(key,reply);
        reply->setReadBufferSize(2*1024*1024+1);
        connect(reply,&QIODevice::readyRead,reply,[reply]{if(reply->bytesAvailable()>2*1024*1024)reply->abort();});
        connect(reply,&QNetworkReply::finished,this,[this,reply,key]{
            const bool wanted=m_pending.value(key)==reply;
            if(wanted)m_pending.remove(key);
            if(wanted&&m_visible.contains(key)){
                auto img=reply->error()==QNetworkReply::NoError?decode(reply->readAll()):QImage{};
                if(img.isNull())m_failed.insert(key);else m_images.insert(key,new QImage(img),256);
            }
            reply->deleteLater();pump();emit changed();
        });
    }
}
