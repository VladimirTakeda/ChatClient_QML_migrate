#include "utils.h"

#include <QApplication>
#include <QSettings>

QString settingsFilePath() {
#ifdef Q_OS_MAC
    // the executable lies inside <name>.app/Contents/MacOS
    return QCoreApplication::applicationDirPath() + "/../../../settings.ini";
#else
    return QCoreApplication::applicationDirPath() + "/settings.ini";
#endif
}
int getCurrUserId() {
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    qDebug() << settings.fileName();
    return settings.value("userId").toInt();
}

QString getCurrDeviceId() {
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    qDebug() << settings.fileName();
    return settings.value("deviceId").toString();
}

QString getCurrUserName() {
    QSettings settings(settingsFilePath(), QSettings::IniFormat);
    qDebug() << settings.fileName();
    return settings.value("currUserName").toString();
}
