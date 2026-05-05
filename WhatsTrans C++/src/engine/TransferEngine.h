#ifndef TRANSFERENGINE_H
#define TRANSFERENGINE_H

#include <QObject>
#include <QString>
#include <memory>

#include "core/TransferOrchestrator.h"

class TransferEngine : public QObject {
    Q_OBJECT

public:
    explicit TransferEngine(QObject *parent = nullptr);
    ~TransferEngine() override;

public slots:
    void startQuickTransfer(const QString &outputPath);
    void startManualTransfer(const QString &outputPath);
    void startDeviceDetection();
    void startAndroidExtraction();
    void startIOSBackup();

signals:
    void logMessage(const QString &msg);
    void progressUpdated(int percent);
    void transferFinished(bool success, const QString &outputPath);

private:
    std::unique_ptr<TransferOrchestrator> orchestrator_;
    QString lastOutputPath_;
};

#endif // TRANSFERENGINE_H