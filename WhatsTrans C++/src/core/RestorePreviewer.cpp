#include "core/RestorePreviewer.h"

#include <QFileInfo>
#include <QFile>
#include <QDir>
#include <QTextStream>
#include <QDateTime>
#include <QSet>
#include <algorithm>

#include "utils/JsonUtils.h"
#include "gui/MediaPreviewer.h"

// ------------------------------ Construction --------------------------------

RestorePreviewer::RestorePreviewer() = default;
RestorePreviewer::~RestorePreviewer() = default;

// ------------------------------ New API methods ------------------------------

void RestorePreviewer::setEmojiEnabled(bool enabled) {
    m_emojiEnabled = enabled;
}

void RestorePreviewer::ingestThreads(const std::vector<ChatThread>& threads) {
    m_ingestedThreads = threads;
}

bool RestorePreviewer::compute(const std::function<void(int)>& progressCb,
                               const std::function<void(const QString&)>& logCb) {
    // Real scoring pass using ingested threads if provided; otherwise fallback-load.
    resetState();
    readMetadataIfPresent();

    // 0 -> 10: validating structure (light)
    scoreStructure();
    if (progressCb) progressCb(10);
    if (logCb) logCb(QStringLiteral("Structure scored."));

    // Build the working thread set
    std::vector<ChatThread> workingThreads;
    if (!m_ingestedThreads.empty()) {
        workingThreads = m_ingestedThreads; // copy to keep constness on helpers
        if (logCb) logCb(QStringLiteral("Using in-memory threads for fidelity scoring."));
    } else {
        loadThreadsFallbackJSON(workingThreads);
        if (logCb) logCb(QStringLiteral("Loaded threads via fallback JSON for fidelity scoring."));
    }

    // 10 -> 50: per-chat analysis
    m_chatScores.clear();
    m_chatScores.reserve(workingThreads.size());
    int idx = 0;
    for (const auto& t : workingThreads) {
        m_chatScores.push_back(analyzeThread(t));
        if (progressCb && !workingThreads.empty()) {
            // Map roughly across this segment
            int seg = 10 + ((idx + 1) * 40) / std::max<int>(1, (int)workingThreads.size());
            progressCb(seg);
        }
        ++idx;
    }
    if (logCb) logCb(QStringLiteral("Per-chat fidelity analyzed."));

    // 50 -> 70: database score
    scoreDatabase();
    if (progressCb) progressCb(70);

    // 70 -> 90: media score (uses workingThreads)
    scoreMedia(workingThreads);
    if (progressCb) progressCb(90);

    // 90 -> 98: metadata score
    scoreMetadata();
    if (progressCb) progressCb(98);

    // Combine sections
    int sum = 0;
    for (const auto& sec : m_sections) sum += clampScore(sec.score);
    m_totalScore = m_sections.empty() ? 100 : sum / (int)m_sections.size();

    if (progressCb) progressCb(100);
    if (logCb) logCb(QStringLiteral("Fidelity scoring complete."));
    return true;
}

// --------------------------------- Public API --------------------------------

bool RestorePreviewer::validateBackupStructure(const std::string& iosRoot) {
    resetState();
    m_iosRoot = iosRoot;
    readMetadataIfPresent();

    // Required top-level files for a typical iOS backup (placeholder list; adapt as needed)
    const bool hasDb      = fileExists(chatDbPath());
    const bool hasInfo    = fileExists(infoPlistPath());
    const bool hasManifest= fileExists(manifestPlistPath());
    const bool hasStatus  = fileExists(statusPlistPath());
    const bool hasMedia   = dirExists(mediaRootPath());

    if (!hasDb)      m_warnings.push_back("Chat database missing (ChatStorage.sqlite).");
    if (!hasInfo)    m_warnings.push_back("Info.plist missing.");
    if (!hasManifest)m_warnings.push_back("Manifest.plist missing.");
    if (!hasStatus)  m_warnings.push_back("Status.plist missing.");
    if (!hasMedia)   m_warnings.push_back("Media directory missing.");

    // Score structure section immediately
    scoreStructure();

    // Consider structure invalid if a majority of core files are missing.
    int missingCore = (!hasDb) + (!hasInfo) + (!hasManifest) + (!hasStatus);
    return missingCore <= 2; // allow soft validation to still preview
}

std::vector<std::string> RestorePreviewer::getRestoreWarnings() const {
    return m_warnings;
}

void RestorePreviewer::simulateRestorePreview(const std::string& iosRoot, std::vector<ChatThread>& outThreads) {
    // If iosRoot differs, re-validate implicitly to refresh metadata and warnings
    if (m_iosRoot != iosRoot) {
        validateBackupStructure(iosRoot);
    }

    // Try to load preview threads. In real system, you'd read ChatStorage.sqlite and reconstruct threads.
    // For now, we try a JSON fallback next to android_export or ios root.
    loadThreadsFallbackJSON(outThreads);

    // Compute per-chat scores using MediaPreviewer diagnostics
    m_chatScores.clear();
    m_chatScores.reserve(outThreads.size());
    for (const auto& t : outThreads) {
        m_chatScores.push_back(analyzeThread(t));
    }

    // Score database & media & metadata sections after we have context
    scoreDatabase();
    scoreMedia(outThreads);
    scoreMetadata();

    // Combine section scores into total
    int sum = 0;
    int count = 0;
    for (const auto& sec : m_sections) {
        sum += clampScore(sec.score);
        count++;
    }
    m_totalScore = (count > 0) ? (sum / count) : 100;
}

int RestorePreviewer::getFidelityScore() const {
    return clampScore(m_totalScore);
}

std::vector<SectionScore> RestorePreviewer::getSectionScores() const {
    return m_sections;
}

std::vector<ChatFidelity> RestorePreviewer::getChatScores() const {
    return m_chatScores;
}

// --------------------------------- Helpers -----------------------------------

void RestorePreviewer::resetState() {
    m_warnings.clear();
    m_sections.clear();
    m_chatScores.clear();
    m_totalScore = 100;
    m_skipVideos = false;
    m_exactSafeMode = true;
    m_zipPackaging = false;
    m_hashing = false;
}

void RestorePreviewer::readMetadataIfPresent() {
    // Read ios_root/metadata.json if present to capture skipVideos and other flags
    QFileInfo fi(metadataPath());
    if (!fi.exists()) return;

    auto j = JsonUtils::loadFromFile(metadataPath().toStdString());
    if (j.is_null()) return;

    try {
        if (j.contains("skip_videos"))      m_skipVideos   = j["skip_videos"].get<bool>();
        if (j.contains("exact_safe_mode"))  m_exactSafeMode= j["exact_safe_mode"].get<bool>();
        if (j.contains("zip_packaging"))    m_zipPackaging = j["zip_packaging"].get<bool>();
        if (j.contains("hashing"))          m_hashing      = j["hashing"].get<bool>();
    } catch (...) {
        // Non-fatal
    }
}

void RestorePreviewer::scoreStructure() {
    SectionScore sec;
    sec.name = "Structure";

    int issues = 0;
    if (!fileExists(chatDbPath()))       { issues++; }
    if (!fileExists(infoPlistPath()))    { issues++; }
    if (!fileExists(manifestPlistPath())){ issues++; }
    if (!fileExists(statusPlistPath()))  { issues++; }
    if (!dirExists(mediaRootPath()))     { issues++; }

    if (issues == 0) {
        sec.score = 100;
        sec.badgeColor = "green";
        sec.note = "All expected top-level files and folders are present.";
    } else if (issues == 1) {
        sec.score = 95;
        sec.badgeColor = "light-yellow";
        sec.note = "One structural item is missing, but restore may still proceed.";
    } else if (issues == 2) {
        sec.score = 90;
        sec.badgeColor = "medium-yellow";
        sec.note = "Some structure gaps found; review recommended.";
    } else if (issues == 3) {
        sec.score = 85;
        sec.badgeColor = "dark-yellow";
        sec.note = "Multiple structural gaps; restore could be incomplete.";
    } else if (issues == 4) {
        sec.score = 75;
        sec.badgeColor = "light-red";
        sec.note = "Major structural gaps; restore at risk.";
    } else {
        sec.score = 65;
        sec.badgeColor = "dark-red";
        sec.note = "Critical structural issues; restore may fail.";
    }

    m_sections.push_back(sec);
}

void RestorePreviewer::scoreDatabase() {
    SectionScore sec;
    sec.name = "Database";

    // Placeholder heuristic: if ChatStorage.sqlite exists, call it healthy for now.
    if (fileExists(chatDbPath())) {
        sec.score = 98;
        sec.badgeColor = "green";
        sec.note = "Chat database present. Schema not verified in preview.";
    } else {
        sec.score = 70;
        sec.badgeColor = "light-red";
        sec.note = "Chat database missing; restore will not include messages.";
        m_warnings.push_back("No chat database found; only media might transfer.");
    }

    m_sections.push_back(sec);
}

void RestorePreviewer::scoreMedia(const std::vector<ChatThread>& threads) {
    SectionScore sec;
    sec.name = "Media";

    int totalMedia = 0;
    int missingMedia = 0;
    int unsupported = 0;

    for (const auto& t : threads) {
        for (const auto& m : t.messages) {
            if (!m.mediaPath.empty()) {
                totalMedia++;

                QString msgPath = QDir::fromNativeSeparators(QString::fromStdString(m.mediaPath));
                QString fullPath;
                QFileInfo fi(msgPath);
                if (fi.isAbsolute() && fi.exists() && fi.isFile()) {
                    fullPath = fi.filePath();
                } else {
                    fullPath = iosRootQ() + "/ios_backup/" + msgPath;
                }

                const auto prev = MediaPreviewer::loadPreview(fullPath, 96);
                if (!prev.found) missingMedia++;
                if (prev.type == "apk" || m.isApkAttachment) unsupported++;
                if (prev.type == "video" && m_skipVideos) {
                    // excluded by user preference
                }
            }
        }
    }

    if (totalMedia == 0) {
        sec.score = 98;
        sec.badgeColor = "green";
        sec.note = "No media detected in chats; nothing to go missing.";
    } else {
        int missingPct = percent(missingMedia, totalMedia);
        int penalty = std::min(40, missingPct / 2 + unsupported * 2);
        int base = 100 - penalty;
        if (m_skipVideos) base = std::min(100, base + 5);
        sec.score = clampScore(base);

        if (sec.score >= 95)      sec.badgeColor = "green";
        else if (sec.score >= 90) sec.badgeColor = "light-yellow";
        else if (sec.score >= 85) sec.badgeColor = "medium-yellow";
        else if (sec.score >= 80) sec.badgeColor = "dark-yellow";
        else if (sec.score >= 70) sec.badgeColor = "light-red";
        else                      sec.badgeColor = "dark-red";

        QStringList parts;
        parts << QString("Media total: %1").arg(totalMedia);
        if (missingMedia > 0) parts << QString("Missing: %1").arg(missingMedia);
        if (unsupported > 0)  parts << QString("Unsupported: %1").arg(unsupported);
        if (m_skipVideos)     parts << "Videos were excluded by user preference.";
        sec.note = parts.join(" | ").toStdString();
    }

    m_sections.push_back(sec);
}

void RestorePreviewer::scoreMetadata() {
    SectionScore sec;
    sec.name = "Metadata";

    QFileInfo meta(metadataPath());
    if (!meta.exists()) {
        sec.score = 90;
        sec.badgeColor = "dark-yellow";
        sec.note = "metadata.json not found; limited insight into user settings.";
        m_sections.push_back(sec);
        return;
    }

    sec.score = 98;
    sec.badgeColor = "green";

    QStringList notes;
    notes << "metadata.json present";
    notes << QString("Exact+Safe: %1").arg(m_exactSafeMode ? "on" : "off");
    notes << QString("Skip videos: %1").arg(m_skipVideos ? "yes" : "no");
    if (m_zipPackaging) notes << "Packaged: yes";
    if (m_hashing)      notes << "Hashing: on";

    sec.note = notes.join(" | ").toStdString();
    m_sections.push_back(sec);
}

ChatFidelity RestorePreviewer::analyzeThread(const ChatThread& thread) const {
    ChatFidelity cf;
    cf.contactName = thread.contactName;
    cf.messagesCount = (int)thread.messages.size();

    int mediaTotal = 0;
    int missing = 0;
    int unsupported = 0;
    int emojiMsgs = 0;

    // Walk messages for media diagnostics
    for (const auto& m : thread.messages) {
        if (!m.emoji.empty()) emojiMsgs++;

        if (!m.mediaPath.empty()) {
            mediaTotal++;

            // Resolve media path: absolute if exists, otherwise iosRoot/ios_backup/<relative>
            QString msgPath = QDir::fromNativeSeparators(QString::fromStdString(m.mediaPath));
            QString fullPath;
            QFileInfo fi(msgPath);
            if (fi.isAbsolute() && fi.exists() && fi.isFile()) {
                fullPath = fi.filePath();
            } else {
                fullPath = iosRootQ() + "/ios_backup/" + msgPath;
            }

            const auto prev = MediaPreviewer::loadPreview(fullPath, 96);
            if (!prev.found) {
                // Videos skipped don't count as "missing", but they still reduce confidence slightly in section score, not per-chat
                if (!(prev.type == "video" && m_skipVideos)) {
                    missing++;
                }
            }
            if (prev.type == "apk" || m.isApkAttachment) unsupported++;
        }
    }

    cf.mediaCount = mediaTotal;
    cf.missingMedia = missing;
    cf.unsupportedCount = unsupported;

    // Initial score: start at 100
    int s = 100;

    // Deduct for missing media
    if (mediaTotal > 0) {
        int missPct = percent(missing, mediaTotal);
        s -= std::min(30, (missPct / 3) + missing); // cap penalty
    }

    // Deduct for unsupported attachments (APKs)
    s -= std::min(10, unsupported * 2);

    // Soft penalty if diagnostic note exists in the thread model
    if (!thread.diagnosticNote.empty()) {
        s -= 5;
    }

    // Small, real impact of emoji rendering setting: if emojis exist but rendering is off, tiny penalty
    if (emojiMsgs > 0 && !m_emojiEnabled) {
        s -= std::min(2, emojiMsgs > 0 ? 2 : 0);
    }

    cf.score = clampScore(s);
    cf.badgeColor = badgeForScore(cf.score);

    // Construct note
    QStringList notes;
    if (!thread.diagnosticNote.empty()) {
        notes << QString::fromStdString(thread.diagnosticNote);
    }
    if (missing > 0) {
        notes << QString("Missing media: %1").arg(missing);
    }
    if (unsupported > 0) {
        notes << QString("Unsupported attachments: %1").arg(unsupported);
    }
    if (emojiMsgs > 0 && !m_emojiEnabled) {
        notes << "Emoji rendering disabled; visual fidelity slightly reduced.";
    }
    if (cf.score >= 98) {
        notes << "Perfect thread.";
    } else if (cf.score >= 92) {
        notes << "Minor gaps detected.";
    } else if (cf.score >= 85) {
        notes << "Some gaps detected; review recommended.";
    } else {
        notes << "Significant gaps; proceed with caution.";
    }
    cf.note = notes.join(" | ").toStdString();

    return cf;
}

// --------------------------------- Utilities --------------------------------

std::string RestorePreviewer::badgeForScore(int score) {
    if (score >= 97) return "green";
    if (score >= 92) return "light-yellow";
    if (score >= 88) return "medium-yellow";
    if (score >= 84) return "dark-yellow";
    if (score >= 75) return "light-red";
    return "dark-red";
}

int RestorePreviewer::clampScore(int s) {
    return std::max(0, std::min(100, s));
}

bool RestorePreviewer::fileExists(const QString& path) {
    return QFileInfo::exists(path) && QFileInfo(path).isFile();
}

bool RestorePreviewer::dirExists(const QString& path) {
    return QFileInfo::exists(path) && QFileInfo(path).isDir();
}

int RestorePreviewer::percent(int part, int total) {
    if (total <= 0) return 0;
    return int((double(part) / double(total)) * 100.0 + 0.5);
}
void RestorePreviewer::loadThreadsFallbackJSON(std::vector<ChatThread>& outThreads) const {
    outThreads.clear();

    // Try ios_root/transfer_export.json first (written by orchestrator if enabled)
    const QString primary = iosRootQ() + "/transfer_export.json";
    auto j = JsonUtils::loadFromFile(primary.toStdString());
    if (!j.is_null() && j.contains("threads") && j["threads"].is_array()) {
        try {
            for (auto& th : j["threads"]) {
                ChatThread t;
                // Thread‐level fields
                t.threadId      = th.value("threadId", "");
                t.contactName   = th.value("contactName", "");
                t.jid           = th.value("jid", "");
                t.isGroup       = th.value("isGroup", false);
                t.fidelityScore = th.value("fidelityScore", 100);
                t.badgeColor    = th.value("badgeColor", "green");
                t.diagnosticNote= th.value("diagnosticNote", "");

                if (th.contains("messages") && th["messages"].is_array()) {
                    for (auto& m : th["messages"]) {
                        ChatMessage msg;
                        // Message‐level fields
                        msg.messageId       = m.value("messageId", "");
                        msg.sender          = m.value("sender", "");
                        msg.content         = m.value("content", "");
                        msg.timestamp       = m.value("timestamp", "");
                        msg.serverTimestamp = m.value("serverTimestamp", "");
                        msg.isFromMe        = m.value("isFromMe", false);
                        msg.mediaType       = m.value("mediaType", "");
                        msg.mediaPath       = m.value("mediaPath", "");
                        msg.sourceFileName  = m.value("sourceFileName", "");
                        msg.thumbnailPath   = m.value("thumbnailPath", "");
                        msg.isApkAttachment = m.value("isApkAttachment", false);
                        msg.emoji           = m.value("emoji", "");
                        msg.reaction        = m.value("reaction", "");
                        msg.systemNote      = m.value("systemNote", "");
                        msg.diagnosticNote  = m.value("diagnosticNote", "");

                        t.messages.push_back(std::move(msg));
                    }
                }
                outThreads.push_back(std::move(t));
            }
            return;
        } catch (...) {
            // Fall through to secondary
        }
    }

    // Fallback: look for android_export/parsed_chats.json if user copied it in
    const QString secondary = iosRootQ() + "/../android_export/parsed_chats.json";
    auto j2 = JsonUtils::loadFromFile(secondary.toStdString());
    if (!j2.is_null() && j2.contains("threads") && j2["threads"].is_array()) {
        try {
            for (auto& th : j2["threads"]) {
                ChatThread t;
                // Thread‐level fields
                t.threadId      = th.value("threadId", "");
                t.contactName   = th.value("contactName", "");
                t.jid           = th.value("jid", "");
                t.isGroup       = th.value("isGroup", false);
                t.fidelityScore = th.value("fidelityScore", 100);
                t.badgeColor    = th.value("badgeColor", "green");
                t.diagnosticNote= th.value("diagnosticNote", "");

                if (th.contains("messages") && th["messages"].is_array()) {
                    for (auto& m : th["messages"]) {
                        ChatMessage msg;
                        // Message‐level fields
                        msg.messageId       = m.value("messageId", "");
                        msg.sender          = m.value("sender", "");
                        msg.content         = m.value("content", "");
                        msg.timestamp       = m.value("timestamp", "");
                        msg.serverTimestamp = m.value("serverTimestamp", "");
                        msg.isFromMe        = m.value("isFromMe", false);
                        msg.mediaType       = m.value("mediaType", "");
                        msg.mediaPath       = m.value("mediaPath", "");
                        msg.sourceFileName  = m.value("sourceFileName", "");
                        msg.thumbnailPath   = m.value("thumbnailPath", "");
                        msg.isApkAttachment = m.value("isApkAttachment", false);
                        msg.emoji           = m.value("emoji", "");
                        msg.reaction        = m.value("reaction", "");
                        msg.systemNote      = m.value("systemNote", "");
                        msg.diagnosticNote  = m.value("diagnosticNote", "");

                        t.messages.push_back(std::move(msg));
                    }
                }
                outThreads.push_back(std::move(t));
            }
            return;
        } catch (...) {
            // Ignore
        }
    }

    // If neither is present, outThreads remains empty; GUI handles empty gracefully.
}

// --------------------------------- Paths ------------------------------------

QString RestorePreviewer::iosRootQ() const {
    return QDir::fromNativeSeparators(QString::fromStdString(m_iosRoot));
}

QString RestorePreviewer::chatDbPath() const {
    return iosRootQ() + "/ChatStorage.sqlite";
}

QString RestorePreviewer::manifestPlistPath() const {
    return iosRootQ() + "/Manifest.plist";
}

QString RestorePreviewer::infoPlistPath() const {
    return iosRootQ() + "/Info.plist";
}

QString RestorePreviewer::statusPlistPath() const {
    return iosRootQ() + "/Status.plist";
}

QString RestorePreviewer::mediaRootPath() const {
    return iosRootQ() + "/MediaDomain/WhatsApp";
}

QString RestorePreviewer::metadataPath() const {
    return iosRootQ() + "/metadata.json";
}