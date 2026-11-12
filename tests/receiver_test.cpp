// SPDX-License-Identifier: LGPL-3.0-or-later
#include "receiver.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>
int main(int argc,char**argv) {
    QCoreApplication app(argc,argv);
    app.setOrganizationName("QindaSDRTests");app.setApplicationName("ReceiverLifecycle");
    QTemporaryDir dir;
    qputenv("XDG_CONFIG_HOME",dir.path().toUtf8());
    qputenv("PATH",dir.path().toUtf8());
    auto write=[&](const QString&name,const QByteArray&script){
        QFile f(dir.filePath(name));if(!f.open(QIODevice::WriteOnly))return false;
        f.write(script);f.close();return f.setPermissions(QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner);
    };
    int failures=0;
    auto require=[&](bool ok,const char*text){if(!ok){++failures;std::fprintf(stderr,"FAIL: %s\n",text);}};
    auto spin=[](int ms){QElapsedTimer t;t.start();while(t.elapsed()<ms){QCoreApplication::processEvents();QThread::msleep(5);}};
    // Simulated child tools exercise ownership and errors; no physical radio is opened.
    require(write("dump1090",R"(#!/bin/sh
echo 'fixture decoder active' >&2
while :; do /bin/sleep 1; done
)"),"write decoder fixture");
    require(write("rtl_sdr",R"(#!/bin/sh
echo 'fixture USB busy' >&2
exit 7
)"),"write error fixture");
    Receiver receiver;
    receiver.sky();spin(100);
    require(receiver.running()&&receiver.mode()=="sky","start sky process");
    require(receiver.diagnostic().contains("fixture decoder"),"capture driver diagnostics");
    receiver.tune(101.1);spin(200);
    require(!receiver.running()&&receiver.mode()=="spectrum","mode switch and failed child exit");
    require(receiver.status().contains("exit 7")&&receiver.diagnostic().contains("USB busy"),"actionable exit status");
    receiver.sky();spin(100);receiver.stop();
    require(!receiver.running()&&receiver.status().startsWith("Stopped"),"release owned child");
    receiver.tune(2000);require(!receiver.running()&&receiver.mode()=="sky","invalid tune must not start");
    receiver.setGain(-1);require(receiver.gain()==49.6,"reject invalid gain");
    QFile::remove(dir.filePath("dump1090"));receiver.start();
    require(!receiver.running()&&receiver.status().contains("Missing"),"missing receiver program");
    std::printf("Receiver lifecycle: %s\n",failures?"FAILED":"passed");
    return failures?1:0;
}
