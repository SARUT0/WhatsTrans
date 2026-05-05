#pragma once
#include <QString>
#include <functional>
#include <string>

// Shared transfer policy across modules
struct TransferSettings {
    // Behavioral toggles (orchestrator-level)
    bool skipVideosEnabled = false;     // Omit videos during media handling
    bool emojiRenderingEnabled = true;  // Render emoji in preview
    bool verboseLogs = true;            // Emit verbose logs

    // File-level copy policy (used by FileUtils, IOSBuilder)
    bool skipVideos = true;             // Enforce “Skip Videos” during file copy
    bool enableHashing = true;          // Hash files during copy
    QString hashAlgorithm = "sha256";   // md5 | sha1 | sha256

    // External tools and paths
    QString adbPath;             // Optional override for ADB executable
    QString tempRoot;            // Working directory root
    QString exportJsonPath;      // Destination for JSON snapshot
    QString androidBackupPath;   // Android backup archive (.tar)
    QString iosBuildTarget;      // Target directory for iOS-style preview
    QString mediaRootOverride;   // Optional override for media root

    // Reserved for future-proofing
    int reserved0 = 0;
    int reserved1 = 0;
    QString reservedStr0;
    QString reservedStr1;
};

// Unified progress callback for file operations
using ProgressFn = std::function<void(const QString& relPath, qint64 bytesCopied, qint64 totalBytes)>;

// Simple progress callback for extractors or percentage-based flows
using SimpleProgressFn = std::function<void(int)>;

// Tar-specific progress callback for byte-level extraction
using TarProgressFn = std::function<void(const std::string& filename,
                                         size_t bytesExtracted,
                                         size_t totalBytes)>;

// Logging callback for status and diagnostics
using LogFn = std::function<void(QString)>;
