#ifndef FILEUTILS_H
#define FILEUTILS_H

#include <QString>
#include <QByteArray>
#include <functional>
#include <QSet>
#include <string>
#include "common/CommonTypes.h"

class FileUtils {
public:
    // Copy a single file with policy (skipVideos, hashing). Computes hash while copying when enabled.
    static bool copyFileWithOptions(const QString& src,
                                    const QString& dst,
                                    const TransferSettings& settings,
                                    QByteArray* outHash = nullptr,
                                    QString* errorMsg = nullptr,
                                    ProgressFn progress = nullptr);

    // Copy a whole directory tree (recursive). Applies policy to each file. Progress per-file/chunk.
    static bool copyDirectoryRecursive(const QString& srcDir,
                                       const QString& dstDir,
                                       const TransferSettings& settings,
                                       QString* errorMsg = nullptr,
                                       ProgressFn progress = nullptr);

    // Policy check (e.g., skip videos)
    static bool shouldSkipByPolicy(const QString& path, const TransferSettings& settings);

    // Standalone hashing helper
    static QByteArray computeFileHash(const QString& path,
                                      const QString& algo,
                                      QString* errorMsg = nullptr,
                                      ProgressFn progress = nullptr);

    // ✅ New helpers for project-wide use
    static bool fileExists(const QString& path);
    static bool dirExists(const QString& path);
    static QString joinPath(const QString& base, const QString& rel);
    // Project-wide SHA256 helper
static QByteArray SHA256(const QByteArray& data);

    // Extract filename from a full path (cross-platform safe)
    static std::string filenameOnly(const std::string& path);

private:
    static int resolveAlgo(const QString& algo);   // Returns QCryptographicHash::Algorithm as int
    static bool ensureParentDir(const QString& filePath, QString* errorMsg);
    static const QSet<QString>& videoExtensions(); // Lowercase extensions (no dot)
};

#endif // FILEUTILS_H