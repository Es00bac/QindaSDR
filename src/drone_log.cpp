// SPDX-License-Identifier: LGPL-3.0-or-later
#include "drone_log.h"
#include <QSqlQuery>
#include <QSqlError>
#include <QDateTime>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QSaveFile>
#include <QStandardPaths>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QClipboard>
#include <QUuid>
#include <QUrl>
namespace {
QString date(qint64 ms){return QDateTime::fromMSecsSinceEpoch(ms).toUTC().toString(Qt::ISODateWithMs);}
QVariantMap row(const QSqlQuery&q){
    return {{"type",q.value(0)},{"id",q.value(1)},{"kind",RemoteId::typeName(q.value(0).toInt())},
        {"aircraftType",RemoteId::aircraftTypeName(q.value(2).toInt())},
        {"firstSeen",date(q.value(3).toLongLong())},{"lastSeen",date(q.value(4).toLongLong())},
        {"messages",q.value(5)},{"rssi",q.value(6)},{"address",q.value(7)},
        {"protocol",q.value(8)},{"raw",QString::fromLatin1(q.value(9).toByteArray().toHex())},{"source",q.value(10)}};
}
}
DroneLog::DroneLog(const QString&path,QObject*parent):QObject(parent),m_path(path),m_connection(QUuid::createUuid().toString()) {
    if(path!=":memory:") {
        auto dir=QFileInfo(path).absoluteDir();
        if(!dir.exists()&&!dir.mkpath(".")){m_error="Cannot create drone log directory";return;}
    }
    m_db=QSqlDatabase::addDatabase("QSQLITE",m_connection);m_db.setDatabaseName(path);
    if(!m_db.open()){m_error=m_db.lastError().text();return;}
    if(path!=":memory:")QFile::setPermissions(path,QFile::ReadOwner|QFile::WriteOwner);
    QSqlQuery q(m_db);
    const QStringList schema={"PRAGMA journal_mode=WAL","PRAGMA busy_timeout=3000",
        "CREATE TABLE IF NOT EXISTS ids (type INTEGER, id TEXT, ua INTEGER, first_ms INTEGER, last_ms INTEGER, messages INTEGER, rssi INTEGER, address TEXT, version INTEGER, raw BLOB, PRIMARY KEY(type,id))",
        "CREATE TABLE IF NOT EXISTS encounters (key INTEGER PRIMARY KEY, type INTEGER, id TEXT, first_ms INTEGER, last_ms INTEGER, messages INTEGER, rssi INTEGER, address TEXT)",
        "CREATE INDEX IF NOT EXISTS encounters_id ON encounters(type,id,last_ms)"};
    for(const auto&sql:schema)if(!q.exec(sql)){m_error=q.lastError().text();break;}
    if(!m_error.isEmpty())return;
    if(!m_db.transaction()){m_error=m_db.lastError().text();return;}
    for(const auto*table:{"ids","encounters"}){
        bool found=false;
        if(!q.exec(QString("PRAGMA table_info(%1)").arg(table))){m_error=q.lastError().text();break;}
        while(q.next())if(q.value(1)=="source")found=true;
        if(!found&&!q.exec(QString("ALTER TABLE %1 ADD COLUMN source TEXT NOT NULL DEFAULT 'Bluetooth Remote ID'").arg(table))){m_error=q.lastError().text();break;}
    }
    if(!m_error.isEmpty())m_db.rollback();else if(!m_db.commit())m_error=m_db.lastError().text();
}
DroneLog::~DroneLog(){m_db.close();m_db=QSqlDatabase{};QSqlDatabase::removeDatabase(m_connection);}
bool DroneLog::record(const RemoteId::Identity&id,const QString&address,int rssi,qint64 ms) {
    return recordFrom(id,address,rssi,ms,"Bluetooth Remote ID");
}
bool DroneLog::recordFrom(const RemoteId::Identity&id,const QString&address,int rssi,qint64 ms,const QString&source) {
    if(!isOpen()||id.value.isEmpty()||id.type<1||id.type>4||ms<=0)return false;
    if(!m_db.transaction()){m_error=m_db.lastError().text();emit changed();return false;}
    auto fail=[&](const QSqlQuery&q){m_error=q.lastError().text();m_db.rollback();emit changed();return false;};
    QSqlQuery q(m_db);
    q.prepare("INSERT INTO ids(type,id,ua,first_ms,last_ms,messages,rssi,address,version,raw,source) VALUES(?,?,?,?,?,1,?,?,?,?,?) ON CONFLICT(type,id) DO UPDATE SET ua=excluded.ua,last_ms=MAX(ids.last_ms,excluded.last_ms),messages=ids.messages+1,rssi=excluded.rssi,address=excluded.address,version=excluded.version,raw=excluded.raw,source=excluded.source");
    for(const auto&v:QVariantList{id.type,id.value,id.aircraftType,ms,ms,rssi,address,id.version,id.raw,source.left(80)})q.addBindValue(v);
    if(!q.exec())return fail(q);
    q.prepare("SELECT key,last_ms FROM encounters WHERE type=? AND id=? ORDER BY last_ms DESC LIMIT 1");
    q.addBindValue(id.type);q.addBindValue(id.value);if(!q.exec())return fail(q);
    qint64 key=-1,last=0;
    if(q.next()){key=q.value(0).toLongLong();last=q.value(1).toLongLong();}
    if(key>=0&&ms>=last&&ms-last<=60000) {
        q.prepare("UPDATE encounters SET last_ms=?,messages=messages+1,rssi=?,address=?,source=? WHERE key=?");
        for(const auto&v:QVariantList{ms,rssi,address,source.left(80),key})q.addBindValue(v);
    } else {
        q.prepare("INSERT INTO encounters(type,id,first_ms,last_ms,messages,rssi,address,source) VALUES(?,?,?,?,1,?,?,?)");
        for(const auto&v:QVariantList{id.type,id.value,ms,ms,rssi,address,source.left(80)})q.addBindValue(v);
    }
    if(!q.exec())return fail(q);
    if(!m_db.commit()){m_error=m_db.lastError().text();m_db.rollback();emit changed();return false;}
    if(m_selectedId.isEmpty()){m_selectedId=id.value;m_selectedType=id.type;}
    emit changed();return true;
}
QVariantList DroneLog::rows()const {
    QVariantList out;if(!m_db.isOpen())return out;
    QSqlQuery q(m_db);q.prepare("SELECT * FROM ids WHERE instr(lower(id),lower(?))>0 ORDER BY last_ms DESC,type,id LIMIT 500");
    q.addBindValue(m_query.isEmpty()?QStringLiteral(""):m_query);if(q.exec())while(q.next())out.append(row(q));return out;
}
void DroneLog::setQuery(const QString&value){
    m_query=value.left(200).trimmed();
    if(m_selectedId.isEmpty()||!m_selectedId.contains(m_query,Qt::CaseInsensitive)) {
        const auto matches=rows();m_selectedId.clear();m_selectedType=0;
        if(!matches.isEmpty()){const auto first=matches.first().toMap();m_selectedId=first.value("id").toString();m_selectedType=first.value("type").toInt();}
    }
    emit changed();
}
void DroneLog::select(int type,const QString&id){m_selectedType=type;m_selectedId=id;emit changed();}
QVariantMap DroneLog::selected()const {
    if(!m_db.isOpen()||m_selectedId.isEmpty())return {};
    QSqlQuery q(m_db);q.prepare("SELECT * FROM ids WHERE type=? AND id=?");q.addBindValue(m_selectedType);q.addBindValue(m_selectedId);
    return q.exec()&&q.next()?row(q):QVariantMap{};
}
QVariantList DroneLog::encounters()const {
    QVariantList out;if(!m_db.isOpen())return out;
    QSqlQuery q(m_db);q.prepare("SELECT first_ms,last_ms,messages,rssi,source FROM encounters WHERE type=? AND id=? ORDER BY last_ms DESC LIMIT 100");
    q.addBindValue(m_selectedType);q.addBindValue(m_selectedId);
    if(q.exec())while(q.next())out.append(QVariantMap{{"firstSeen",date(q.value(0).toLongLong())},{"lastSeen",date(q.value(1).toLongLong())},{"messages",q.value(2)},{"rssi",q.value(3)},{"source",q.value(4)}});
    return out;
}
int DroneLog::total()const {if(!m_db.isOpen())return 0;QSqlQuery q(m_db);return q.exec("SELECT count(*) FROM ids")&&q.next()?q.value(0).toInt():0;}
qint64 DroneLog::observations()const {if(!m_db.isOpen())return 0;QSqlQuery q(m_db);return q.exec("SELECT COALESCE(sum(messages),0) FROM ids")&&q.next()?q.value(0).toLongLong():0;}
void DroneLog::copySelected(){if(!selected().isEmpty())QGuiApplication::clipboard()->setText(m_selectedId);}
QString DroneLog::csvCell(QString value){
    const auto trimmed=value.trimmed();
    if(!trimmed.isEmpty()&&QString("=+-@").contains(trimmed.front()))value.prepend('\'');
    value.replace('"',"\"\"");return '"'+value+'"';
}
void DroneLog::exportCsv() {
    QString dir=QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    if(dir.isEmpty())dir=QDir::homePath();
    QDir().mkpath(dir);
    const QString target=dir+"/QindaSDR-drone-ids-"+QDateTime::currentDateTimeUtc().toString("yyyyMMdd-HHmmss-zzz")+".csv";
    QSaveFile file(target);
    if(!isOpen()||!file.open(QIODevice::WriteOnly)){m_exportStatus="Export failed: "+(m_error.isEmpty()?file.errorString():m_error);emit changed();return;}
    file.setPermissions(QFile::ReadOwner|QFile::WriteOwner);
    file.write("Identifier,ID type,Aircraft type,First seen UTC,Last seen UTC,Observations,Last RSSI dBm,Transport\n");
    QSqlQuery q(m_db);
    if(!q.exec("SELECT * FROM ids ORDER BY last_ms DESC")){file.cancelWriting();m_exportStatus="Export failed: "+q.lastError().text();emit changed();return;}
    bool ok=true;
    while(q.next()) {
        auto r=row(q);QStringList fields;
        for(const auto*key:{"id","kind","aircraftType","firstSeen","lastSeen","messages","rssi"})fields.append(csvCell(r.value(key).toString()));
        fields.append(csvCell(r.value("source").toString()));
        if(file.write((fields.join(',')+'\n').toUtf8())<0){ok=false;break;}
    }
    if(!ok){file.cancelWriting();m_exportStatus="Export failed: "+file.errorString();}
    else m_exportStatus=file.commit()?"Saved "+target:"Export failed: "+file.errorString();
    emit changed();
}
void DroneLog::openComplianceSearch(){QDesktopServices::openUrl(QUrl("https://uasdoc.faa.gov/listDocs"));}
