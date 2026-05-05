#include "utils/FileUtils.h"

#include <QFile>
#include <QDir>
#include <QFileInfo>
#include <QDirIterator>
#include <QCryptographicHash>
#include <QIODevice>
#include <filesystem>
#include <QByteArrayView>

static constexpr qint64 kChunkSize = 1024 * 1024; // 1 MB

const QSet<QString>& FileUtils::videoExtensions() {
    static const QSet<QString> exts = {
        "mp4","mov","avi","mkv","3gp","webm","m4v","wmv","mpeg","mpg","flv","ts"
    };
    return exts;
}

int FileUtils::resolveAlgo(const QString& algo) {
    const QString a = algo.trimmed().toLower();
    if (a == "md5")   return static_cast<int>(QCryptographicHash::Md5);
    if (a == "sha1")  return static_cast<int>(QCryptographicHash::Sha1);
    return static_cast<int>(QCryptographicHash::Sha256); // default
}

bool FileUtils::ensureParentDir(const QString& filePath, QString* errorMsg) {
    QFileInfo fi(filePath);
    QDir dir = fi.dir();
    if (dir.exists()) return true;
    if (!dir.mkpath(".")) {
        if (errorMsg) *errorMsg = QString("Failed to create directory: %1").arg(dir.absolutePath());
        return false;
    }
    return true;
}

bool FileUtils::shouldSkipByPolicy(const QString& path, const TransferSettings& settings) {
    if (!settings.skipVideos) return false;
    const QString ext = QFileInfo(path).suffix().toLower();
    return videoExtensions().contains(ext);
}

bool FileUtils::copyFileWithOptions(const QString& src,
                                    const QString& dst,
                                    const TransferSettings& settings,
                                    QByteArray* outHash,
                                    QString* errorMsg,
                                    ProgressFn progress) {
    if (shouldSkipByPolicy(src, settings)) {
        if (progress) progress(src, 0, 0);
        if (outHash) outHash->clear();
        return true;
    }

    QFileInfo sfi(src);
    if (!sfi.exists() || !sfi.isFile()) {
        if (errorMsg) *errorMsg = QString("Source not found or not a file: %1").arg(src);
        return false;
    }

    if (!ensureParentDir(dst, errorMsg)) return false;

    QFile in(src);
    if (!in.open(QIODevice::ReadOnly)) {
        if (errorMsg) *errorMsg = QString("Failed to open source: %1").arg(src);
        return false;
    }

    QFile out(dst);
    if (!out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorMsg) *errorMsg = QString("Failed to open destination: %1").arg(dst);
        return false;
    }

    std::unique_ptr<QCryptographicHash> hasher;
    if (settings.enableHashing) {
        hasher = std::make_unique<QCryptographicHash>(
            static_cast<QCryptographicHash::Algorithm>(resolveAlgo(settings.hashAlgorithm)));
    }

    const qint64 total = sfi.size();
    qint64 copied = 0;
    QByteArray buffer;
    buffer.resize(static_cast<int>(kChunkSize));

    while (true) {
        const qint64 read = in.read(buffer.data(), buffer.size());
        if (read < 0) {
            if (errorMsg) *errorMsg = QString("Read error on: %1").arg(src);
            return false;
        }
        if (read == 0) break;

        if (hasher) hasher->addData(QByteArrayView(buffer.constData(), read));

        qint64 writeOffset = 0;
        while (writeOffset < read) {
            const qint64 written = out.write(buffer.constData() + writeOffset, read - writeOffset);
            if (written <= 0) {
                if (errorMsg) *errorMsg = QString("Write error on: %1").arg(dst);
                return false;
            }
            writeOffset += written;
        }

        copied += read;
        if (progress) progress(QFileInfo(src).fileName(), copied, total);
    }

    if (!out.flush()) {
        if (errorMsg) *errorMsg = QString("Flush error on: %1").arg(dst);
        return false;
    }
    out.close();
    in.close();

    if (hasher) {
        const QByteArray hash = hasher->result();
        if (outHash) *outHash = hash;
    } else if (outHash) {
        outHash->clear();
    }

    return true;
}

QByteArray FileUtils::computeFileHash(const QString& path,
                                      const QString& algo,
                                      QString* errorMsg,
                                      ProgressFn progress) {
    QFileInfo sfi(path);
    if (!sfi.exists() || !sfi.isFile()) {
        if (errorMsg) *errorMsg = QString("Source not found or not a file: %1").arg(path);
        return {};
    }

    QFile in(path);
    if (!in.open(QIODevice::ReadOnly)) {
        if (errorMsg) *errorMsg = QString("Failed to open: %1").arg(path);
        return {};
    }

    QCryptographicHash hasher(static_cast<QCryptographicHash::Algorithm>(resolveAlgo(algo)));
    const qint64 total = sfi.size();
    qint64 processed = 0;

    QByteArray buffer;
    buffer.resize(static_cast<int>(kChunkSize));

    while (true) {
        const qint64 read = in.read(buffer.data(), buffer.size());
        if (read < 0) {
            if (errorMsg) *errorMsg = QString("Read error on: %1").arg(path);
            return {};
        }
        if (read == 0) break;
        hasher.addData(QByteArrayView(buffer.constData(), read));
        processed += read;
        if (progress) progress(QFileInfo(path).fileName(), processed, total);
    }

    return hasher.result();
}

bool FileUtils::copyDirectoryRecursive(const QString& srcDir,
                                       const QString& dstDir,
                                       const TransferSettings& settings,
                                       QString* errorMsg,
                                       ProgressFn progress) {
    QDir src(srcDir);
    if (!src.exists()) {
        if (errorMsg) *errorMsg = QString("Source directory does not exist: %1").arg(srcDir);
        return false;
    }
    QDir dst(dstDir);
    if (!dst.exists() && !dst.mkpath(".")) {
        if (errorMsg) *errorMsg = QString("Failed to create destination directory: %1").arg(dstDir);
        return false;
    }

    bool ok = true;
    QString localError;

    QDirIterator it(srcDir, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const QString filePath = it.next();
        const QString relPath = src.relativeFilePath(filePath);
        const QString dstPath = dst.filePath(relPath);

        if (!ensureParentDir(dstPath, &localError)) {
            ok = false;
            if (errorMsg) *errorMsg = localError;
            break;
        }

        QByteArray hash;
        if (!copyFileWithOptions(filePath, dstPath, settings, &hash, &localError,
                                 progress ? [&](const QString&, qint64 b, qint64 t) {
                                     progress(relPath, b, t);
                                 } : ProgressFn())) {
            ok = false;
            if (errorMsg) *errorMsg = localError;
            break;
        }
    }

    return ok;
}
QByteArray FileUtils::SHA256(const QByteArray& data){
    QCryptographicHash hasher(QCryptographicHash::Sha256);
    hasher.addData(QByteArrayView(data));
    return hasher.result();
}

// --- New helpers for project-wide use ---
bool FileUtils::fileExists(const QString& path) {
    QFileInfo fi(path);
    return fi.exists() && fi.isFile();
}

bool FileUtils::dirExists(const QString& path) {
    QFileInfo fi(path);
    return fi.exists() && fi.isDir();
}

QString FileUtils::joinPath(const QString& base, const QString& rel) {
    return QDir(base).filePath(rel);
}

std::string FileUtils::filenameOnly(const std::string& path) {
    try {
        return std::filesystem::path(path).filename().string();
    } catch (...) {
        return path;
    }
}