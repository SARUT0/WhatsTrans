#ifndef IOSBUILDER_H
#define IOSBUILDER_H

#include <QObject>
#include <QString>
#include <vector>
#include <map>
#include <functional>
#include <string>
#include "models/ChatMessage.h"
#include "models/ChatThread.h"

// Pure-std settings for IOSBuilder
struct IOSBuilderSettings {
    bool skipVideos       = false;
    bool enableHashing    = true;
    std::string hashAlgorithm = "sha256";
};

// Progress callback: label, current, total
using IOSBuildProgress = std::function<void(const std::string& label,
                                            int current,
                                            int total)>;

class IOSBuilder : public QObject {
    Q_OBJECT

public:
    explicit IOSBuilder(QObject* parent = nullptr);

    // Configuration (called directly or via QMetaObject::invokeMethod)
    Q_INVOKABLE void setMediaRoot(const QString& mediaRoot);

    void setOutputPath(const std::string& path);
    void setProgressCallback(IOSBuildProgress cb);
    void setVerboseLogging(bool enabled);

    // Transfer settings (std types; converted in .cpp)
    void setTransferSettings(const IOSBuilderSettings& settings);
    void setSkipVideos(bool skip);
    void setHashingEnabled(bool enabled);
    void setHashAlgorithm(const std::string& algo);

    // Data ingestion
    void loadChatData(const std::vector<ChatThread>& chats);
    void setMediaMap(const std::map<std::string, std::string>& map);

    // Build phases
    bool buildChatStorage();
    bool buildPlists();
    bool buildAll(const std::vector<std::string>& mediaPaths = {});
    bool copyMediaFiles(const std::vector<std::string>& mediaPaths);

private:
    // Internal state
    std::string outputPath;
    std::vector<ChatThread> chatThreads;
    std::map<std::string, std::string> mediaMap;
    IOSBuilderSettings xferSettings;
    IOSBuildProgress progressCb;
    bool verbose = true;
    QString mediaRoot;  // ✅ Added to match setMediaRoot()

    // Helpers (defined in .cpp)
    bool writeSQLite();
    bool writePlist(const std::string& filename, const std::string& content);
    bool writeManifestJson();

    std::string hashPath(const std::string& path);
    std::string generateMessageId(const ChatMessage& msg);
    std::string ensureTrailingSlash(const std::string& p) const;

    static bool fileExists(const std::string& path);
    static std::string filenameOnly(const std::string& path);
    static std::string joinPath(const std::string& a, const std::string& b);
    static std::string normalizedExt(const std::string& path);

    void report(const std::string& label, int current, int total);
    static std::string toLowerAscii(std::string s);
};

#endif // IOSBUILDER_H
