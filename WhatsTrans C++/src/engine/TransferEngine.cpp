#include "Engine/TransferEngine.h"

TransferEngine::TransferEngine(QObject *parent)
    : QObject(parent)
    , orchestrator_(std::make_unique<TransferOrchestrator>(this))
{
    // Re-emit orchestrator logs and progress to the GUI layer
    connect(orchestrator_.get(),
            &TransferOrchestrator::logMessage,
            this,
            &TransferEngine::logMessage);

    connect(orchestrator_.get(),
            &TransferOrchestrator::progressUpdated,
            this,
            &TransferEngine::progressUpdated);

    // When the orchestrator finishes, emit transferFinished with the stored path
    connect(orchestrator_.get(),
            &TransferOrchestrator::finished,
            this,
            [this](bool ok){
                emit transferFinished(ok, lastOutputPath_);
            });
}

TransferEngine::~TransferEngine() = default;

void TransferEngine::startQuickTransfer(const QString &outputPath)
{
    lastOutputPath_ = outputPath;
    orchestrator_->setOutputPath(outputPath);
    orchestrator_->runFullTransfer();
}

void TransferEngine::startManualTransfer(const QString &outputPath)
{
    lastOutputPath_ = outputPath;
    orchestrator_->setOutputPath(outputPath);
    orchestrator_->runFullTransfer();
}

void TransferEngine::startDeviceDetection()
{
    // Only run the detection (prepare + detect + parse)
    orchestrator_->runParseOnly();
}

void TransferEngine::startAndroidExtraction()
{
    // Extract + parse for diagnostics
    orchestrator_->runParseOnly();
}

void TransferEngine::startIOSBackup()
{
    // Build iOS preview only (no Android steps)
    orchestrator_->runBuildPreviewOnly();
}