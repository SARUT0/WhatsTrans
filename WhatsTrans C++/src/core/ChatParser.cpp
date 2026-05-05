#include "core/ChatParser.h"
#include "utils/Logger.h"
#include "utils/FileUtils.h"

#include <iostream>
#include <cstdint>
#include <sqlite3.h>
#include <map>
#include <filesystem>
#include <vector>
#include <sstream>
#include <iomanip>
#include <algorithm>
#include <set>
#include <regex>
#include <openssl/sha.h>
#include <QByteArray>

namespace fs = std::filesystem;

// ============================================================================
// Public API (overloads)
// ============================================================================
std::vector<ChatThread> ChatParser::parse(const std::string& msgstorePath,
                                          const std::string& keyPath,
                                          const std::string& waDbPath) {
    // Backward-compatible path: no media mapping
    return parse(msgstorePath, keyPath, waDbPath, "");
}

std::vector<ChatThread> ChatParser::parse(const std::string& msgstorePath,
                                          const std::string& keyPath,
                                          const std::string& waDbPath,
                                          const std::string& mediaRootPath) {
    logger.log("🔓 Parsing from: " + msgstorePath +
               " with contacts at: " + (waDbPath.empty() ? "(none)" : waDbPath) +
               " and media root: " + (mediaRootPath.empty() ? "(none)" : mediaRootPath));

    std::vector<ChatThread> threads;
    std::map<std::string, ChatThread> threadMap;

    // Contacts (optional, best-effort)
    if (!waDbPath.empty()) {
        loadContactNames(waDbPath);
    }

    // Open msgstore
    sqlite3* db = nullptr;
    if (sqlite3_open(msgstorePath.c_str(), &db) != SQLITE_OK) {
        logger.logError("❌ Failed to open msgstore.db at: " + msgstorePath);
        return threads;
    }

    // Columns chosen to cover text + media and a few helpful extras if present.
    const char* query = R"SQL(
        SELECT
            key_remote_jid,           -- 0
            data,                     -- 1 text body
            timestamp,                -- 2 millis
            media_wa_type,            -- 3 int flag (1=image, 2=audio, 3=video, 9=document, 13=sticker)
            media_mime_type,          -- 4 string
            media_name,               -- 5 original file name
            key_from_me,              -- 6 0/1 (if present)
            receipt_server_ts,        -- 7 optional
            remote_resource           -- 8 sender JID in groups (optional)
        FROM messages
        WHERE data IS NOT NULL
           OR media_wa_type IS NOT NULL
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, query, -1, &stmt, nullptr) != SQLITE_OK) {
        logger.logError("❌ Failed to prepare SQL query for msgstore.");
        sqlite3_close(db);
        return threads;
    }

    // Iterate rows -> build ChatMessage and group by JID into ChatThread
    size_t rowCount = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* jidRaw    = sqlite3_column_text(stmt, 0);
        const unsigned char* dataRaw   = sqlite3_column_text(stmt, 1);
        int64_t tsMs                   = sqlite3_column_int64(stmt, 2);
        int mediaType                  = sqlite3_column_int(stmt, 3);
        const unsigned char* mimeRaw   = sqlite3_column_text(stmt, 4);
        const unsigned char* nameRaw   = sqlite3_column_text(stmt, 5);
        int keyFromMe                  = sqlite3_column_type(stmt, 6) == SQLITE_NULL ? -1 : sqlite3_column_int(stmt, 6);
        int64_t serverTs               = sqlite3_column_type(stmt, 7) == SQLITE_NULL ? 0  : sqlite3_column_int64(stmt, 7);
        const unsigned char* rrRaw     = sqlite3_column_text(stmt, 8);

        std::string jid     = jidRaw  ? reinterpret_cast<const char*>(jidRaw)  : "";
        std::string text    = dataRaw ? reinterpret_cast<const char*>(dataRaw) : "";
        std::string mime    = mimeRaw ? reinterpret_cast<const char*>(mimeRaw) : "";
        std::string mname   = nameRaw ? reinterpret_cast<const char*>(nameRaw) : "";
        std::string rrJid   = rrRaw   ? reinterpret_cast<const char*>(rrRaw)   : "";

        // Resolve pretty sender contact name. For groups, prefer remote_resource if present.
        std::string baseDisplay = resolveContactName(jid);
        std::string senderDisplay = baseDisplay;
        if (isGroupJid(jid) && !rrJid.empty()) {
            senderDisplay = resolveContactName(rrJid);
        }

        ChatMessage chatMsg;
        chatMsg.sender = senderDisplay.empty() ? jid : senderDisplay;
        chatMsg.timestamp = formatTimestampToSeconds(tsMs); // seconds string (seed-compatible)
        chatMsg.emoji = extractEmoji(text);
        chatMsg.reaction = extractReaction(text);

        // Direction (compile-time gated until model adds isFromMe)
        #if defined(CHATMESSAGE_HAS_ISFROMME)
        if (keyFromMe == 0) {
            chatMsg.isFromMe = false;
        } else if (keyFromMe == 1) {
            chatMsg.isFromMe = true;
        }
        #endif

        // Media typing
        std::string mediaTypeStr = detectMediaType(mediaType, mime);
        chatMsg.mediaType = mediaTypeStr;

        // Message content
        if (mediaTypeStr == "sticker") {
            chatMsg.content = "[Sticker]";
        } else if (mediaTypeStr == "image") {
            chatMsg.content = text.empty() ? "[Image]" : text;
        } else if (mediaTypeStr == "video") {
            chatMsg.content = text.empty() ? "[Video]" : text;
        } else if (mediaTypeStr == "audio") {
            chatMsg.content = text.empty() ? "[Audio]" : text;
        } else if (mediaTypeStr == "document") {
            chatMsg.content = text.empty() ? "[Document]" : text;
        } else {
            chatMsg.content = text;
        }

        // Server receipt (compile-time gated until model adds serverTimestamp)
        #if defined(CHATMESSAGE_HAS_SERVERTIMESTAMP)
        if (serverTs > 0) {
            chatMsg.serverTimestamp = std::to_string(serverTs / 1000);
        }
        #endif

        // Media resolution (if root provided and this row is non-text)
        if (!mediaRootPath.empty() && mediaTypeStr != "text") {
            std::string found = locateMediaFile(mediaRootPath, mediaTypeStr, mime, mname);
            if (!found.empty()) {
                chatMsg.mediaPath = found; // absolute source path on disk
                chatMsg.sourceFileName = FileUtils::filenameOnly(found);

                // Gentle system notes (aligns with IOSBuilder tone)
                const std::string lowerName = toLower(chatMsg.sourceFileName);
                if (mediaTypeStr == "sticker") {
                    chatMsg.systemNote = "Sticker preserved.";
                } else if (mediaTypeStr == "audio") {
                    chatMsg.systemNote = "Audio/voice note preserved.";
                } else if (mediaTypeStr == "document") {
                    if (lowerName.size() >= 4 && lowerName.rfind(".apk") == lowerName.size() - 4) {
                        chatMsg.isApkAttachment = true;
                        chatMsg.systemNote = "APK preserved for forwarding. Not downloadable on iOS.";
                    } else {
                        chatMsg.systemNote = "Document preserved.";
                    }
                } else if (mediaTypeStr == "image" || mediaTypeStr == "video") {
                    chatMsg.systemNote = "Media preserved.";
                }
            }
        }

        // Generate messageId to match IOSBuilder:
        // seed = sender + timestamp + content; hex of first 6 SHA-256 bytes, no zero-padding.
        chatMsg.messageId = generateMessageId(chatMsg);

        // Create thread if missing
        if (threadMap.find(jid) == threadMap.end()) {
            ChatThread t;
            t.jid = jid;
            t.contactName = baseDisplay.empty() ? stripJidSuffix(jid) : baseDisplay;
            t.threadId = "thread_" + jid;

            // Mark group threads (compile-time gated until model adds isGroup)
            #if defined(CHATHREAD_HAS_ISGROUP)
            if (isGroupJid(jid)) {
                t.isGroup = true;
            }
            #endif

            threadMap[jid] = std::move(t);
        }

        threadMap[jid].messages.push_back(std::move(chatMsg));
        rowCount++;
        if (rowCount % 25000 == 0) {
            logger.log("⏳ Parsed rows: " + std::to_string(rowCount));
        }
    }

    sqlite3_finalize(stmt);
    sqlite3_close(db);

    // Move map -> vector (stable output)
    threads.reserve(threadMap.size());
    for (auto& kv : threadMap) {
        threads.push_back(std::move(kv.second));
    }

    logger.log("✅ Parsed " + std::to_string(threads.size()) + " chat threads, rows=" + std::to_string(rowCount) + ".");
    return threads;
}

// ============================================================================
// Contacts
// ============================================================================
void ChatParser::loadContactNames(const std::string& waDbPath) {
    logger.log("📇 Loading contact names from wa.db...");

    sqlite3* db = nullptr;
    if (sqlite3_open(waDbPath.c_str(), &db) != SQLITE_OK) {
        logger.logError("❌ Failed to open wa.db at: " + waDbPath);
        return;
    }

    // We try the common wa_contacts table shape.
    const char* query = R"SQL(
        SELECT jid, display_name
        FROM wa_contacts
        WHERE display_name IS NOT NULL
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(db, query, -1, &stmt, nullptr) != SQLITE_OK) {
        logger.logError("❌ Failed to prepare wa.db query.");
        sqlite3_close(db);
        return;
    }

    size_t added = 0;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const unsigned char* jidRaw  = sqlite3_column_text(stmt, 0);
        const unsigned char* nameRaw = sqlite3_column_text(stmt, 1);
        std::string jid  = jidRaw  ? reinterpret_cast<const char*>(jidRaw)  : "";
        std::string name = nameRaw ? reinterpret_cast<const char*>(nameRaw) : "";
        if (!jid.empty() && !name.empty()) {
            contactMap[jid] = name;
            added++;
        }
    }

    sqlite3_finalize(stmt);
    sqlite3_close(db);

    logger.log("✅ Loaded " + std::to_string(added) + " contact names.");
}

std::string ChatParser::resolveContactName(const std::string& jid) const {
    auto it = contactMap.find(jid);
    if (it != contactMap.end()) return it->second;
    return stripJidSuffix(jid); // fallback to a readable form of the JID
}

// ============================================================================
// Message helpers
// ============================================================================
std::string ChatParser::formatTimestampToSeconds(int64_t rawTimestampMs) const {
    if (rawTimestampMs <= 0) return "0";
    int64_t secs = rawTimestampMs / 1000;
    return std::to_string(secs);
}

std::string ChatParser::detectMediaType(int mediaType, const std::string& mime) const {
    // Canonical media_wa_type:
    // 1=image, 2=audio, 3=video, 9=document, 13=sticker
    if (mediaType == 13) return "sticker";
    if (mediaType == 1)  return "image";
    if (mediaType == 2)  return "audio";
    if (mediaType == 3)  return "video";
    if (mediaType == 9)  return "document";

    // Fallback by mime if mediaType missing
    std::string m = toLower(mime);
    if (m.rfind("image/", 0) == 0)   return "image";
    if (m.rfind("audio/", 0) == 0)   return "audio";
    if (m.rfind("video/", 0) == 0)   return "video";
    if (!m.empty())                  return "document";
    return "text";
}

std::string ChatParser::extractEmoji(const std::string& message) const {
    if (message.find("😂") != std::string::npos) return "😂";
    if (message.find("❤️") != std::string::npos) return "❤️";
    if (message.find("😍") != std::string::npos) return "😍";
    if (message.find("😊") != std::string::npos) return "😊";
    return "";
}

std::string ChatParser::extractReaction(const std::string& raw) const {
    if (raw.find("👍") != std::string::npos) return "👍";
    return "";
}

// ============================================================================
// Media location + IDs
// ============================================================================
std::string ChatParser::locateMediaFile(const std::string& mediaRootPath,
                                        const std::string& mediaType,
                                        const std::string& mime,
                                        const std::string& mediaName) const {
    if (mediaRootPath.empty()) return "";

    std::vector<std::string> folders;
    std::string type  = toLower(mediaType);
    std::string mmime = toLower(mime);

    if (type == "image") {
        folders = {
            "WhatsApp Images", "WhatsApp Images/Sent", "Private/WhatsApp Images",
            "WhatsApp Business Images", "WhatsApp Business Images/Sent"
        };
    } else if (type == "video") {
        folders = {
            "WhatsApp Video", "WhatsApp Video/Sent", "Private/WhatsApp Video",
            "WhatsApp Business Video", "WhatsApp Business Video/Sent"
        };
    } else if (type == "audio") {
        folders = {
            "WhatsApp Audio", "WhatsApp Audio/Sent",
            "WhatsApp Voice Notes"
        };
    } else if (type == "sticker") {
        folders = {
            "WhatsApp Stickers"
        };
    } else if (type == "document") {
        folders = {
            "WhatsApp Documents", "WhatsApp Documents/Sent", "Documents",
            "WhatsApp Business Documents", "WhatsApp Business Documents/Sent"
        };
    } else {
        folders = {
            "", "WhatsApp Images", "WhatsApp Video", "WhatsApp Audio",
            "WhatsApp Voice Notes", "WhatsApp Stickers", "WhatsApp Documents", "Documents"
        };
    }

    const fs::path root(mediaRootPath);

    auto tryExact = [&](const fs::path& dir, const std::string& name) -> std::string {
        try {
            fs::path candidate = dir / name;
            if (!name.empty() && fs::exists(candidate) && fs::is_regular_file(candidate)) {
                return candidate.string();
            }
        } catch (...) {}
        return "";
    };

    if (!mediaName.empty()) {
        for (const auto& sub : folders) {
            fs::path dir = root / sub;
            auto found = tryExact(dir, mediaName);
            if (!found.empty()) return found;
        }
    }

    if (!mediaName.empty()) {
        try {
            for (auto it = fs::recursive_directory_iterator(root); it != fs::recursive_directory_iterator(); ++it) {
                if (!it->is_regular_file()) continue;
                if (it->path().filename().string() == mediaName) {
                    return it->path().string();
                }
            }
        } catch (...) {}
    }

    std::string extHint = normalizeMimeHint(mmime);
    if (!extHint.empty()) {
        try {
            for (const auto& sub : folders) {
                fs::path dir = root / sub;
                if (!fs::exists(dir) || !fs::is_directory(dir)) continue;
                for (const auto& entry : fs::recursive_directory_iterator(dir)) {
                    if (!entry.is_regular_file()) continue;
                    if (toLower(entry.path().extension().string()) == toLower(extHint)) {
                        return entry.path().string();
                    }
                }
            }
        } catch (...) {}
    }

    return "";
}

std::string ChatParser::generateMessageId(const ChatMessage& msg) const {
    // Must match IOSBuilder::generateMessageId:
    // seed = sender + timestamp + content; id = first 6 bytes of SHA-256 in lowercase hex, no zero-padding.
    std::string seed = msg.sender + msg.timestamp + msg.content;

    QByteArray hash = FileUtils::SHA256(QByteArray::fromStdString(seed));

    std::stringstream ss;
    ss << std::hex; // lowercase
    for (int i = 0; i < 6; ++i) {
    ss << static_cast<int>(hash[i]); // no zero-padding
}
    
    return ss.str();
}

// ============================================================================
// Utils
// ============================================================================
std::string ChatParser::toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c){ return static_cast<char>(std::tolower(c)); });
    return s;
}

bool ChatParser::fileExists(const std::string& path) {
    try { return fs::exists(path) && fs::is_regular_file(path); }
    catch (...) { return false; }
}

bool ChatParser::isGroupJid(const std::string& jid) {
    // Basic heuristic: group JIDs often contain "@g.us" or a hyphen segment
    return jid.find("@g.us") != std::string::npos || jid.find('-') != std::string::npos;
}

std::string ChatParser::stripJidSuffix(const std::string& jid) {
    auto at = jid.find('@');
    if (at != std::string::npos) {
        return jid.substr(0, at);
    }
    return jid;
}

std::string ChatParser::normalizeMimeHint(const std::string& mime) {
    const std::string m = toLower(mime);

    if (m.rfind("image/jpeg", 0) == 0) return ".jpg";
    if (m.rfind("image/jpg", 0) == 0)  return ".jpg";
    if (m.rfind("image/png", 0) == 0)  return ".png";
    if (m.rfind("image/webp", 0) == 0) return ".webp";

    if (m.rfind("video/mp4", 0) == 0)  return ".mp4";
    if (m.rfind("video/quicktime", 0) == 0) return ".mov";

    if (m.rfind("audio/ogg", 0) == 0)   return ".opus";
    if (m.rfind("audio/opus", 0) == 0)  return ".opus";
    if (m.rfind("audio/mpeg", 0) == 0)  return ".mp3";
    if (m.rfind("audio/mp4", 0) == 0)   return ".m4a";
    if (m.rfind("audio/aac", 0) == 0)   return ".aac";

    if (m.find("pdf") != std::string::npos)  return ".pdf";
    if (m.find("msword") != std::string::npos) return ".doc";
    if (m.find("officedocument.wordprocessingml") != std::string::npos) return ".docx";

    return "";
}