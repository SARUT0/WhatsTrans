#ifndef TRANSFERORCHESTRATOR_H
#define TRANSFERORCHESTRATOR_H

// Qt core and concurrency
#include <QObject>
#include <QThread>
#include <QMutex>
#include <QElapsedTimer>
#include <QString>
#include <QStringList>
#include <QDateTime>
#include <QVector>
#include <QPointer>

// STL
#include <vector>
#include <functional>
#include <atomic>
#include <memory>

// Project models and core-facing surfaces
#include "models/ChatThread.h"
#include "core/RestorePreviewer.h"
#include "gui/MediaPreviewer.h"
#include "utils/FileUtils.h"
#include "common/CommonTypes.h"

// Forward declarations to keep header light
class ChatParser;
class ChatExporter;
class IOSBuilder;
class AndroidAutoBackup;
class MinimalTarExtractor;

// High-level status for final result of the full pipeline run.
enum class TransferExitCode {
    Ok = 0,
    Canceled,
    DeviceNotFound,
    BackupPullFailed,
    ExtractionFailed,
    ParseFailed,
    ExportFailed,
    IOSBuildFailed,
    PreviewFailed,
    UnknownError
};

// TransferOrchestrator coordinates the end-to-end flow:
// Device detect -> Backup pull/extract -> Parse -> Export -> iOS-style build -> Diagnostics -> Preview
// It operates mostly on a worker thread but exposes results via lightweight getters.
class TransferOrchestrator : public QObject {
    Q_OBJECT

public:
    explicit TransferOrchestrator(QObject* parent = nullptr);
    ~TransferOrchestrator() override;

    // Configure behavior and paths before running the pipeline
    void applySettings(const TransferSettings& s);

    // NEW: override the iOS-style preview output directory
    void setOutputPath(const QString& path);

    // Kick off the full pipeline asynchronously (emits started/finished)
    void runFullTransfer();

    // Cooperative cancellation request
    void cancel();

    // Development aids (sync helpers for targeted runs)
    void runParseOnly();          // Blocking: prepare + extract(if any) + parse
    void runBuildPreviewOnly();   // Blocking: media diagnostics + preview scoring from current threads

    // Results: safe to read after finished() or in dev modes
    const std::vector<ChatThread>& getThreads() const;
    const RestorePreviewer& restorePreview() const;

signals:
    // Lifecycle
    void started();
    void finished(bool ok);

    // UI-friendly progress and logs
    void progressUpdated(int value); // 0..100 absolute
    void logMessage(const QString& line);

public slots:
    // Slots left for potential UI/command wiring if desired in the future.
    // Currently unused as run methods are called directly.
    void startWorker();  // moves orchestrator into worker thread, then enters workerEntry
    void stopWorker();   // quits worker thread cleanly

private:
    // Main worker entry (executed on worker thread)
    void workerEntry();

    // Sequential steps; return false on failure or early cancel
    bool stepPrepare();
    bool stepDetectAndroidDevice();
    bool stepPullAndroidBackup();
    bool stepExtractBackup();
    bool stepParseChats();
    bool stepExportSnapshot();
    bool stepBuildIOSPreview();
    bool stepComputeMediaDiagnostics();
    bool stepComputeRestorePreview();

    // Phase/progress helpers
    void setupPhases();                                   // Allocate phase spans on [0..100]
    void setPhase(const QString& name, int baseProgress); // Switch phase
    int mapPhaseProgress(int local0to100) const;          // Map local progress to absolute
    void tickProgress(int absolute, const QString& note = QString());

    // Logging
    void info(const QString& msg);
    void warn(const QString& msg);
    void error(const QString& msg);
    void infoElapsed(const QString& label);

    // Cancel state
    bool isCanceled() const;

    // Environment/paths
    QString workingDir() const;
    QString tmp(const QString& rel) const;
    QString pathJoin(const QString& a, const QString& b) const;

    // Filesystem helpers
    bool ensureWorkingFolders();
    bool fileExists(const QString& p) const;
    bool dirExists(const QString& p) const;
    bool mkpath(const QString& d) const;
    bool rmrf(const QString& d) const;

    // ADB helpers (lightweight experience until DeviceManager lands)
    bool adbAvailable(QString* descOut = nullptr) const;
    bool waitForAdbDevice(QString* modelOut = nullptr, int timeoutMs = 8000) const;

    // Summaries for logs/diagnostics
    QString summarizeThreads() const;
    QString summarizePreview() const;

    // Internal helper to discover typical extracted/pulled WhatsApp DB paths
    QString locateMsgstoreUnder(const QString& root) const;
    QString locateWaDbUnder(const QString& root) const;

    // Internal helper to locate a WhatsApp/Media root under a base directory
    QString locateMediaRootUnder(const QString& root) const;

    // Helper to test if a path is relative in a platform-neutral way
    static bool isRelativeMediaPath(const QString& p);

private:
    // Settings and results
    TransferSettings settings;
    std::vector<ChatThread> threads;
    RestorePreviewer previewer;

    // Collaborators (deferred construction to keep header linkage minimal)
    ChatParser* parser = nullptr;
    ChatExporter* exporter = nullptr;
    IOSBuilder* iosBuilder = nullptr;
    AndroidAutoBackup* android = nullptr;
    MinimalTarExtractor* extractor = nullptr;
    FileUtils* fileUtils = nullptr;

    // Threading
    QThread workerThread;
    std::atomic_bool cancelFlag { false };
    mutable QMutex stateMutex;
    QElapsedTimer timer;

    // Exit code and errors
    TransferExitCode exitCode = TransferExitCode::Ok;
    QString lastError;

    // Phase allocation and current phase book-keeping
    struct Phase {
        QString name;
        int start = 0; // inclusive
        int end = 0;   // inclusive
    };
    Phase phasePrepare, phaseDetect, phasePull, phaseExtract,
          phaseParse, phaseExport, phaseIOSBuild,
          phaseMediaDiag, phasePreview, currentPhase;
    int currentBaseProgress = 0;
    int currentAbsoluteProgress = 0;

    // Media root cached after discovery
    QString detectedMediaRoot; // derived from extracted/pulled trees or override

    // Reserved for future versioning/compatibility knobs
    int reservedCompat = 0;
};

#endif // TRANSFERORCHESTRATOR_H