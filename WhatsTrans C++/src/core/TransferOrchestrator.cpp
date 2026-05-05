#include "core/TransferOrchestrator.h"

// Integration surface includes (adjust to your actual include paths)
#include "core/ChatParser.h"
#include "core/ChatExporter.h"
#include "core/IOSBuilder.h"
#include "core/AndroidAutoBackup.h"
#include "utils/MinimalTarExtractor.h"
#include "utils/FileUtils.h"
#include "SettingsSidebar.h"

// Optional: when available, we can optimize media handoff by reading absolute map directly
#include "core/AndroidExtractor.h"
#include "common/CommonTypes.h"

#include <QDir>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QCoreApplication>
#include <QTimer>
#include <QThread>
#include <QMetaObject>
#include <QDebug>
#include <map>
#include <QMetaType>
// --- Type aliases for Q_ARG fix ---
using SimpleProgressFn = std::function<void(int)>;   // ✅ Local alias for percentage-based callbacks
using LogFn = std::function<void(QString)>;

Q_DECLARE_METATYPE(SimpleProgressFn)
Q_DECLARE_METATYPE(LogFn)


// If you use QtConcurrent in other builds, keep this include ready.
// #include <QtConcurrent/QtConcurrent>

// ============================================================================
// TransferOrchestrator: cohesive pipeline controller
// ============================================================================
//
// This orchestrator coordinates the end-to-end flow:
//   1) Prepare working directories
//   2) Detect Android device (best-effort until DeviceManager arrives)
//   3) Pull backup via ADB (if needed; otherwise use user-supplied archive)
//   4) Extract backup archive (if present)
//   5) Parse chats (using ChatParser finalized API)
//   6) Export snapshot (optional JSON via ChatExporter; placeholder until finalized)
//   7) Build iOS-style preview (using IOSBuilder finalized API)
//   8) Compute media diagnostics (lightweight metadata probing)
//   9) Compute restore preview (fidelity scoring)
//
// Design choices:
// - Collaborators are constructed lazily inside steps.
// - All Qt dependencies remain in this .cpp to keep headers and other modules light.
// - Extensive logging to help users see progress and diagnose issues.
//
// ============================================================================

// ----------------------------------------------------------------------------
// Constructor / Destructor
// ----------------------------------------------------------------------------

TransferOrchestrator::TransferOrchestrator(QObject* parent)
    : QObject(parent)
{    
    qRegisterMetaType<ProgressFn>("ProgressFn");
    qRegisterMetaType<LogFn>("LogFn");
    qRegisterMetaType<SimpleProgressFn>("SimpleProgressFn");
    // No heavy work in ctor. Everything is deferred to run phases.
}

TransferOrchestrator::~TransferOrchestrator() {
    // Ensure background activity winds down
    cancel();
    stopWorker();

    // Clean up collaborators (if they were constructed)
    delete parser;     parser = nullptr;
    delete exporter;   exporter = nullptr;
    delete iosBuilder; iosBuilder = nullptr;
    delete android;    android = nullptr;
    delete extractor;  extractor = nullptr;
    delete fileUtils;  fileUtils = nullptr;
}

// ----------------------------------------------------------------------------
// Public API
// ----------------------------------------------------------------------------

void TransferOrchestrator::applySettings(const TransferSettings& s) {
    QMutexLocker lock(&stateMutex);
    settings = s;
}
void TransferOrchestrator::setOutputPath(const QString& path) {
    settings.iosBuildTarget = path;
}


void TransferOrchestrator::runFullTransfer() {
    if (workerThread.isRunning()) {
        warn("Transfer is already running.");
        return;
    }

    // Reset core state
    cancelFlag.store(false, std::memory_order_relaxed);
    exitCode = TransferExitCode::Ok;
    lastError.clear();
    threads.clear();
    currentAbsoluteProgress = 0;
    detectedMediaRoot.clear();

    // Prepare phases and timer
    setupPhases();
    timer.restart();

    // Signal UI
    emit started();

    // Kick off worker
    startWorker();
}

void TransferOrchestrator::cancel() {
    cancelFlag.store(true, std::memory_order_relaxed);
    info("Cancel requested.");
}

const std::vector<ChatThread>& TransferOrchestrator::getThreads() const {
    return threads;
}

const RestorePreviewer& TransferOrchestrator::restorePreview() const {
    return previewer;
}

void TransferOrchestrator::runParseOnly() {
    if (workerThread.isRunning()) {
        warn("Worker busy; parse-only aborted.");
        return;
    }

    // Synchronous small sequence for diagnostics
    cancelFlag.store(false, std::memory_order_relaxed);
    exitCode = TransferExitCode::Ok;
    lastError.clear();
    threads.clear();
    setupPhases();
    timer.restart();
    detectedMediaRoot.clear();

    bool ok = true;
    ok = ok && stepPrepare();
    ok = ok && stepExtractBackup(); // ok if none found; falls back to pulled folder
    ok = ok && stepParseChats();

    infoElapsed("Parse-only completed");
    emit finished(ok);
}

void TransferOrchestrator::runBuildPreviewOnly() {
    if (workerThread.isRunning()) {
        warn("Worker busy; preview-only aborted.");
        return;
    }

    // This assumes threads are already populated (e.g., after parse-only or a prior full run).
    cancelFlag.store(false, std::memory_order_relaxed);
    exitCode = TransferExitCode::Ok;
    lastError.clear();
    setupPhases();
    timer.restart();

    bool ok = true;
    ok = ok && stepComputeMediaDiagnostics();
    ok = ok && stepComputeRestorePreview();

    infoElapsed("Preview-only completed");
    emit finished(ok);
}

// ----------------------------------------------------------------------------
// Worker management
// ----------------------------------------------------------------------------

void TransferOrchestrator::startWorker() {
    stopWorker(); // ensure not already running

    // Move orchestrator object to worker thread for queued invocations
    moveToThread(&workerThread);

    connect(&workerThread, &QThread::started, this, &TransferOrchestrator::workerEntry, Qt::QueuedConnection);
    connect(&workerThread, &QThread::finished, &workerThread, &QObject::deleteLater);

    workerThread.start();
}

void TransferOrchestrator::stopWorker() {
    if (!workerThread.isRunning()) return;

    workerThread.quit();
    if (!workerThread.wait(4000)) {
        workerThread.terminate();
        workerThread.wait(1000);
    }

    // Return orchestrator object to GUI/main thread
    if (qApp) moveToThread(qApp->thread());
}

void TransferOrchestrator::workerEntry() {
    bool ok = true;

    ok = ok && stepPrepare();                if (ok && isCanceled()) ok = false;
    ok = ok && stepDetectAndroidDevice();    if (ok && isCanceled()) ok = false;
    ok = ok && stepPullAndroidBackup();      if (ok && isCanceled()) ok = false;
    ok = ok && stepExtractBackup();          if (ok && isCanceled()) ok = false;
    ok = ok && stepParseChats();             if (ok && isCanceled()) ok = false;
    ok = ok && stepExportSnapshot();         if (ok && isCanceled()) ok = false;
    ok = ok && stepBuildIOSPreview();        if (ok && isCanceled()) ok = false;
    ok = ok && stepComputeMediaDiagnostics();if (ok && isCanceled()) ok = false;
    ok = ok && stepComputeRestorePreview();  // final stage

    infoElapsed("Full pipeline");

    // Emit finished on the GUI thread to keep UI consistent
    if (qApp) {
        QMetaObject::invokeMethod(qApp, [this, ok]() {
            emit finished(ok);
        }, Qt::QueuedConnection);
    } else {
        emit finished(ok);
    }

    workerThread.quit();
}

// ----------------------------------------------------------------------------
// Steps
// ----------------------------------------------------------------------------

bool TransferOrchestrator::stepPrepare() {
    setPhase("Prepare", phasePrepare.start);
    info("Preparing workspace...");

    if (!ensureWorkingFolders()) {
        exitCode = TransferExitCode::UnknownError;
        error("Failed to prepare working folders.");
        return false;
    }

    tickProgress(phasePrepare.start + 50, "Workspace ready.");
    if (isCanceled()) return false;

    // ADB warmup (non-fatal if missing)
    QString adbDesc;
    if (!adbAvailable(&adbDesc)) {
        warn(QString("ADB not detected/available: %1").arg(adbDesc));
    } else {
        info(QString("ADB available: %1").arg(adbDesc));
    }

    tickProgress(phasePrepare.end);
    return true;
}

bool TransferOrchestrator::stepDetectAndroidDevice() {
    setPhase("Detect device", phaseDetect.start);
    info("Detecting Android device (ADB)...");
    QString model;
    if (!waitForAdbDevice(&model, 6000)) {
        // Not fatal if user supplied a local backup path.
        warn("No Android device detected. If you have a local backup, the pipeline will continue.");
        tickProgress(phaseDetect.end);
        return true;
    }
    info(QString("Detected Android device: %1").arg(model));
    tickProgress(phaseDetect.end);
    return true;
}

bool TransferOrchestrator::stepPullAndroidBackup() {
    setPhase("Pull backup", phasePull.start);

    if (!settings.androidBackupPath.isEmpty()) {
        info("Local Android backup provided. Skipping ADB pull.");
        tickProgress(phasePull.end);
        return true;
    }

    if (!android) {
        // Deferred construction; keep ctor lightweight
        android = new AndroidAutoBackup();
    }

#ifdef Q_OS_WIN
    QString adb = settings.adbPath.isEmpty() ? "adb.exe" : settings.adbPath;
#else
    QString adb = settings.adbPath.isEmpty() ? "adb" : settings.adbPath;
#endif

    // Configure Android pull settings (best-effort; adjust to your class API)
    // These methods may or may not exist in your current AndroidAutoBackup class.
    if (android->metaObject()->indexOfMethod("setAdbPath(QString)") >= 0) {
        QMetaObject::invokeMethod(android, "setAdbPath", Qt::DirectConnection, Q_ARG(QString, adb));
    } else {
        info(QString("Using ADB path: %1 (setAdbPath not implemented yet)").arg(adb));
    }
    if (android->metaObject()->indexOfMethod("setOutputDir(QString)") >= 0) {
        QMetaObject::invokeMethod(android, "setOutputDir", Qt::DirectConnection, Q_ARG(QString, tmp("android_pull")));
    }

    info("Pulling WhatsApp backup via ADB...");
    bool ok = true;

    // Databases
    if (android->metaObject()->indexOfMethod("pullDatabases(std::function<void(int)>,std::function<void(QString)>)") >= 0) {
        std::function<void(int)> prog = [this](int p){ tickProgress(mapPhaseProgress(p)); };
        std::function<void(QString)> log = [this](const QString& l){ info(l); };

        QVariant ret;
        bool invoked = QMetaObject::invokeMethod(
            android, "pullDatabases", Qt::DirectConnection,
            Q_RETURN_ARG(QVariant, ret),
            Q_ARG(std::function<void(int)>, prog),
            Q_ARG(std::function<void(QString)>, log)
        );
        ok = invoked ? ret.toBool() : false;
        if (!ok) {
            exitCode = TransferExitCode::BackupPullFailed;
            error("Failed to pull databases via ADB.");
            return false;
        }
    } else {
        warn("AndroidAutoBackup::pullDatabases not implemented; skipping DB pull.");
    }

    // Media (optional)
    if (!isCanceled() && android->metaObject()->indexOfMethod("pullMedia(bool,std::function<void(int)>,std::function<void(QString)>)") >= 0) {
        std::function<void(int)> prog = [this](int p){ tickProgress(mapPhaseProgress(p)); };
        std::function<void(QString)> log = [this](const QString& l){ info(l); };

        QVariant ret;
        bool invoked = QMetaObject::invokeMethod(
            android, "pullMedia", Qt::DirectConnection,
            Q_RETURN_ARG(QVariant, ret),
            Q_ARG(bool, settings.skipVideosEnabled),
            Q_ARG(SimpleProgressFn, prog),
            Q_ARG(LogFn, log)
        );
        if (!invoked || !ret.toBool()) {
            warn("Some media may not have been pulled. Continuing.");
        }
    } else {
        info("Media pull skipped or not implemented.");
    }

    tickProgress(phasePull.end);
    return true;
}

bool TransferOrchestrator::stepExtractBackup() {
    setPhase("Extract", phaseExtract.start);

    QString archive = settings.androidBackupPath;
    if (archive.isEmpty()) {
        // Try to locate from pull dir
        QString pulled = tmp("android_pull/whatsapp_backup.tar");
        if (fileExists(pulled)) archive = pulled;
    }

    if (archive.isEmpty()) {
        info("No archive to extract; assuming databases/media are present in working folders.");
        tickProgress(phaseExtract.end);
        return true;
    }

    if (!extractor) extractor = new MinimalTarExtractor();

    // Configure destination
    if (extractor->metaObject()->indexOfMethod("setTargetDir(QString)") >= 0) {
        QMetaObject::invokeMethod(extractor, "setTargetDir", Qt::DirectConnection, Q_ARG(QString, tmp("extracted")));
    }

    info(QString("Extracting archive: %1").arg(archive));
    bool ok = true;

    // Extract with skipVideos policy if supported
    if (extractor->metaObject()->indexOfMethod("extract(QString,bool,std::function<void(int)>,std::function<void(QString)>)") >= 0) {
        std::function<void(int)> prog = [this](int p){ tickProgress(mapPhaseProgress(p)); };
        std::function<void(QString)> log = [this](const QString& l){ info(l); };

        QVariant ret;
        bool invoked = QMetaObject::invokeMethod(
            extractor, "extract", Qt::DirectConnection,
            Q_RETURN_ARG(QVariant, ret),
            Q_ARG(QString, archive),
            Q_ARG(bool, settings.skipVideosEnabled),
            Q_ARG(SimpleProgressFn, prog),
            Q_ARG(LogFn, log)
        );
        ok = invoked ? ret.toBool() : false;
    } else if (extractor->metaObject()->indexOfMethod("extract(QString)") >= 0) {
        QVariant ret;
        bool invoked = QMetaObject::invokeMethod(
            extractor, "extract", Qt::DirectConnection,
            Q_RETURN_ARG(QVariant, ret),
            Q_ARG(QString, archive)
        );
        ok = invoked ? ret.toBool() : false;
    } else {
        error("MinimalTarExtractor::extract not implemented.");
        ok = false;
    }

    if (!ok) {
        exitCode = TransferExitCode::ExtractionFailed;
        error("Extraction failed.");
        return false;
    }

    tickProgress(phaseExtract.end);
    return true;
}

bool TransferOrchestrator::stepParseChats() {
    setPhase("Parse", phaseParse.start);

    if (!parser) parser = new ChatParser();

    // Determine DB root (prefer extracted; fallback to pulled)
    QString dbRoot = tmp("extracted");
    if (!dirExists(dbRoot)) {
        QString pulled = tmp("android_pull");
        if (dirExists(pulled)) dbRoot = pulled;
    }

    // Discover msgstore and wa.db under dbRoot
    const QString msgstore = locateMsgstoreUnder(dbRoot);
    const QString waDb = locateWaDbUnder(dbRoot);
    const QString keyPath; // not used by current parser; keep for future compatibility

    // Media root: override if provided; else try to detect under dbRoot; else fallback to dbRoot
    detectedMediaRoot.clear();
    if (!settings.mediaRootOverride.isEmpty()) {
        detectedMediaRoot = settings.mediaRootOverride;
    } else {
        detectedMediaRoot = locateMediaRootUnder(dbRoot);
        if (detectedMediaRoot.isEmpty()) detectedMediaRoot = dbRoot;
    }

    if (msgstore.isEmpty()) {
        warn(QString("No msgstore found under %1").arg(dbRoot));
        exitCode = TransferExitCode::ParseFailed;
        return false;
    }

    info(QString("Parsing msgstore at %1 (wa.db: %2, media root: %3)")
         .arg(msgstore, waDb.isEmpty() ? "(none)" : waDb, detectedMediaRoot));

    // Direct use of finalized ChatParser overload
    std::vector<ChatThread> parsed =
        parser->parse(msgstore.toStdString(),
                      keyPath.toStdString(),
                      waDb.toStdString(),
                      detectedMediaRoot.toStdString());

    threads = std::move(parsed);

    info(QString("Parsed %1 chats. %2").arg(threads.size()).arg(summarizeThreads()));
    tickProgress(phaseParse.end);
    return true;
}

bool TransferOrchestrator::stepExportSnapshot() {
    setPhase("Export", phaseExport.start);

    if (!exporter) exporter = new ChatExporter();

    if (threads.empty()) {
        warn("No threads found; skipping snapshot export.");
        tickProgress(phaseExport.end);
        return true;
    }

    QString out = settings.exportJsonPath;
    if (out.isEmpty()) out = tmp("transfer_export.json");

    info(QString("Exporting snapshot to %1").arg(out));

    // Placeholder: adjust to your ChatExporter API when finalized
    // Here, we try a reflective call; otherwise skip gracefully.
    bool ok = true;

    if (exporter->metaObject()->indexOfMethod("exportJson(std::vector<ChatThread>,QString,std::function<void(int)>,std::function<void(QString)>)") >= 0) {
        std::function<void(int)> prog = [this](int p){ tickProgress(mapPhaseProgress(p)); };
        std::function<void(QString)> log = [this](const QString& l){ info(l); };

        QVariant ret;
        bool invoked = QMetaObject::invokeMethod(
            exporter, "exportJson", Qt::DirectConnection,
            Q_RETURN_ARG(QVariant, ret),
            Q_ARG(std::vector<ChatThread>, threads),
            Q_ARG(QString, out),
            Q_ARG(SimpleProgressFn, prog),
            Q_ARG(LogFn, log)
        );
        ok = invoked ? ret.toBool() : false;
    } else if (exporter->metaObject()->indexOfMethod("exportJson(std::vector<ChatThread>,QString)") >= 0) {
        QVariant ret;
        bool invoked = QMetaObject::invokeMethod(
            exporter, "exportJson", Qt::DirectConnection,
            Q_RETURN_ARG(QVariant, ret),
            Q_ARG(std::vector<ChatThread>, threads),
            Q_ARG(QString, out)
        );
        ok = invoked ? ret.toBool() : false;
    } else {
        warn("ChatExporter::exportJson not implemented; skipping export.");
        ok = true;
    }

    if (!ok) {
        exitCode = TransferExitCode::ExportFailed;
        error("Export failed.");
        return false;
    }

    tickProgress(phaseExport.end);
    return true;
}

bool TransferOrchestrator::stepBuildIOSPreview() {
    setPhase("Build iOS preview", phaseIOSBuild.start);

    if (threads.empty()) {
        warn("No threads to build; skipping iOS preview build.");
        tickProgress(phaseIOSBuild.end);
        return true;
    }

    if (!iosBuilder) iosBuilder = new IOSBuilder();

    QString target = settings.iosBuildTarget;
    if (target.isEmpty()) target = tmp("ios_preview");

    // Map orchestrator settings to finalized IOSBuilder API
    iosBuilder->setOutputPath(target.toStdString());
    iosBuilder->setVerboseLogging(settings.verboseLogs);

    IOSBuilderSettings xfer{};
    xfer.skipVideos    = settings.skipVideosEnabled;
    xfer.enableHashing = settings.enableHashing;
    xfer.hashAlgorithm = "sha256"; // baseline; extend TransferSettings later if you want algo control
    iosBuilder->setTransferSettings(xfer);

    // Provide chat data
    iosBuilder->loadChatData(threads);

    // Try letting IOSBuilder know about the media root if the API exists
    if (iosBuilder->metaObject()->indexOfMethod("setMediaRoot(QString)") >= 0) {
    QMetaObject::invokeMethod(iosBuilder, "setMediaRoot", Qt::DirectConnection, Q_ARG(QString, detectedMediaRoot));
}

    // Fast-path optimization: if ChatParser was AndroidExtractor, take its absoluteMediaMap directly
    if (auto ae = dynamic_cast<AndroidExtractor*>(parser)) {
        std::map<std::string, std::string> absMap = ae->getAbsoluteMediaMap();
        if (!absMap.empty()) {
            iosBuilder->setMediaMap(absMap);
            if (settings.verboseLogs) {
                info(QString("Using absolute media map directly from AndroidExtractor (%1 entries)")
                     .arg((qulonglong)absMap.size()));
            }
            info(QString("Building iOS-style preview at %1").arg(target));
            const bool okFast = iosBuilder->buildAll();
            if (!okFast) {
                exitCode = TransferExitCode::IOSBuildFailed;
                error("Failed to build iOS preview.");
                return false;
            }
            tickProgress(phaseIOSBuild.end);
            return true;
        }
    }

    // Generic fallback: Build a media map (messageId -> absolute source path)
    // 1) If msg.mediaPath is an existing file as-is, treat it as absolute.
    // 2) If it's relative (or not found), try detectedMediaRoot and common roots to form an absolute path.
    std::map<std::string, std::string> mediaMapAbs;
    size_t candidates = 0, accepted = 0;

    // Candidate roots to try for joining relative media paths
    QStringList roots;
    if (!settings.mediaRootOverride.isEmpty()) roots << settings.mediaRootOverride;
    if (!detectedMediaRoot.isEmpty()) roots << detectedMediaRoot;
    roots << tmp("extracted") << tmp("android_pull");

    // Normalize roots by resolving the real WhatsApp/Media base under them
    QStringList mediaBases;
    mediaBases.reserve(roots.size());
    for (const QString& r : roots) {
        QString base = locateMediaRootUnder(r);
        if (base.isEmpty()) base = r; // fallback to raw root
        if (!base.isEmpty() && dirExists(base)) {
            mediaBases << base;
        }
    }

    for (const auto& t : threads) {
        for (const auto& m : t.messages) {
            if (m.messageId.empty()) continue;
            if (m.mediaPath.empty()) continue;

            ++candidates;

            const QString msgPath = QString::fromStdString(m.mediaPath);
            // Case 1: already absolute and exists
            if (!isRelativeMediaPath(msgPath) && QFileInfo::exists(msgPath) && QFileInfo(msgPath).isFile()) {
                mediaMapAbs[m.messageId] = m.mediaPath;
                ++accepted;
                continue;
            }

            // Case 2: resolve against mediaBases
            bool found = false;
            for (const QString& base : mediaBases) {
                QString joined = QDir(base).filePath(msgPath);
                if (QFileInfo::exists(joined) && QFileInfo(joined).isFile()) {
                    mediaMapAbs[m.messageId] = joined.toStdString();
                    ++accepted;
                    found = true;
                    break;
                }
            }

            // Optional heuristic: if msgPath already contains "WhatsApp/Media", try trimming and rejoin.
            if (!found && msgPath.contains("WhatsApp", Qt::CaseInsensitive) && msgPath.contains("Media", Qt::CaseInsensitive)) {
                QString trimmed = msgPath;
                int idx = trimmed.indexOf("WhatsApp", 0, Qt::CaseInsensitive);
                if (idx >= 0) {
                    trimmed = trimmed.mid(idx);
                    for (const QString& base : mediaBases) {
                        QString joined = QDir(base).filePath(trimmed);
                        if (QFileInfo::exists(joined) && QFileInfo(joined).isFile()) {
                            mediaMapAbs[m.messageId] = joined.toStdString();
                            ++accepted;
                            found = true;
                            break;
                        }
                    }
                }
            }
        }
    }

    if (settings.verboseLogs) {
        info(QString("Media candidates: %1, resolved to absolute: %2")
             .arg((qulonglong)candidates).arg((qulonglong)accepted));
    }

    // Inject absolute media map (IOSBuilder will prefer this and fallback to msg.mediaPath when missing)
    if (!mediaMapAbs.empty()) {
        iosBuilder->setMediaMap(mediaMapAbs);
    }

    info(QString("Building iOS-style preview at %1").arg(target));
    const bool ok = iosBuilder->buildAll(); // handles sqlite, media copy, plists, manifest

    if (!ok) {
        exitCode = TransferExitCode::IOSBuildFailed;
        error("Failed to build iOS preview.");
        return false;
    }

    tickProgress(phaseIOSBuild.end);
    return true;
}

bool TransferOrchestrator::stepComputeMediaDiagnostics() {
    setPhase("Media diagnostics", phaseMediaDiag.start);

    if (!fileUtils) fileUtils = new FileUtils();

    if (threads.empty()) {
        info("No threads to analyze for media diagnostics.");
        tickProgress(phaseMediaDiag.end);
        return true;
    }

    // Simple pass: probe media entries to attach basic notes to ChatMessage
    int totalMsgs = 0;
    for (const auto& t : threads) totalMsgs += static_cast<int>(t.messages.size());

    int processed = 0;
    for (auto& t : threads) {
        for (auto& m : t.messages) {
            if (isCanceled()) return false;

            if (!m.mediaPath.empty()) {
                // Probe metadata via MediaPreviewer (non-blocking enough for preview)
                MediaPreview mini = MediaPreviewer::loadPreview(QString::fromStdString(m.mediaPath), 0);
                // Attach minimal diagnostic if available
                if (!mini.diagnosticNote.isEmpty()) {
                   m.diagnosticNote = mini.diagnosticNote.toStdString();
                }
            }

            processed++;
            int p = (totalMsgs > 0) ? (processed * 100 / totalMsgs) : 100;
            tickProgress(mapPhaseProgress(p));
        }
    }

    tickProgress(phaseMediaDiag.end);
    return true;
}

bool TransferOrchestrator::stepComputeRestorePreview() {
    setPhase("Preview scoring", phasePreview.start);

    previewer.setEmojiEnabled(settings.emojiRenderingEnabled);
    previewer.ingestThreads(threads);

    info("Computing section scores and per-chat fidelity...");
    bool ok = previewer.compute(
        [this](int p){ tickProgress(mapPhaseProgress(p)); },
        [this](const QString& l){ info(l); }
    );

    if (!ok) {
        exitCode = TransferExitCode::PreviewFailed;
        error("Fidelity computation failed.");
        return false;
    }

    info(summarizePreview());
    tickProgress(phasePreview.end);
    return true;
}

// ----------------------------------------------------------------------------
// Helpers
// ----------------------------------------------------------------------------

void TransferOrchestrator::setupPhases() {
    // Allocate weighted spans that roughly reflect cost
    int pos = 0;
    auto alloc = [&](Phase& ph, int span, const QString& nm){
        ph.name = nm;
        ph.start = pos;
        ph.end = qMin(100, pos + span);
        pos = ph.end;
    };
    alloc(phasePrepare,   4,  "Prepare");
    alloc(phaseDetect,    4,  "Detect");
    alloc(phasePull,      10, "Pull backup");
    alloc(phaseExtract,   10, "Extract");
    alloc(phaseParse,     20, "Parse");
    alloc(phaseExport,    8,  "Export");
    alloc(phaseIOSBuild,  14, "iOS build");
    alloc(phaseMediaDiag, 12, "Media diag");
    alloc(phasePreview,   18, "Preview scoring");

    currentPhase = Phase{};
    currentBaseProgress = 0;
    currentAbsoluteProgress = 0;
    emit progressUpdated(0);
}

void TransferOrchestrator::setPhase(const QString& name, int baseProgress) {
    currentPhase.name = name;
    currentBaseProgress = baseProgress;
    if (settings.verboseLogs) {
        info(QString("— Phase: %1 —").arg(name));
    }
}

int TransferOrchestrator::mapPhaseProgress(int local0to100) const {
    // Map local fractional progress into absolute [start,end] of the current phase
    const Phase* ph = nullptr;
    const QString& nm = currentPhase.name;
    if (nm == phasePrepare.name)       ph = &phasePrepare;
    else if (nm == phaseDetect.name)   ph = &phaseDetect;
    else if (nm == phasePull.name)     ph = &phasePull;
    else if (nm == phaseExtract.name)  ph = &phaseExtract;
    else if (nm == phaseParse.name)    ph = &phaseParse;
    else if (nm == phaseExport.name)   ph = &phaseExport;
    else if (nm == phaseIOSBuild.name) ph = &phaseIOSBuild;
    else if (nm == phaseMediaDiag.name)ph = &phaseMediaDiag;
    else if (nm == phasePreview.name)  ph = &phasePreview;

    if (!ph) return qBound(0, local0to100, 100);

    int span = ph->end - ph->start;
    int mapped = ph->start + (qBound(0, local0to100, 100) * span) / 100;
    return qBound(0, mapped, 100);
}

void TransferOrchestrator::tickProgress(int absolute, const QString& note) {
    int clamped = qBound(0, absolute, 100);
    if (clamped != currentAbsoluteProgress) {
        currentAbsoluteProgress = clamped;
        emit progressUpdated(currentAbsoluteProgress);
    }
    if (!note.isEmpty() && settings.verboseLogs) {
        emit logMessage(note);
    }
}

void TransferOrchestrator::info(const QString& msg) {
    emit logMessage(msg);
}

void TransferOrchestrator::warn(const QString& msg) {
    emit logMessage(QString("[WARN] %1").arg(msg));
}

void TransferOrchestrator::error(const QString& msg) {
    emit logMessage(QString("[ERROR] %1").arg(msg));
    // Capture lastError if you want; left simple for now.
}

void TransferOrchestrator::infoElapsed(const QString& label) {
    qint64 ms = timer.elapsed();
    emit logMessage(QString("%1 — elapsed %2 ms").arg(label).arg(ms));
}

bool TransferOrchestrator::isCanceled() const {
    return cancelFlag.load(std::memory_order_relaxed);
}

// ----------------------------------------------------------------------------
// Environment/paths
// ----------------------------------------------------------------------------

QString TransferOrchestrator::workingDir() const {
    if (!settings.tempRoot.isEmpty()) return settings.tempRoot;

    // Default to a safe app-specific temp
    QString base = QStandardPaths::writableLocation(QStandardPaths::TempLocation);
    if (base.isEmpty()) base = QDir::tempPath();
    return QDir(base).filePath("BoundlessTransfer");
}

QString TransferOrchestrator::tmp(const QString& rel) const {
    return QDir(workingDir()).filePath(rel);
}

QString TransferOrchestrator::pathJoin(const QString& a, const QString& b) const {
    return QDir(a).filePath(b);
}

// ----------------------------------------------------------------------------
// Filesystem helpers
// ----------------------------------------------------------------------------

bool TransferOrchestrator::ensureWorkingFolders() {
    QString root = workingDir();
    if (!mkpath(root)) return false;

    // Clean subfolders for a fresh run
    rmrf(tmp("android_pull"));
    rmrf(tmp("extracted"));
    rmrf(tmp("ios_preview"));

    // Recreate
    mkpath(tmp("android_pull"));
    mkpath(tmp("extracted"));
    mkpath(tmp("ios_preview"));
    return true;
}

bool TransferOrchestrator::fileExists(const QString& p) const {
    return QFileInfo::exists(p) && QFileInfo(p).isFile();
}

bool TransferOrchestrator::dirExists(const QString& p) const {
    QFileInfo fi(p);
    return fi.exists() && fi.isDir();
}

bool TransferOrchestrator::mkpath(const QString& d) const {
    QDir dir;
    if (dir.mkpath(d)) return true;
    return QDir(d).exists();
}

bool TransferOrchestrator::rmrf(const QString& d) const {
    QDir dir(d);
    if (!dir.exists()) return true;
    return dir.removeRecursively();
}

// ----------------------------------------------------------------------------
// ADB helpers
// ----------------------------------------------------------------------------

bool TransferOrchestrator::adbAvailable(QString* descOut) const {
#ifdef Q_OS_WIN
    QString adb = settings.adbPath.isEmpty() ? "adb.exe" : settings.adbPath;
#else
    QString adb = settings.adbPath.isEmpty() ? "adb" : settings.adbPath;
#endif
    QProcess p;
    p.setProgram(adb);
    p.setArguments({ "version" });
    p.start();
    if (!p.waitForFinished(1200)) {
        if (descOut) *descOut = "timeout";
        return false;
    }
    QString out = QString::fromUtf8(p.readAll());
    if (descOut) *descOut = out.trimmed();
    return out.contains("Android Debug Bridge", Qt::CaseInsensitive);
}

bool TransferOrchestrator::waitForAdbDevice(QString* modelOut, int timeoutMs) const {
#ifdef Q_OS_WIN
    QString adb = settings.adbPath.isEmpty() ? "adb.exe" : settings.adbPath;
#else
    QString adb = settings.adbPath.isEmpty() ? "adb" : settings.adbPath;
#endif
    QElapsedTimer t;
    t.start();

    while (t.elapsed() < timeoutMs) {
        if (isCanceled()) return false;

        QProcess p;
        p.setProgram(adb);
        p.setArguments({ "devices", "-l" });
        p.start();
        if (!p.waitForFinished(1200)) {
            QThread::msleep(200);
            continue;
        }

        QString out = QString::fromUtf8(p.readAll());
        QStringList lines = out.split('\n', Qt::SkipEmptyParts);
        for (const QString& raw : lines) {
            const QString line = raw.trimmed();
            if (line.startsWith("List of devices")) continue;
            if (line.isEmpty()) continue;
            if (line.contains("offline") || line.contains("unauthorized")) continue;
            if (!line.contains("device")) continue;

            int idx = line.indexOf("model:");
            QString model = "Android Device";
            if (idx >= 0) {
                model = line.mid(idx + 6);
                int space = model.indexOf(' ');
                if (space > 0) model = model.left(space);
                model.replace('_', ' ');
                model = model.trimmed();
            }
            if (modelOut) *modelOut = model;
            return true;
        }
        QThread::msleep(250);
    }
    return false;
}

// ----------------------------------------------------------------------------
// Summaries
// ----------------------------------------------------------------------------

QString TransferOrchestrator::summarizeThreads() const {
    size_t msgs = 0, media = 0;
    for (const auto& t : threads) {
        msgs += t.messages.size();
        for (const auto& m : t.messages) {
            if (!m.mediaPath.empty()) media++;
        }
    }
    return QString("Messages: %1, Media: %2").arg((qulonglong)msgs).arg((qulonglong)media);
}

QString TransferOrchestrator::summarizePreview() const {
    int overall = previewer.getFidelityScore();
    auto secs = previewer.getSectionScores();
    QStringList parts;
    parts << QString("Overall: %1%").arg(overall);
    for (const auto& s : secs) {
        parts << QString("%1=%2%").arg(QString::fromStdString(s.name)).arg(s.score);
    }
    return QString("Fidelity — %1").arg(parts.join(", "));
}

// ----------------------------------------------------------------------------
// Discovery helpers (DB and media roots)
// ----------------------------------------------------------------------------

QString TransferOrchestrator::locateMsgstoreUnder(const QString& root) const {
    // Common places after extraction/pull
    const QStringList candidates = {
        "msgstore.db",
        "msgstore.sqlite",
        "Databases/msgstore.db",
        "Databases/msgstore.sqlite",
        "apps/com.whatsapp/db/msgstore.db",       // some vendor tools
        "apps/com.whatsapp/db/msgstore.sqlite",
        "data/com.whatsapp/databases/msgstore.db" // generic pulls
    };
    for (const auto& rel : candidates) {
        QString path = QDir(root).filePath(rel);
        if (fileExists(path)) return path;
    }
    // Heuristic: scan for first file named msgstore*.db under root
    QDir base(root);
    QString found;
    std::function<void(const QDir&)> scan = [&](const QDir& d){
        if (!found.isEmpty()) return;
        QFileInfoList list = d.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
        for (const QFileInfo& fi : list) {
            if (fi.isDir()) {
                scan(QDir(fi.filePath()));
            } else if (fi.isFile()) {
                const QString name = fi.fileName().toLower();
                if (name.startsWith("msgstore") && name.endsWith(".db")) {
                    found = fi.filePath();
                    return;
                }
            }
            if (!found.isEmpty()) return;
        }
    };
    scan(base);
    return found;
}

QString TransferOrchestrator::locateWaDbUnder(const QString& root) const {
    const QStringList candidates = {
        "wa.db",
        "Databases/wa.db",
        "apps/com.whatsapp/db/wa.db",
        "data/com.whatsapp/databases/wa.db"
    };
    for (const auto& rel : candidates) {
        QString path = QDir(root).filePath(rel);
        if (fileExists(path)) return path;
    }
    // Heuristic scan
    QDir base(root);
    QString found;
    std::function<void(const QDir&)> scan = [&](const QDir& d){
        if (!found.isEmpty()) return;
        QFileInfoList list = d.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
        for (const QFileInfo& fi : list) {
            if (fi.isDir()) {
                scan(QDir(fi.filePath()));
            } else if (fi.isFile()) {
                const QString name = fi.fileName().toLower();
                if (name == "wa.db") {
                    found = fi.filePath();
                    return;
                }
            }
            if (!found.isEmpty()) return;
        }
    };
    scan(base);
    return found;
}

QString TransferOrchestrator::locateMediaRootUnder(const QString& root) const {
    // Try common layouts first
    const QStringList direct = {
        "WhatsApp/Media",
        "Android/media/com.whatsapp/WhatsApp/Media",
        "storage/emulated/0/WhatsApp/Media",
        "data/com.whatsapp/files/Media"
    };
    for (const QString& rel : direct) {
        const QString p = QDir(root).filePath(rel);
        if (dirExists(p)) return p;
    }

    // Heuristic: walk the tree to find a folder named "Media" whose parent is "WhatsApp"
    QDir base(root);
    QString found;
    std::function<void(const QDir&)> scan = [&](const QDir& d){
        if (!found.isEmpty()) return;
        QFileInfoList list = d.entryInfoList(QDir::NoDotAndDotDot | QDir::AllEntries);
        for (const QFileInfo& fi : list) {
            if (fi.isDir()) {
                const QString name = fi.fileName();
                if (name.compare("Media", Qt::CaseInsensitive) == 0) {
                    QDir parentDir = QFileInfo(d.path()).dir();
                    const QString parentName = QFileInfo(d.path()).fileName();
                    if (parentName.compare("WhatsApp", Qt::CaseInsensitive) == 0) {
                        found = d.filePath("Media");
                        return;
                    }
                }
                scan(QDir(fi.filePath()));
                if (!found.isEmpty()) return;
            }
        }
    };
    scan(base);
    return found;
}

bool TransferOrchestrator::isRelativeMediaPath(const QString& p) {
#ifdef Q_OS_WIN
    // Windows absolute examples: "C:\...", "\\server\share\..."
    if (p.startsWith("\\\\") || (p.length() >= 2 && p[1] == ':' )) return false;
    return !p.startsWith('/');
#else
    return !p.startsWith('/');
#endif
}