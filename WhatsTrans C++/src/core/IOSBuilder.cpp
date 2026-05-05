#include "core/IOSBuilder.h"
#include "utils/Logger.h"
#include "common/CommonTypes.h"

// FileUtils and Qt are used only here (implementation), not in the header.
// This isolates Qt types from the rest of the core build and avoids ripple errors.
#include "utils/FileUtils.h"       // TransferSettings, copyFileWithOptions, shouldSkipByPolicy
#include <QString>
#include <QByteArray>

#include <iostream>
#include <fstream>
#include <filesystem>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <cctype>

#include <sqlite3.h>
#include <openssl/sha.h>

namespace fs = std::filesystem;

// ============================================================================
// ctor
// ============================================================================
IOSBuilder::IOSBuilder(QObject* parent) : QObject(parent) {
    outputPath = "ios_backup/";
    // Defaults align with Exact+Safe baseline.
    xferSettings.skipVideos   = false;        // videos transfer by default
    xferSettings.enableHashing = true;        // integrity baked in
    xferSettings.hashAlgorithm = "sha256";    // normalized lower
}

// ============================================================================
// Small utility
// ============================================================================
std::string IOSBuilder::toLowerAscii(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

// ============================================================================
// Configuration
// ============================================================================
void IOSBuilder::setOutputPath(const std::string& path) {
    outputPath = ensureTrailingSlash(path);
    try {
        fs::create_directories(outputPath);
        fs::create_directories(joinPath(outputPath, "MediaDomain"));
        fs::create_directories(joinPath(outputPath, "MediaDomain/WhatsApp"));
        ::logger.log("📁 Output directory ready: " + outputPath);
    } catch (const std::exception& e) {
        ::logger.logError("❌ Failed to prepare output directory: " + std::string(e.what()));
    }
}

void IOSBuilder::setProgressCallback(IOSBuildProgress cb) {
    progressCb = std::move(cb);
}

void IOSBuilder::setVerboseLogging(bool enabled) {
    verbose = enabled;
}

void IOSBuilder::setTransferSettings(const IOSBuilderSettings& settings) {
    IOSBuilderSettings s = settings;
    s.hashAlgorithm = toLowerAscii(s.hashAlgorithm);
    xferSettings = s;
}

void IOSBuilder::setSkipVideos(bool skip) {
    xferSettings.skipVideos = skip;
}

void IOSBuilder::setHashingEnabled(bool enabled) {
    xferSettings.enableHashing = enabled;
}

void IOSBuilder::setHashAlgorithm(const std::string& algo) {
    // Normalize to lowercase ASCII; keep as std::string to avoid Qt type leakage.
    xferSettings.hashAlgorithm = toLowerAscii(algo);
}

// ============================================================================
// Data ingestion
// ============================================================================
void IOSBuilder::loadChatData(const std::vector<ChatThread>& chats) {
    chatThreads = chats;
    if (verbose) ::logger.log("💬 Loaded " + std::to_string(chatThreads.size()) + " chat threads.");
}

void IOSBuilder::setMediaRoot(const QString& path) {
    mediaRoot = path;
}
void IOSBuilder::setMediaMap(const std::map<std::string, std::string>& map) {
    mediaMap = map;
}


// ============================================================================
// Orchestrate full build
// ============================================================================
bool IOSBuilder::buildAll(const std::vector<std::string>& mediaPaths) {
    report("Building ChatStorage.sqlite...", 0, 3);
    if (!buildChatStorage()) {
        ::logger.logError("❌ buildChatStorage failed.");
        report("ChatStorage failed", 1, 3);
        return false;
    }
    report("ChatStorage complete", 1, 3);

    report("Copying media...", 1, 3);
    if (!copyMediaFiles(mediaPaths)) {
        ::logger.log("⚠️ Media copy finished with warnings or no media.");
    }
    report("Media phase complete", 2, 3);

    report("Generating plists...", 2, 3);
    if (!buildPlists()) {
        ::logger.logError("❌ buildPlists failed.");
        report("Plists failed", 3, 3);
        return false;
    }
    report("Plists complete", 3, 3);

    // Optional manifest (lightweight info)
    writeManifestJson();
    return true;
}

// ============================================================================
// Build phases
// ============================================================================
bool IOSBuilder::buildChatStorage() {
    if (verbose) ::logger.log("🧠 Building ChatStorage.sqlite...");
    bool success = writeSQLite();
    if (success) {
        if (verbose) ::logger.log("✅ ChatStorage.sqlite generated.");
    } else {
        ::logger.logError("❌ Failed to generate ChatStorage.sqlite.");
    }
    return success;
}

bool IOSBuilder::buildPlists() {
    if (verbose) ::logger.log("📦 Generating plist files...");

    // Minimal placeholders; refine to actual WhatsApp backup schema as needed
    std::string manifest = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><plist><dict>"
                           "<key>BackupKey</key><string>WhatsApp</string>"
                           "<key>ExactPlusSafe</key><true/>"
                           "</dict></plist>";
    std::string info     = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><plist><dict>"
                           "<key>AppName</key><string>WhatsApp</string>"
                           "<key>Builder</key><string>Unbound Core</string>"
                           "</dict></plist>";
    std::string status   = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><plist><dict>"
                           "<key>Status</key><string>Complete</string>"
                           "</dict></plist>";

    bool ok1 = writePlist("Manifest.plist", manifest);
    bool ok2 = writePlist("Info.plist", info);
    bool ok3 = writePlist("Status.plist", status);

    if (ok1 && ok2 && ok3) {
        if (verbose) ::logger.log("✅ Plist files generated.");
        return true;
    }
    ::logger.logError("❌ Failed to generate one or more plist files.");
    return false;
}

// ============================================================================
// SQLite construction (minimal ChatStorage model)
// ============================================================================
bool IOSBuilder::writeSQLite() {
    std::string dbPath = joinPath(outputPath, "ChatStorage.sqlite");
    sqlite3* db = nullptr;

    if (sqlite3_open(dbPath.c_str(), &db) != SQLITE_OK) {
        ::logger.logError("❌ Unable to open SQLite file: " + dbPath);
        return false;
    }

    const char* createTableSQL = R"(
        CREATE TABLE IF NOT EXISTS message (
            ROWID INTEGER PRIMARY KEY AUTOINCREMENT,
            text TEXT,
            handle_id INTEGER,
            date INTEGER,
            is_from_me INTEGER,
            media_path TEXT,
            message_id TEXT,
            thumbnail_path TEXT,
            source_file TEXT
        );
        CREATE TABLE IF NOT EXISTS handle (
            ROWID INTEGER PRIMARY KEY AUTOINCREMENT,
            id TEXT
        );
    )";

    char* errMsg = nullptr;
    if (sqlite3_exec(db, createTableSQL, nullptr, nullptr, &errMsg) != SQLITE_OK) {
        ::logger.logError("❌ Failed to create tables: " + std::string(errMsg ? errMsg : "unknown"));
        if (errMsg) sqlite3_free(errMsg);
        sqlite3_close(db);
        return false;
    }

    // Transaction for performance
    sqlite3_exec(db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    int totalMessages = 0;
    int totalHandles  = 0;

    for (const auto& thread : chatThreads) {
        // Insert handle (jid as id)
        const std::string handleSQL = "INSERT INTO handle (id) VALUES (?);";
        sqlite3_stmt* handleStmt = nullptr;
        if (sqlite3_prepare_v2(db, handleSQL.c_str(), -1, &handleStmt, nullptr) != SQLITE_OK) {
            ::logger.logError("⚠️ Failed to prepare handle insert.");
            continue;
        }
        sqlite3_bind_text(handleStmt, 1, thread.jid.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(handleStmt);
        int handleId = static_cast<int>(sqlite3_last_insert_rowid(db));
        sqlite3_finalize(handleStmt);
        totalHandles++;

        for (const auto& msg : thread.messages) {
            // Insert message
            const std::string insertSQL = R"(
                INSERT INTO message (text, handle_id, date, is_from_me, media_path, message_id, thumbnail_path, source_file)
                VALUES (?, ?, ?, ?, ?, ?, ?, ?);
            )";
            sqlite3_stmt* stmt = nullptr;
            if (sqlite3_prepare_v2(db, insertSQL.c_str(), -1, &stmt, nullptr) != SQLITE_OK) {
                ::logger.logError("⚠️ Failed to prepare message insert.");
                continue;
            }

            // date: iOS epoch offset
            long long ts = 0;
            try { ts = std::stoll(msg.timestamp); } catch (...) { ts = 0; }
            long long iosTs = 978307200LL + ts;

            // is_from_me: heuristic (if sender equals thread.jid, it's from contact; else from me)
            int isFromMe = (msg.sender == thread.jid) ? 0 : 1;

            sqlite3_bind_text (stmt, 1, msg.content.c_str(),     -1, SQLITE_TRANSIENT);
            sqlite3_bind_int  (stmt, 2, handleId);
            sqlite3_bind_int64(stmt, 3, iosTs);
            sqlite3_bind_int  (stmt, 4, isFromMe);
            sqlite3_bind_text (stmt, 5, msg.mediaPath.c_str(),   -1, SQLITE_TRANSIENT);
            sqlite3_bind_text (stmt, 6, msg.messageId.c_str(),   -1, SQLITE_TRANSIENT);
            sqlite3_bind_text (stmt, 7, msg.thumbnailPath.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text (stmt, 8, msg.sourceFileName.c_str(), -1, SQLITE_TRANSIENT);

            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
            totalMessages++;
        }
    }

    sqlite3_exec(db, "COMMIT;", nullptr, nullptr, nullptr);
    sqlite3_close(db);

    if (verbose) {
        ::logger.log("📄 SQLite file written: " + dbPath +
                     " (" + std::to_string(totalHandles) + " handles, " +
                     std::to_string(totalMessages) + " messages)");
    }

    // Use our local helper, not FileUtils (which has no fileExists API).
    return fileExists(dbPath);
}

// ============================================================================
// Plist writing
// ============================================================================
bool IOSBuilder::writePlist(const std::string& filename, const std::string& content) {
    std::string fullPath = joinPath(outputPath, filename);
    std::ofstream plist(fullPath, std::ios::binary);
    if (!plist.is_open()) {
        ::logger.logError("❌ Unable to open plist file for writing: " + fullPath);
        return false;
    }
    plist << content;
    plist.close();

    if (fileExists(fullPath)) {
        size_t size = 0;
        try { size = static_cast<size_t>(fs::file_size(fullPath)); } catch (...) {}
        if (verbose) ::logger.log("📄 Plist file written: " + fullPath + " (" + std::to_string(size) + " bytes)");
        return true;
    }
    ::logger.logError("❌ Plist file write failed: " + fullPath);
    return false;
}

// ============================================================================
// Optional: write a simple manifest.json with policy and counts
// ============================================================================
bool IOSBuilder::writeManifestJson() {
    try {
        const std::string path = joinPath(outputPath, "manifest.json");
        std::ofstream out(path, std::ios::binary);
        if (!out.is_open()) {
            ::logger.logError("❌ Unable to write manifest.json");
            return false;
        }
        out << "{\n";
        out << "  \"product\": \"Unbound Core\",\n";
        out << "  \"module\": \"IOSBuilder\",\n";
        out << "  \"exact_plus_safe\": true,\n";
        out << "  \"hashing_enabled\": " << (xferSettings.enableHashing ? "true" : "false") << ",\n";
        out << "  \"hash_algorithm\": \"" << xferSettings.hashAlgorithm << "\",\n";
        out << "  \"skip_videos\": " << (xferSettings.skipVideos ? "true" : "false") << ",\n";
        out << "  \"threads\": " << chatThreads.size() << "\n";
        out << "}\n";
        out.close();
        if (verbose) ::logger.log("📜 manifest.json written.");
        return true;
    } catch (...) {
        ::logger.logError("❌ Failed to write manifest.json");
        return false;
    }
}

// ============================================================================
// Hashing helpers
// ============================================================================
std::string IOSBuilder::hashPath(const std::string& path) {
    QByteArray hash = FileUtils::SHA256(QByteArray::fromStdString(path));  // for hashPath()

    std::stringstream ss;
    ss << std::hex; // lowercase
    // Use a short prefix for filenames; we only need stable uniqueness within backup set
    for (int i = 0; i < 8; ++i) {
    ss << std::setw(2) << std::setfill('0') << static_cast<int>(hash[i]);;
    }
    return ss.str();
}

std::string IOSBuilder::generateMessageId(const ChatMessage& msg) {
    // Preserve if set by upstream (ChatParser/TransferOrchestrator)
    if (!msg.messageId.empty()) return msg.messageId;

    // seed = sender + timestamp + content
    std::string seed = msg.sender + msg.timestamp + msg.content;
    QByteArray hash = FileUtils::SHA256(QByteArray::fromStdString(seed));  // for generateMessageId()

    std::stringstream ss;
    ss << std::hex;
    for (int i = 0; i < 6; ++i) {
    ss << std::setw(2) << std::setfill('0') << static_cast<int>(hash[i]);
    }
    return ss.str();
}

// ============================================================================
// Media copy (policy-aware via FileUtils)
// ============================================================================
bool IOSBuilder::copyMediaFiles(const std::vector<std::string>& /*mediaPaths*/) {
    // We iterate chatThreads and lookup each message's media via mediaMap by messageId.
    // If missing in mediaMap but msg.mediaPath is absolute and exists, copy from there as fallback.
    const std::string mediaOutDir = joinPath(outputPath, "MediaDomain/WhatsApp/");
    try {
        fs::create_directories(mediaOutDir);
    } catch (const std::exception& e) {
        ::logger.logError("❌ Failed to create MediaDomain: " + std::string(e.what()));
        return false;
    }

    int copied = 0;
    int skippedMissingMap = 0;
    int skippedMissingFile = 0;
    int skippedByPolicy = 0;
    int copyErrors = 0;
    int previewLogged = 0;
    const int previewLimit = 20;

    // Adapter for FileUtils progress (per-file basis)
    ProgressFn chunkProgress = [this](const QString& rel, qint64 bytes, qint64 total) {
        if (progressCb && total > 0) {
            int pct = static_cast<int>((bytes * 100) / total);
            this->report("Copy " + rel.toStdString() + " (" + std::to_string(pct) + "%)", pct, 100);
        }
    };

    for (auto& thread : chatThreads) {
        for (auto& msg : thread.messages) {
            // Generate or preserve messageId
            std::string msgId = generateMessageId(msg);

            // Lookup preferred source in mediaMap
            std::string src;
            auto it = mediaMap.find(msgId);
            if (it != mediaMap.end()) {
                src = it->second;
            } else if (!msg.mediaPath.empty() && fileExists(msg.mediaPath)) {
                // Fallback: use message's mediaPath if it's an actual file on disk
                src = msg.mediaPath;
            } else {
                skippedMissingMap++;
                continue;
            }

            if (!fileExists(src)) {
                skippedMissingFile++;
                ::logger.logError("⚠️ Media source missing on disk: " + src);
                continue;
            }

            // Destination file: hashed path + original extension
            const std::string ext = normalizedExt(src);
            const std::string originalName = filenameOnly(src);
            const std::string hashedName = hashPath(src) + ext;
            const std::string destPath = joinPath(mediaOutDir, hashedName);

            // Policy pre-check (short-circuit before doing work) mirroring FileUtils internal skip
            bool willSkip = false;
            if (xferSettings.skipVideos) {
                const QString qSrc = QString::fromStdString(src);
                // Build a temporary TransferSettings only for the policy check
                TransferSettings ts;
                ts.skipVideos = xferSettings.skipVideos;
                ts.enableHashing = xferSettings.enableHashing;
                ts.hashAlgorithm = QString::fromStdString(xferSettings.hashAlgorithm);
                if (FileUtils::shouldSkipByPolicy(qSrc, ts)) {
                    willSkip = true;
                }
            }
            if (willSkip) {
                skippedByPolicy++;
                // Keep message metadata untouched besides ID to indicate existence without file copy
                msg.messageId = msgId;
                if (msg.systemNote.empty()) msg.systemNote = "Video skipped by user policy.";
                continue;
            }

            // Ensure parent directory for destination (best-effort; FileUtils will also ensure)
            try {
                fs::create_directories(fs::path(destPath).parent_path());
            } catch (...) {
                // ignore
            }

            // Construct TransferSettings for FileUtils from our std settings
            TransferSettings ts;
            ts.skipVideos    = xferSettings.skipVideos;
            ts.enableHashing = xferSettings.enableHashing;
            ts.hashAlgorithm = QString::fromStdString(xferSettings.hashAlgorithm);

            // Copy via FileUtils with hashing so we get integrity baked in
            QString errorMsg;
            QByteArray outHash;
            const bool ok = FileUtils::copyFileWithOptions(
                QString::fromStdString(src),
                QString::fromStdString(destPath),
                ts,
                &outHash,
                &errorMsg,
                chunkProgress
            );

            if (!ok) {
                copyErrors++;
                ::logger.logError("⚠️ Failed to copy media: " + src + " → " + destPath + " | " + errorMsg.toStdString());
                continue;
            }

            // Store relative path inside backup for ChatStorage
            msg.mediaPath = "MediaDomain/WhatsApp/" + hashedName;
            msg.sourceFileName = originalName;
            msg.thumbnailPath.clear();
            msg.messageId = msgId; // ensure set

            // Annotate with a gentle system note (non-invasive)
            if (msg.isApkAttachment) {
                msg.systemNote = "APK preserved for forwarding. Not downloadable on iOS.";
            } else if (msg.systemNote.empty() && !ext.empty()) {
                if (ext == ".webp")        msg.systemNote = "Sticker preserved.";
                else if (ext == ".opus" || ext == ".m4a" || ext == ".mp3") msg.systemNote = "Audio/voice note preserved.";
                else if (ext == ".jpg" || ext == ".jpeg" || ext == ".png" || ext == ".mp4" || ext == ".mov") msg.systemNote = "Media preserved.";
                else if (ext == ".pdf" || ext == ".doc" || ext == ".docx") msg.systemNote = "Document preserved.";
            }

            // Optionally log hash prefix (not persisted yet)
            if (ts.enableHashing && !outHash.isEmpty()) {
                if (verbose && previewLogged < previewLimit) {
                    ::logger.log("📎 Media copied: " + hashedName + "  ← " + originalName +
                                 "  [hash=" + outHash.toHex().left(8).toStdString() + "...]");
                }
            } else if (verbose && previewLogged < previewLimit) {
                ::logger.log("📎 Media copied: " + hashedName + "  ← " + originalName);
            }

            copied++;
            if (previewLogged < previewLimit) {
                previewLogged++;
            }
        }
    }

    ::logger.log(
        "🖼️ Media copy summary → copied=" + std::to_string(copied) +
        ", skipped_by_policy=" + std::to_string(skippedByPolicy) +
        ", missing_map=" + std::to_string(skippedMissingMap) +
        ", missing_file=" + std::to_string(skippedMissingFile) +
        ", copy_errors=" + std::to_string(copyErrors)
    );

    // Return true even if 0 copied (no media is not an error for build),
    // but if there were explicit media references and we failed, you might handle that upstream.
    return true;
}

// ============================================================================
// Path utils
// ============================================================================
std::string IOSBuilder::ensureTrailingSlash(const std::string& p) const {
#if defined(_WIN32) || defined(_WIN64)
    if (!p.empty() && (p.back() == '\\' || p.back() == '/')) return p;
    return p + "\\";
#else
    if (!p.empty() && p.back() == '/') return p;
    return p + "/";
#endif
}

bool IOSBuilder::fileExists(const std::string& path) {
    try { return fs::exists(path) && fs::is_regular_file(path); }
    catch (...) { return false; }
}

std::string IOSBuilder::filenameOnly(const std::string& path) {
    try { return fs::path(path).filename().string(); }
    catch (...) { return path; }
}

std::string IOSBuilder::joinPath(const std::string& a, const std::string& b) {
    try { return (fs::path(a) / b).string(); }
    catch (...) { return a + b; }
}

std::string IOSBuilder::normalizedExt(const std::string& path) {
    try {
        auto ext = fs::path(path).extension().string();
        for (char& c : ext) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        return ext;
    } catch (...) {
        return "";
    }
}

// ============================================================================
// Reporting
// ============================================================================
void IOSBuilder::report(const std::string& label, int current, int total) {
    if (progressCb) progressCb(label, current, total);
    // Optional: also log succinct updates
    if (verbose && (total == 0 || current == 0 || current == total || current % 5 == 0)) {
        ::logger.log("⏳ " + label + " [" + std::to_string(current) + "/" + std::to_string(total) + "]");
    }
}