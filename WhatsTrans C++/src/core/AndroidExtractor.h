#ifndef ANDROIDEXTRACTOR_H
#define ANDROIDEXTRACTOR_H

#include <string>
#include <vector>
#include <map>
#include <utility> // for std::pair
#include "models/ChatThread.h"
#include "core/ChatParser.h" // <-- include ChatParser so we can inherit

class AndroidExtractor : public ChatParser { // <-- now inherits from ChatParser
public:
    AndroidExtractor();

    // ADB and backup handling
    bool createBackup(const std::string& outputPath);         // Triggers ADB backup
    bool extractBackup(const std::string& backupFilePath);    // Extracts .ab to .tar

    // Finders
    std::string findKeyFile();                                // Locates key file
    std::string findDatabase();                               // Locates msgstore.db
    std::string findWaDb();                                   // Locates wa.db for contact resolution
    std::vector<std::string> findMediaFiles();                // Locates media files (absolute paths)

    // Exact+Safe mode additions
    std::string getMediaRootPath() const;                     // Returns WhatsApp/Media root
    std::vector<std::pair<std::string, std::string>> getMediaFilePairs() const; // {relative, absolute}

    // Preview and integration
    std::vector<ChatThread> simulateChatThreads();            // Build preview threads
    std::map<std::string, std::string> getMediaMap() const;   // MessageID → relative media path
    std::map<std::string, std::string> getAbsoluteMediaMap() const; // MessageID → absolute media path (NEW)

private:
    // Paths and collections
    std::string keyFilePath;
    std::string databasePath;
    std::string waDbPath;
    std::string mediaRootPath;

    std::vector<std::string> mediaPaths;
    std::vector<std::pair<std::string, std::string>> mediaFilePairs;
    std::map<std::string, std::string> mediaMap;              // msgId → relativePath
    std::map<std::string, std::string> absoluteMediaMap;      // msgId → absolutePath (NEW)
    std::map<std::string, std::string> jidToName;             // jid → display_name

    // Helpers
    bool isApkFile(const std::string& mediaPath);
    std::string resolveMediaType(const std::string& filePath);
    std::string extractEmoji(const std::string& text);
    std::string extractReaction(const std::string& text);
    std::string computeRelativePath(const std::string& fullPath, const std::string& root) const;

    // TAR extraction (drop-in, no external dependency)
    bool extractFileFromTar(const std::string& tarPath,
                            const std::string& needle,
                            const std::string& outPath);

    // wa.db parsing and scoring
    void parseWaDb(const std::string& waDbPath);
    void scoreThread(ChatThread& thread);

    // Full-media mapping
    void buildFullMediaMap(std::vector<ChatThread>& threads); // Map all mediaPaths → mediaMap
    ChatThread& ensureGenericMediaThread(std::vector<ChatThread>& threads); // Catch-all thread
    std::string deriveMessageIdForPath(const std::string& path); // Stable ID for media-only messages
};

#endif