#pragma once

#include <QObject>
#include <QString>
#include <functional>

// Avoid conflict with global ProgressFn
using OverallProgressFn = std::function<void(int)>;
using LogFn             = std::function<void(QString)>;

class AndroidAutoBackup : public QObject {
    Q_OBJECT

public:
    explicit AndroidAutoBackup(QObject* parent = nullptr);

    // Inject callbacks from TransferOrchestrator
    void setLogCallback(LogFn log);
    void setProgressCallback(OverallProgressFn progress);

    // Check if an Android device is connected via ADB
    Q_INVOKABLE bool isDeviceConnected() const;

    // Run WhatsApp backup into outputDir/whatsapp.ab
    Q_INVOKABLE bool runBackup(const QString& outputDir);

private:
    LogFn             _log      = nullptr;
    OverallProgressFn _progress = nullptr;

    void logInfo(const QString& msg) const;
    void logError(const QString& msg) const;
    void reportProgress(int pct) const;
};
