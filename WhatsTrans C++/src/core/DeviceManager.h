#pragma once

#include <QObject>
#include <QString>
#include <functional>
#include <QProcess>
#include <QRegularExpression>

using OverallProgressFn = std::function<void(int)>;
using LogFn             = std::function<void(QString)>;

/// Manages asynchronous detection and info retrieval for Android and iOS devices.
class DeviceManager : public QObject {
    Q_OBJECT

public:
    explicit DeviceManager(QObject* parent = nullptr);

    // Inject callbacks from TransferOrchestrator
    void setLogCallback(LogFn log);
    void setProgressCallback(OverallProgressFn progress);

    // Exposed to QML or UI wiring
    Q_INVOKABLE bool detectAndroidDevice();
    Q_INVOKABLE bool detectIOSDevice();

    Q_INVOKABLE QString getAndroidInfo() const;
    Q_INVOKABLE QString getIOSInfo() const;

private:
    void logInfo(const QString& msg) const;
    void logError(const QString& msg) const;
    void parseDeviceLine(const QString& line);

    LogFn             _log             = nullptr;
    OverallProgressFn _progress        = nullptr;

    QProcess          _process;         // Asynchronous process launcher
    QString           _outputBuffer;    // Holds partial stdout lines
    QString           androidDeviceInfo;
    QString           iosDeviceInfo;
};