#include "core/AndroidAutoBackup.h"
#include "utils/Logger.h"
#include "utils/FileUtils.h"

#include <cstdlib>
#include <thread>
#include <chrono>

static constexpr int kMaxChecks = 30;
static constexpr auto kDelay = std::chrono::seconds(1);

AndroidAutoBackup::AndroidAutoBackup(QObject* parent)
    : QObject(parent)
{}

void AndroidAutoBackup::setLogCallback(LogFn log) {
    _log = std::move(log);
}

void AndroidAutoBackup::setProgressCallback(OverallProgressFn progress) {
    _progress = std::move(progress);
}

void AndroidAutoBackup::logInfo(const QString& msg) const {
    if (_log) {
        _log(msg);
    } else {
        logger.log(msg.toStdString());
    }
}

void AndroidAutoBackup::logError(const QString& msg) const {
    if (_log) {
        _log(msg);
    } else {
        logger.logError(msg.toStdString());
    }
}

void AndroidAutoBackup::reportProgress(int pct) const {
    if (_progress) {
        _progress(pct);
    }
}

bool AndroidAutoBackup::isDeviceConnected() const {
    logInfo("🔌 Checking for connected Android device via ADB...");
    int result = std::system("adb get-state > nul 2>&1");
    if (result == 0) {
        logInfo("✅ Android device detected.");
        return true;
    } else {
        logError("❌ No Android device connected.");
        return false;
    }
}

bool AndroidAutoBackup::runBackup(const QString& outputDir) {
    if (!isDeviceConnected()) {
        return false;
    }

    QString abFileQ = FileUtils::joinPath(outputDir, "whatsapp.ab");
    std::string backupFile = abFileQ.toStdString();

    logInfo("📦 Initiating WhatsApp auto-backup via ADB...");
    std::string cmd = "adb backup -f \"" + backupFile + "\" com.whatsapp";
    int exitCode = std::system(cmd.c_str());
    if (exitCode != 0) {
        logError(QString("❌ ADB backup failed (code %1)").arg(exitCode));
        return false;
    }

    for (int i = 0; i < kMaxChecks; ++i) {
        if (FileUtils::fileExists(abFileQ)) {
            logInfo("✅ Backup file created: " + abFileQ);
            reportProgress(100);
            return true;
        }
        int pct = static_cast<int>((i * 100) / (kMaxChecks - 1));
        reportProgress(pct);
        std::this_thread::sleep_for(kDelay);
    }

    logError("❌ Backup file not found after timeout: " + abFileQ);
    reportProgress(0);
    return false;
}
