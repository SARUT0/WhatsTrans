#include "core/DeviceManager.h"
#include "utils/Logger.h"

#include <QStringList>
#include <QRegularExpression>

DeviceManager::DeviceManager(QObject* parent)
    : QObject(parent)
    , iosDeviceInfo("iOS detection not implemented")
{
    // Stream stdout chunks as they arrive
    connect(&_process, &QProcess::readyReadStandardOutput, this, [this]() {
        QByteArray chunk = _process.readAllStandardOutput();
        QString text = QString::fromUtf8(chunk);
        _outputBuffer += text;

        // Split into complete lines; keep trailing partial line in buffer
        QStringList lines = _outputBuffer.split('\n');
        bool endsWithNewline = _outputBuffer.endsWith('\n');
        _outputBuffer = endsWithNewline ? "" : lines.takeLast();

        for (const QString& line : lines) {
            parseDeviceLine(line);
        }
    });

    // Handle process completion
    connect(&_process,
            QOverload<int, QProcess::ExitStatus>::of(&QProcess::finished),
            this,
            [this](int exitCode, QProcess::ExitStatus) {
        if (exitCode == 0 && !androidDeviceInfo.isEmpty()) {
            logInfo(QString("✅ Android device detected: %1").arg(androidDeviceInfo));
        }
        else if (exitCode == 0) {
            logError("⚠️ No Android device found.");
        }
        else {
            logError(QString("❌ adb exited with code %1").arg(exitCode));
        }

        if (_progress) _progress(100);
    });

    // Handle errors launching the process
    connect(&_process, &QProcess::errorOccurred, this, [this](QProcess::ProcessError error) {
        logError(QString("❌ adb process error: %1").arg(error));
        if (_progress) _progress(100);
    });
}

void DeviceManager::setLogCallback(LogFn log) {
    _log = std::move(log);
}

void DeviceManager::setProgressCallback(OverallProgressFn progress) {
    _progress = std::move(progress);
}

bool DeviceManager::detectAndroidDevice() {
    if (_progress) _progress(0);
    logInfo("🔍 Detecting Android device via ADB...");
    androidDeviceInfo.clear();
    _outputBuffer.clear();
    _process.start("adb", QStringList{"devices", "-l"});
    return true;
}

bool DeviceManager::detectIOSDevice() {
    if (_progress) _progress(0);
    logInfo("🔍 iOS device detection not implemented.");
    iosDeviceInfo = "iOS detection not implemented";
    if (_progress) _progress(100);
    return false;
}

QString DeviceManager::getAndroidInfo() const {
    return androidDeviceInfo;
}

QString DeviceManager::getIOSInfo() const {
    return iosDeviceInfo;
}

void DeviceManager::logInfo(const QString& msg) const {
    if (_log) _log(msg);
    else    logger.log(msg.toStdString());
}

void DeviceManager::logError(const QString& msg) const {
    if (_log) _log(msg);
    else    logger.logError(msg.toStdString());
}

void DeviceManager::parseDeviceLine(const QString& line) {
    QString trimmed = line.trimmed();
    if (trimmed.isEmpty() || trimmed.contains("List of devices")) return;
    if (!trimmed.contains("device")) return;

    // Try extracting text after "model:"
    QRegularExpression re("model:([^ ]+)");
    auto match = re.match(trimmed);
    if (match.hasMatch()) {
        androidDeviceInfo = match.captured(1);
    }
    else {
        // Fallback: first token is the serial or identifier
        QStringList parts = trimmed.split(QRegularExpression("\\s+"));
        if (!parts.isEmpty()) {
            androidDeviceInfo = parts.first();
        }
    }
}