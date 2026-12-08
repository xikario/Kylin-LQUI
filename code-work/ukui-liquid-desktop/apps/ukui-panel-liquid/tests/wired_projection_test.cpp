#include "WiredProjection.h"
#include "../../../shared/effects/CastingWatch.h"
#include <QElapsedTimer>
#include <QFile>
#include <QGuiApplication>
#include <QScreen>
#include <QTemporaryDir>
#include <QThread>
#include <cstdio>

int main(int argc,char **argv){
    QTemporaryDir dir;
    qputenv("XDG_CONFIG_HOME",dir.path().toUtf8());qputenv("XDG_RUNTIME_DIR",dir.path().toUtf8());
    QGuiApplication app(argc,argv);
    const QByteArray laptop="eDP-1 connected primary 2880x1800+0+0 (normal)\n";
    const QByteArray off="DP-2 connected (normal)\n";
    const QByteArray clone="DP-2 connected 1920x1080+0+0 (normal)\n";
    const QByteArray extend="HDMI-1 connected 1920x1080-1920+0 (normal)\n";
    if(!WiredProjection::activeOutput(laptop+off).isEmpty() ||
       !WiredProjection::activeOutput(extend).isEmpty() ||
       WiredProjection::activeOutput(laptop+clone)!="DP-2" ||
       WiredProjection::activeOutput(laptop+extend)!="HDMI-1" ||
       WiredProjection::activeOutput("eDP-1 connected (normal)\n"+extend)!="HDMI-1")return 1;
    const auto fixture=dir.filePath("xrandr");
    QFile script(fixture);
    if(!script.open(QIODevice::WriteOnly))return 2;
    script.write("#!/bin/sh\ncat \"$XDG_CONFIG_HOME/outputs\"\n");script.close();
    if(!script.setPermissions(QFile::ReadOwner|QFile::WriteOwner|QFile::ExeOwner))return 2;
    qputenv("PATH",dir.path().toUtf8()+":"+qgetenv("PATH"));
    QSettings config(LquiEffects::path(),QSettings::IniFormat);
    config.setValue("effects/castingApps",QStringList{});config.sync();
    auto write=[&](const QByteArray &data){QFile file(dir.filePath("outputs"));return file.open(QIODevice::WriteOnly) && file.write(data)==data.size();};
    if(!write(laptop+extend))return 2;
    LquiEffects::CastingWatch watch(&app);
    WiredProjection projection(&watch);
    auto await=[](const QString &source){
        QElapsedTimer timer;timer.start();
        do{
            QCoreApplication::processEvents();
            if(LquiEffects::castingApp()==source && LquiEffects::casting()==!source.isEmpty())return true;
            QThread::msleep(10);
        }while(timer.elapsed()<3000);
        return false;
    };
    if(!await("HDMI-1")||LquiEffects::level()!=LquiEffects::Level::Lite)return 3;
    if(!write(laptop+off))return 2;
    auto *screen=app.primaryScreen();
    QMetaObject::invokeMethod(screen,"geometryChanged",Q_ARG(QRect,screen->geometry()));
    if(!await({})||LquiEffects::level()!=LquiEffects::Level::Full)return 4;
    std::puts("Wired outputs: extended, mirrored, single monitor, disable and restore passed");
}
