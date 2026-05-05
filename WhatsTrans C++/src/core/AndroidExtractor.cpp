#include "core/AndroidExtractor.h"
#include "utils/Logger.h"
#include "utils/FileUtils.h"
#include "models/ChatMessage.h"
#include "MinimalTarExtractor.h"

#include <iostream>
#include <filesystem>
#include <cstdlib>
#include <zlib.h>
#include <fstream>
#include <vector>
#include <regex>
#include <sqlite3.h>
#include <sstream>
#include <iomanip>
#include <unordered_set>
#include <functional>
#include <chrono>
#include <algorithm>
#include <cctype>
#include <map>
#include <QString> // NEW: for QString::fromStdString used in fileExists()

namespace fs = std::filesystem;

// ============================================================================
// ctor
// ============================================================================
AndroidExtractor::AndroidExtractor() {
    keyFilePath = "";
    databasePath = "";
    waDbPath = "";
    mediaRootPath = "";
    mediaFilePairs.clear();
    mediaPaths.clear();
    mediaMap.clear();
    absoluteMediaMap.clear(); // NEW
    jidToName.clear();
}

// ============================================================================
// ADB backup
// ============================================================================
bool AndroidExtractor::createBackup(const std::string& outputPath) {
    logger.log("📦 Creating WhatsApp backup via ADB...");
    // Keep parity with your existing flow (no -apk to reduce size; key+db are enough)
    std::string command = "adb backup -f \"" + outputPath + "\" com.whatsapp";
    int result = std::system(command.c_str());

    if (result == 0) {
        logger.log("✅ Backup created successfully: " + outputPath);
        return true;
    } else {
        logger.logError("❌ Backup creation failed.");
        return false;
    }
}

// ============================================================================
// Extract Android .ab -> tar -> files
// ============================================================================
bool AndroidExtractor::extractBackup(const std::string& backupFilePath) {
    logger.log("🧠 Extracting backup from: " + backupFilePath);

    // FIX: FileUtils::fileExists expects QString
    if (!FileUtils::fileExists(QString::fromStdString(backupFilePath))) {
        logger.logError("❌ Backup file not found: " + backupFilePath);
        return false;
    }

    std::ifstream abFile(backupFilePath, std::ios::binary);
    if (!abFile) {
        logger.logError("❌ Failed to open .ab file.");
        return false;
    }

    // The ADB .ab has a 24-byte header before the zlib stream
    abFile.seekg(24);

    std::vector<char> compressed((std::istreambuf_iterator<char>(abFile)),
                                  std::istreambuf_iterator<char>());

    // Start with 100MB buffer; grow if needed (simple retry loop)
    uLongf uncompressedSize = 100 * 1024 * 1024;
    std::vector<char> uncompressed(uncompressedSize);

    int result = uncompress(reinterpret_cast<Bytef*>(uncompressed.data()), &uncompressedSize,
                            reinterpret_cast<const Bytef*>(compressed.data()), compressed.size());

    if (result == Z_BUF_ERROR) {
        // Try with a larger buffer (300MB)
        uncompressedSize = 300 * 1024 * 1024;
        uncompressed.assign(uncompressedSize, 0);
        result = uncompress(reinterpret_cast<Bytef*>(uncompressed.data()), &uncompressedSize,
                            reinterpret_cast<const Bytef*>(compressed.data()), compressed.size());
    }

    if (result != Z_OK) {
        logger.logError("❌ Zlib decompression failed with code: " + std::to_string(result));
        return false;
    }

    std::string outputDir = fs::path(backupFilePath).parent_path().string();
    std::string tarPath = outputDir + "/temp.tar";

    std::ofstream tarOut(tarPath, std::ios::binary);
    if (!tarOut) {
        logger.logError("❌ Failed to write decompressed tar.");
        return false;
    }

    tarOut.write(uncompressed.data(), uncompressedSize);
    tarOut.close();

    logger.log("✅ Decompressed .ab file to: " + tarPath);

    bool dbExtracted = extractFileFromTar(tarPath, "msgstore.db", outputDir + "/msgstore.db");
    bool keyExtracted = extractFileFromTar(tarPath, "key", outputDir + "/key");

    if (!dbExtracted || !keyExtracted) {
        logger.logError("❌ Failed to extract msgstore.db or key from tar.");
        return false;
    }

    logger.log("✅ Extracted msgstore.db and key from tar.");
    return true;
}

// Minimal TAR extraction helper (delegates to MinimalTarExtractor)
bool AndroidExtractor::extractFileFromTar(const std::string& tarPath,
                                          const std::string& needle,
                                          const std::string& outPath) {
    try {
        MinimalTarExtractor extractor;
        return extractor.extractSingle(tarPath, needle, outPath);
    } catch (const std::exception& e) {
        logger.logError(std::string("❌ TAR extraction failed: ") + e.what());
        return false;
    }
}

// ============================================================================
// Finders
// ============================================================================
std::string AndroidExtractor::findKeyFile() {
    logger.log("🔍 Searching for WhatsApp key file...");
    for (const auto& entry : fs::recursive_directory_iterator(fs::current_path())) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().filename() == "key") {
            keyFilePath = entry.path().string();
            logger.log("✅ Key file found: " + keyFilePath);
            return keyFilePath;
        }
    }
    logger.log("⚠️ Key file not found.");
    return "";
}

std::string AndroidExtractor::findDatabase() {
    logger.log("🔍 Searching for msgstore.db...");
    for (const auto& entry : fs::recursive_directory_iterator(fs::current_path())) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().filename() == "msgstore.db") {
            databasePath = entry.path().string();
            logger.log("✅ Database found: " + databasePath);
            return databasePath;
        }
    }
    logger.log("⚠️ msgstore.db not found.");
    return "";
}

std::string AndroidExtractor::findWaDb() {
    logger.log("🔍 Searching for wa.db (contact database)...");
    for (const auto& entry : fs::recursive_directory_iterator(fs::current_path())) {
        if (!entry.is_regular_file()) continue;
        if (entry.path().filename() == "wa.db") {
            waDbPath = entry.path().string();
            logger.log("✅ wa.db found: " + waDbPath);
            return waDbPath;
        }
    }
    logger.log("⚠️ wa.db not found.");
    return "";
}

// ============================================================================
// Path utils
// ============================================================================
static inline std::string toLowerCopy(const std::string& s) {
    std::string out = s;
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    return out;
}


static inline bool containsWhatsAppMedia(const std::string& p) {
    // Check both slashes variants
    return (p.find("WhatsApp/Media") != std::string::npos) ||
           (p.find("WhatsApp\\Media") != std::string::npos);
}

static inline std::string normalizedPath(const std::string& p) {
#if defined(_WIN32) || defined(_WIN64)
    std::string out = p;
    std::replace(out.begin(), out.end(), '\\', '/');
    return out;
#else
    return p;
#endif
}

static inline bool startsWithInsensitive(const std::string& s, const std::string& prefix) {
    std::string ls = toLowerCopy(s);
    std::string lp = toLowerCopy(prefix);
    if (lp.size() > ls.size()) return false;
    return std::equal(lp.begin(), lp.end(), ls.begin());
}

std::string AndroidExtractor::computeRelativePath(const std::string& fullPath, const std::string& root) const {
    // Returns path relative to the WhatsApp/Media folder
    try {
        if (root.empty()) return fullPath;
        fs::path full = fs::weakly_canonical(fs::path(fullPath));
        fs::path base = fs::weakly_canonical(fs::path(root));
        fs::path rel = fs::relative(full, base);
        std::string s = rel.string();
        // Normalize to forward slashes for cross-platform consistency
        std::replace(s.begin(), s.end(), '\\', '/');
        return s;
    } catch (...) {
        // Fallback: try manual substring after locating /Media/
        std::string normFull = normalizedPath(fullPath);
        std::string normRoot = normalizedPath(root);
        auto pos = normFull.find(normRoot);
        if (pos != std::string::npos) {
            std::string tail = normFull.substr(pos + normRoot.size());
            if (!tail.empty() && (tail[0] == '/' || tail[0] == '\\')) tail.erase(0, 1);
            return tail;
        }
        return normFull;
    }
}

// Retrieve last write time as time_t (seconds since 1970)
static inline std::time_t fileMTime(const std::string& path) {
    try {
        if (!fs::exists(path)) return 0;
        auto ftime = fs::last_write_time(path);
#if defined(_WIN32) || defined(_WIN64)
        auto sctp = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
            ftime - fs::file_time_type::clock::now() + std::chrono::system_clock::now()
        );
        return std::chrono::system_clock::to_time_t(sctp);
#else
        auto sctp = std::chrono::clock_cast<std::chrono::system_clock>(ftime);
        return std::chrono::system_clock::to_time_t(sctp);
#endif
    } catch (...) {
        return 0;
    }
}

// ============================================================================
// Media scan (Exact+Safe support)
// ============================================================================
std::vector<std::string> AndroidExtractor::findMediaFiles() {
    logger.log("🔍 Scanning for WhatsApp media files...");
    mediaPaths.clear();

    // Inventory all files under WhatsApp/Media (anywhere in current tree)
    for (const auto& entry : fs::recursive_directory_iterator(fs::current_path())) {
        if (!entry.is_regular_file()) continue;
        const std::string p = normalizedPath(entry.path().string());
        if (containsWhatsAppMedia(p)) {
            mediaPaths.push_back(p);
        }
    }

    if (mediaPaths.empty()) {
        logger.log("⚠️ No media files found.");
    } else {
        logger.log("✅ Total media files found: " + std::to_string(mediaPaths.size()));
    }

    // Detect mediaRootPath as the "WhatsApp/Media" folder above the first file
    mediaRootPath.clear();
    if (!mediaPaths.empty()) {
        fs::path probe = fs::path(mediaPaths.front());
        // Walk up until we hit a folder literally named "Media" whose parent is "WhatsApp"
        for (fs::path cur = probe.parent_path(); !cur.empty(); cur = cur.parent_path()) {
            try {
                if (toLowerCopy(cur.filename().string()) == "media") {
                    fs::path parent = cur.parent_path();
                    if (!parent.empty() && toLowerCopy(parent.filename().string()) == "whatsapp") {
                        mediaRootPath = cur.string();
                        break;
                    }
                }
            } catch (...) {
                continue;
            }
        }
        if (mediaRootPath.empty()) {
            // Fallback: best-effort split by "WhatsApp/Media"
            std::string first = normalizedPath(mediaPaths.front());
            auto pos = first.find("WhatsApp/Media");
            if (pos != std::string::npos) {
                mediaRootPath = first.substr(0, pos + std::string("WhatsApp/Media").size());
            }
        }
    }

    // Build mediaFilePairs: {relative, absolute}
    mediaFilePairs.clear();
    if (!mediaRootPath.empty()) {
        for (const auto& absPath : mediaPaths) {
            std::string relPath = computeRelativePath(absPath, mediaRootPath);
            // Guard: avoid empty relative path entries
            if (relPath.empty()) continue;
            mediaFilePairs.emplace_back(relPath, absPath);
        }
        logger.log("📁 Media root detected: " + mediaRootPath +
                   " | paired files: " + std::to_string(mediaFilePairs.size()));
    } else {
        logger.log("⚠️ Could not determine media root. Relative-path mirroring disabled for now.");
        for (const auto& absPath : mediaPaths) {
            mediaFilePairs.emplace_back(FileUtils::filenameOnly(absPath), absPath);

        }
    }

    return mediaPaths;
}

std::string AndroidExtractor::getMediaRootPath() const {
    return mediaRootPath;
}

std::vector<std::pair<std::string, std::string>> AndroidExtractor::getMediaFilePairs() const {
    return mediaFilePairs;
}

// ============================================================================
// wa.db contact resolution
// ============================================================================
void AndroidExtractor::parseWaDb(const std::string& waDbPathArg) {
    std::string path = waDbPathArg.empty() ? waDbPath : waDbPathArg;
    if (path.empty()) return;

    sqlite3* db = nullptr;
    if (sqlite3_open(path.c_str(), &db) != SQLITE_OK) {
        logger.logError("❌ Failed to open wa.db for contact resolution.");
        return;
    }

    const char* query = "SELECT jid, display_name FROM wa_contacts;";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, query, -1, &stmt, nullptr) != SQLITE_OK) {
        logger.logError("❌ Failed to prepare wa.db query.");
        sqlite3_close(db);
        return;
    }

    int rows = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* jidText = sqlite3_column_text(stmt, 0);
        const unsigned char* nameText = sqlite3_column_text(stmt, 1);
        std::string jid = jidText ? reinterpret_cast<const char*>(jidText) : "";
        std::string name = nameText ? reinterpret_cast<const char*>(nameText) : "";
        if (!jid.empty() && !name.empty()) {
            jidToName[jid] = name;
            rows++;
        }
    }

    sqlite3_finalize(stmt);
    sqlite3_close(db);
    logger.log("✅ Parsed wa.db contacts: " + std::to_string(rows));
}

// ============================================================================
// Fidelity scoring
// ============================================================================
void AndroidExtractor::scoreThread(ChatThread& thread) {
    int score = 100;

    if (thread.contactName.empty() || thread.contactName == "Unknown") {
        score -= 20;
        if (!thread.diagnosticNote.empty()) thread.diagnosticNote += " ";
        thread.diagnosticNote += "Contact name missing.";
    }

    int missingMedia = 0;
    for (const auto& msg : thread.messages) {
        if (!msg.mediaPath.empty()) {
            // Here mediaPath is relative; not suitable for existence check alone
            // We skip decrementing unless absolute check is provided elsewhere
            continue;
        }
    }
    if (missingMedia > 0) {
        score -= 30;
        if (!thread.diagnosticNote.empty()) thread.diagnosticNote += " ";
        thread.diagnosticNote += "Media file(s) missing.";
    }

    for (const auto& msg : thread.messages) {
        if (msg.isApkAttachment) {
            score -= 10;
            if (!thread.diagnosticNote.empty()) thread.diagnosticNote += " ";
            thread.diagnosticNote += "Contains APK file.";
            break; // Penalize once per thread
        }
    }

    if (score < 0) score = 0;
    if (score > 100) score = 100;
    thread.fidelityScore = score;

    if (score >= 80) thread.badgeColor = "green";
    else if (score >= 50) thread.badgeColor = "yellow";
    else thread.badgeColor = "red";
}

// ============================================================================
// Helpers
// ============================================================================
bool AndroidExtractor::isApkFile(const std::string& mediaPath) {
    std::regex apkPattern(R"((?i)\.apk$)");
    return std::regex_search(mediaPath, apkPattern);
}

std::string AndroidExtractor::resolveMediaType(const std::string& filePath) {
    std::string lower = toLowerCopy(filePath);

    if (lower.find(".jpg") != std::string::npos || lower.find(".jpeg") != std::string::npos || lower.find(".png") != std::string::npos || lower.find(".heic") != std::string::npos)
        return "image";
    if (lower.find(".mp3") != std::string::npos || lower.find(".opus") != std::string::npos || lower.find(".m4a") != std::string::npos || lower.find(".aac") != std::string::npos)
        return "audio";
    if (lower.find(".mp4") != std::string::npos || lower.find(".mov") != std::string::npos || lower.find(".mkv") != std::string::npos)
        return "video";
    if (lower.find(".webp") != std::string::npos)
        return "sticker";
    if (lower.find(".apk") != std::string::npos || lower.find(".pdf") != std::string::npos || lower.find(".doc") != std::string::npos || lower.find(".docx") != std::string::npos || lower.find(".ppt") != std::string::npos || lower.find(".pptx") != std::string::npos)
        return "document";
    return "unknown";
}

std::string AndroidExtractor::extractEmoji(const std::string& text) {
    if (text.find("😂") != std::string::npos) return "😂";
    if (text.find("❤️") != std::string::npos) return "❤️";
    return "";
}

std::string AndroidExtractor::extractReaction(const std::string& text) {
    if (text.find("👍") != std::string::npos) return "👍";
    return "";
}

std::string AndroidExtractor::deriveMessageIdForPath(const std::string& path) {
    // Derive a stable-ish ID from path + size + mtime to reduce collisions
    uintmax_t size = 0;
    std::time_t mtime = 0;
    try {
        if (fs::exists(path) && fs::is_regular_file(path)) {
            size = fs::file_size(path);
            mtime = fileMTime(path);
        }
    } catch (...) {
        // ignore
    }

    std::stringstream seed;
    seed << path << "|" << size << "|" << mtime;

    std::hash<std::string> hasher;
    size_t h = hasher(seed.str());

    std::stringstream ss;
    ss << "mid_" << std::hex << std::setw(16) << std::setfill('0') << static_cast<unsigned long long>(h);
    return ss.str();
}

ChatThread& AndroidExtractor::ensureGenericMediaThread(std::vector<ChatThread>& threads) {
    // Find an existing "All Media" thread or create one
    const std::string genericId = "thread_media_all";
    for (auto& t : threads) {
        if (t.threadId == genericId) return t;
    }

    ChatThread mediaThread;
    mediaThread.threadId = genericId;
    mediaThread.jid = "media_orphan@local";
    mediaThread.contactName = "All Media";
    mediaThread.fidelityScore = 100;
    mediaThread.badgeColor = "green";
    mediaThread.diagnosticNote = "Aggregated media not linked to specific messages.";

    threads.push_back(mediaThread);
    return threads.back();
}

// ============================================================================
// Full-media mapping utilities and Exact+Safe mapping
// ============================================================================
void AndroidExtractor::buildFullMediaMap(std::vector<ChatThread>& threads) {
    // Ensure we have a mediaPaths inventory
    if (mediaPaths.empty()) {
        findMediaFiles();
    }

    if (mediaPaths.empty()) {
        logger.log("ℹ️ No media paths to map.");
        return;
    }

    // Track existing messageIds to avoid duplicates
    absoluteMediaMap.clear(); // NEW: also rebuild absolute map
    std::unordered_set<std::string> existingIds;
    existingIds.reserve(threads.size() * 16);

    for (const auto& t : threads) {
        for (const auto& m : t.messages) {
            if (!m.messageId.empty()) existingIds.insert(m.messageId);
            // Preserve any existing map entries (messageId -> relative path)
            if (!m.messageId.empty() && !m.mediaPath.empty()) {
                mediaMap[m.messageId] = m.mediaPath; // relative
                // Absolute path where possible
                if (!mediaRootPath.empty()) {
                    try {
                        std::string absJoined = (fs::path(mediaRootPath) / fs::path(m.mediaPath)).string();
                        absoluteMediaMap[m.messageId] = absJoined;
                    } catch (...) {
                        // fallthrough; will be filled later if discovered in scan
                    }
                }
            }
        }
    }

    // Catch-all thread for orphan media
    ChatThread& mediaThread = ensureGenericMediaThread(threads);

    // Populate messages for every file under WhatsApp/Media if not already mapped
    size_t created = 0;

    // Iterate via mediaFilePairs to have both relative and absolute paths
    if (mediaFilePairs.empty()) {
        // Build pairs on the fly if missing
        for (const auto& p : mediaPaths) {
            std::string rel = mediaRootPath.empty()
                  ? FileUtils::filenameOnly(p)
                  : computeRelativePath(p, mediaRootPath);
            mediaFilePairs.emplace_back(rel, p);
        }
    }

    // Index existing map by relative to avoid duplicates
    std::unordered_set<std::string> alreadyMappedRel;
    for (const auto& kv : mediaMap) {
        alreadyMappedRel.insert(normalizedPath(kv.second));
    }

    for (const auto& pair : mediaFilePairs) {
        const std::string& relPath = pair.first;  // relative under WhatsApp/Media
        const std::string& absPath = pair.second; // absolute on disk

        std::string normRel = normalizedPath(relPath);
        if (alreadyMappedRel.find(normRel) != alreadyMappedRel.end()) {
            // Ensure absolute entry exists too
            // Use the most up-to-date absolute we have (this absPath) if missing
            for (const auto& kv : mediaMap) {
                if (normalizedPath(kv.second) == normRel) {
                    if (absoluteMediaMap.find(kv.first) == absoluteMediaMap.end()) {
                        absoluteMediaMap[kv.first] = absPath;
                    }
                    break;
                }
            }
            continue; // already mapped by messageId earlier
        }

        // Create synthetic message for orphan media
        std::string mediaType = resolveMediaType(absPath);
        std::string messageId = deriveMessageIdForPath(absPath); // derive from absolute for uniqueness

        if (existingIds.find(messageId) != existingIds.end()) {
            // Ensure map entry and skip creating a duplicate message
            if (mediaMap.find(messageId) == mediaMap.end()) {
                mediaMap[messageId] = relPath; // store relative
            }
            if (absoluteMediaMap.find(messageId) == absoluteMediaMap.end()) {
                absoluteMediaMap[messageId] = absPath; // store absolute
            }
            continue;
        }

        ChatMessage m;
        m.sender = mediaThread.contactName;
        m.content = FileUtils::filenameOnly(relPath);
        // Use file mtime if available; fallback to "0"
        std::time_t ts = fileMTime(absPath);
        m.timestamp = std::to_string(static_cast<long long>(ts));
        m.mediaPath = relPath;             // RELATIVE path now
        m.mediaType = mediaType;
        m.emoji = "";
        m.reaction = "";
        m.messageId = messageId;
        m.sourceFileName = FileUtils::filenameOnly(relPath);
        m.thumbnailPath = "";
        m.isApkAttachment = isApkFile(absPath);

        if (m.isApkAttachment) {
            m.systemNote = "APK file detected. Not downloadable on iOS. Preserved for forwarding.";
        } else if (mediaType == "sticker") {
            m.systemNote = "Sticker preserved.";
        } else if (mediaType == "audio") {
            m.systemNote = "Audio/voice note preserved.";
        } else if (mediaType == "image" || mediaType == "video") {
            m.systemNote = "Media preserved.";
        } else if (mediaType == "document") {
            m.systemNote = "Document preserved.";
        } else {
            m.systemNote = "File preserved.";
        }

        // Register mapping for IOSBuilder copy (messageId -> relative and absolute)
        mediaMap[m.messageId] = m.mediaPath;
        absoluteMediaMap[m.messageId] = absPath; // NEW
        mediaThread.messages.push_back(std::move(m));
        existingIds.insert(messageId);
        alreadyMappedRel.insert(normRel);
        created++;
    }

    logger.log("🗂️ Full-media mapping completed. New orphan media messages: " + std::to_string(created));
}

// ============================================================================
// Simulation and preview data
// ============================================================================
std::vector<ChatThread> AndroidExtractor::simulateChatThreads() {
    std::vector<ChatThread> threads;

    // 1) Resolve contacts (pre-transfer context) if wa.db exists
    std::string waDbPathLocal = findWaDb();
    if (!waDbPathLocal.empty()) {
        parseWaDb(waDbPathLocal);
    }

    // 2) Example thread (preserving your original sample logic)
    {
        ChatThread thread;
        thread.jid = "12345@s.whatsapp.net";
        thread.contactName = jidToName.count(thread.jid) ? jidToName[thread.jid] : "Unknown";
        thread.threadId = "thread_12345";

        ChatMessage msg;
        msg.sender = thread.contactName.empty() ? thread.jid : thread.contactName;
        msg.content = "Check this out!";
        msg.timestamp = "1757285100"; // seconds since 1970; your pipeline converts as needed

        // Use a relative example path under Media root
        msg.mediaPath = "WhatsApp Documents/app-release.apk"; // RELATIVE under WhatsApp/Media (IOSBuilder will prefix)
        msg.mediaType = resolveMediaType(msg.mediaPath);
        msg.emoji = extractEmoji(msg.content);
        msg.reaction = extractReaction(msg.content);
        msg.messageId = "msg_001";
        msg.sourceFileName = "app-release.apk";
        msg.isApkAttachment = isApkFile(msg.mediaPath);
        if (msg.isApkAttachment) {
            msg.systemNote = "APK file detected. Not downloadable on iOS. Preserved for forwarding.";
        }

        mediaMap[msg.messageId] = msg.mediaPath; // store relative
        thread.messages.push_back(msg);

        // Score this thread now; we'll score others after media aggregation too
        scoreThread(thread);
        threads.push_back(std::move(thread));
    }

    // 3) Build a complete media map and attach orphan media as synthetic messages
    findMediaFiles();             // refresh media inventory and compute media root + pairs
    buildFullMediaMap(threads);   // guarantee every file is mapped and will be copied

    // 4) Score all threads after media augmentation
    for (auto& t : threads) {
        scoreThread(t);
    }

    return threads;
}

// ============================================================================
// Media map getters
// ============================================================================
std::map<std::string, std::string> AndroidExtractor::getMediaMap() const {
    return mediaMap; // messageId -> RELATIVE path (under WhatsApp/Media)
}

std::map<std::string, std::string> AndroidExtractor::getAbsoluteMediaMap() const {
    return absoluteMediaMap; // messageId -> ABSOLUTE path on disk (NEW)
}