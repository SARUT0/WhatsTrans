#include "utils/MinimalTarExtractor.h"
#include "utils/Logger.h"

#include <filesystem>
#include <fstream>
#include <vector>
#include <algorithm>
#include <cstring>
#include <QFileInfo>
#include <QStringList>
#include "common/CommonTypes.h"

namespace fs = std::filesystem;
static constexpr size_t kBlockSize = 512;

struct TarEntry {
    std::string name;
    size_t size;
};

MinimalTarExtractor::MinimalTarExtractor(QObject* parent)
    : QObject(parent)
{}

void MinimalTarExtractor::setTargetDir(const QString& targetDir) {
    _targetDir = targetDir.toStdString();
}

bool MinimalTarExtractor::extract(const QString& tarPath) {
    return extract(tarPath, false, nullptr, nullptr);
}

bool MinimalTarExtractor::extract(const QString& tarPath,
                                  bool skipVideos,
                                  SimpleProgressFn progress,
                                  LogFn log)
{
    const std::string archive = tarPath.toStdString();
    std::ifstream tar(archive, std::ios::binary);
    if (!tar) {
        QString msg = QString("❌ Cannot open TAR file: %1").arg(tarPath);
        if (log) log(msg);
        else logger.logError(msg.toStdString());
        return false;
    }

    std::vector<TarEntry> entries;
    while (true) {
        char header[kBlockSize];
        tar.read(header, kBlockSize);
        if (!tar || header[0] == '\0') break;

        std::string name(header, header + 100);
        name.resize(name.find('\0'));

        std::string sizeStr(header + 124, header + 124 + 12);
        size_t fileSize = std::strtoull(sizeStr.c_str(), nullptr, 8);

        entries.push_back({name, fileSize});

        size_t skipBytes = ((fileSize + kBlockSize - 1) / kBlockSize) * kBlockSize;
        tar.seekg(skipBytes, std::ios::cur);
    }
    tar.close();

    const int total = static_cast<int>(entries.size());
    for (int i = 0; i < total; ++i) {
        const auto& e = entries[i];
        const std::string& name = e.name;

        if (skipVideos) {
            std::string ext = fs::path(name).extension().string();
            std::transform(ext.begin(), ext.end(), ext.begin(), ::tolower);
            if (ext == ".mp4" || ext == ".mov") {
                if (log) log(QString("⏭ Skipping video: %1")
                                .arg(QString::fromStdString(name)));
                if (progress && (i % 5 == 0 || i == total - 1)) {
                    progress((i + 1) * 100 / total);
                }
                continue;
            }
        }

        fs::path outPath = fs::path(_targetDir) / name;
        try { fs::create_directories(outPath.parent_path()); } catch (...) {}

        if (log) log(QString("📦 Extracting: %1")
                        .arg(QString::fromStdString(name)));

        bool ok = extractSingle(archive, name, outPath.string(), nullptr);
        if (!ok && log) {
            log(QString("❌ Failed to extract: %1")
                    .arg(QString::fromStdString(name)));
        }

        if (progress && (i % 5 == 0 || i == total - 1)) {
            progress((i + 1) * 100 / total);
        }
    }

    return true;
}

bool MinimalTarExtractor::extract(const QString& tarPath,
                                  const QStringList& entryNames,
                                  bool skipVideos,
                                  SimpleProgressFn progress,
                                  LogFn log)
{
    const std::string archive = tarPath.toStdString();
    const int total = entryNames.size();
    bool allOk = true;

    for (int i = 0; i < total; ++i) {
        const QString qEntry = entryNames.at(i);
        const std::string entry = qEntry.toStdString();

        if (skipVideos) {
            QString ext = QFileInfo(qEntry).suffix().toLower();
            if (ext == "mp4" || ext == "mov") {
                if (log) log(QString("⏭ Skipping video: %1").arg(qEntry));
                if (progress) progress((i + 1) * 100 / total);
                continue;
            }
        }

        fs::path outPath = fs::path(_targetDir) / entry;
        try { fs::create_directories(outPath.parent_path()); } catch (...) {}

        if (log) log(QString("📦 Extracting: %1").arg(qEntry));

        bool ok = extractSingle(archive, entry, outPath.string(), nullptr);
        if (!ok) {
            allOk = false;
            if (log) log(QString("❌ Failed to extract: %1").arg(qEntry));
        }

        if (progress) {
            progress((i + 1) * 100 / total);
        }
    }

    return allOk;
}

bool MinimalTarExtractor::extractSingle(const std::string& tarPath,
                                        const std::string& targetFilename,
                                        const std::string& outputPath,
                                        TarProgressFn progress)
{
    std::ifstream tar(tarPath, std::ios::binary);
    if (!tar) {
        logger.logError("❌ Cannot open TAR file: " + tarPath);
        return false;
    }

    auto normalize = [](std::string s) {
        std::replace(s.begin(), s.end(), '\\', '/');
        return s;
    };

    const std::string targetNorm = normalize(targetFilename);
    const std::string targetBase = fs::path(targetNorm).filename().string();

    char header[kBlockSize];
    while (tar.read(header, kBlockSize)) {
        std::string name(header, header + 100);
        name.resize(name.find('\0'));
        name = normalize(name);

        if (name.empty()) break;

        std::string sizeStr(header + 124, header + 124 + 12);
        size_t fileSize = std::strtoull(sizeStr.c_str(), nullptr, 8);

        bool match = (name == targetNorm)
                  || (fs::path(name).filename().string() == targetBase);

        if (match) {
            try { fs::create_directories(fs::path(outputPath).parent_path()); } catch (...) {}

            std::ofstream out(outputPath, std::ios::binary);
            if (!out) {
                logger.logError("❌ Cannot open output file: " + outputPath);
                return false;
            }

            size_t remaining = fileSize;
            size_t processed = 0;
            std::vector<char> buffer(kBlockSize);

            while (remaining > 0) {
                size_t toRead = std::min(kBlockSize, remaining);
                tar.read(buffer.data(), toRead);
                if (!tar) {
                    logger.logError("❌ Read error in TAR for: " + name);
                    return false;
                }
                out.write(buffer.data(), toRead);
                if (!out) {
                    logger.logError("❌ Write error to: " + outputPath);
                    return false;
                }
                remaining -= toRead;
                processed  += toRead;
                if (progress) {
                    progress(name, processed, fileSize);
                }
            }
            out.close();

            size_t pad = (kBlockSize - (fileSize % kBlockSize)) % kBlockSize;
            if (pad) tar.seekg(pad, std::ios::cur);

            logger.log("✅ Extracted: " + name + " → " + outputPath);
            return true;
        }

        size_t skipBlocks = ((fileSize + kBlockSize - 1) / kBlockSize);
        tar.seekg(skipBlocks * kBlockSize, std::ios::cur);
    }

    logger.logError("❌ File not found in TAR: " + targetFilename);
    return false;
}