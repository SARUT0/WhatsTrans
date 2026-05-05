#ifndef RESTOREPREVIEWER_H
#define RESTOREPREVIEWER_H

#include <string>
#include <vector>
#include <map>
#include <functional>
#include <QString>
#include <QDateTime>

#include "models/ChatThread.h"

// High-level scoring for major subsystems of the restore
struct SectionScore {
    std::string name;        // e.g., "Database", "Media", "Structure", "Metadata"
    int         score = 100; // 0..100
    std::string badgeColor;  // green, light-yellow, medium-yellow, dark-yellow, light-red, dark-red
    std::string note;        // human-readable diagnostic
};

// Per-chat fidelity summary (used by IOSRestoreView)
struct ChatFidelity {
    std::string contactName;
    int         score = 100;       // 0..100
    std::string badgeColor;
    std::string note;              // reasons for lost fidelity or warnings
    int         messagesCount = 0;
    int         mediaCount = 0;
    int         missingMedia = 0;
    int         unsupportedCount = 0; // e.g., APKs
};

// RestorePreviewer inspects a prepared iOS-style backup folder and provides:
// - overall fidelity score
// - per-section scores and notes
// - per-chat fidelity summaries
// - restore warnings (blocking or risky issues)
class RestorePreviewer {
public:
    RestorePreviewer();
    ~RestorePreviewer();

    // Enable/disable emoji rendering impact within fidelity analysis
    void setEmojiEnabled(bool enabled);

    // Provide threads directly (bypasses on-disk JSON/DB for scoring)
    void ingestThreads(const std::vector<ChatThread>& threads);

    // Compute section scores and per-chat fidelity with progress/log callbacks
    bool compute(const std::function<void(int)>& progressCb,
                 const std::function<void(const QString&)>& logCb);

    // Validate that the basic iOS-style backup structure exists and is coherent.
    bool validateBackupStructure(const std::string& iosRoot);

    // Returns warnings found during the last validate/simulate run.
    std::vector<std::string> getRestoreWarnings() const;

    // Simulate what a restore would look like: read DB/parsed data and construct preview threads.
    // This function does not modify the filesystem; it only reads.
    void simulateRestorePreview(const std::string& iosRoot, std::vector<ChatThread>& outThreads);

    // Overall fidelity score [0..100] after simulate/validate.
    int getFidelityScore() const;

    // Per-section diagnostic scores (DB, Media, Structure, Metadata).
    std::vector<SectionScore> getSectionScores() const;

    // Per-chat fidelity summaries (aligned in order with simulateRestorePreview output).
    std::vector<ChatFidelity> getChatScores() const;

private:
    // Internal state for last run
    std::string m_iosRoot;
    std::vector<std::string> m_warnings;
    std::vector<SectionScore> m_sections;
    std::vector<ChatFidelity> m_chatScores;
    int m_totalScore = 100;

    // Metadata flags (read from metadata.json if present)
    bool m_skipVideos = false;
    bool m_exactSafeMode = true;
    bool m_zipPackaging = false;
    bool m_hashing = false;

    // New state for in-memory scoring and emoji handling
    bool m_emojiEnabled = false;
    std::vector<ChatThread> m_ingestedThreads;

    // Helpers
    void resetState();
    void readMetadataIfPresent();
    void scoreStructure();
    void scoreDatabase();
    void scoreMedia(const std::vector<ChatThread>& threads);
    void scoreMetadata();

    // Chat scoring helpers
    ChatFidelity analyzeThread(const ChatThread& thread) const;

    // Utilities
    static std::string badgeForScore(int score);
    static int clampScore(int s);
    static bool fileExists(const QString& path);
    static bool dirExists(const QString& path);
    static int percent(int part, int total);

    // Reading chat material for preview. In your pipeline, this may pull from ChatStorage.sqlite.
    // For now, we allow fallback to an exported JSON if present; otherwise we reuse in-memory threads if provided upstream.
    void loadThreadsFallbackJSON(std::vector<ChatThread>& outThreads) const;

    // Paths
    QString iosRootQ() const;

    // Constants
    QString chatDbPath() const;
    QString manifestPlistPath() const;
    QString infoPlistPath() const;
    QString statusPlistPath() const;
    QString mediaRootPath() const;
    QString metadataPath() const;
};

#endif // RESTOREPREVIEWER_H