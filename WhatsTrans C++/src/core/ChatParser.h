#ifndef CHATPARSER_H
#define CHATPARSER_H

#include <vector>
#include <string>
#include <cstdint>
#include <unordered_map>
#include <map>
#include "models/ChatThread.h"
#include "models/ChatMessage.h"

// ChatParser reads WhatsApp msgstore + wa.db and produces ChatThread objects.
// - Backward compatible: can run without wa.db or media root.
// - Media-aware: can locate files under a provided media root.
// - Schema-aligned: generates messageId exactly like IOSBuilder (seed = sender+timestamp+content).
class ChatParser {
public:
    // Polymorphic base: virtual destructor so dynamic_cast works
    virtual ~ChatParser() = default;

    // Backward-compatible signature (no media mapping)
    std::vector<ChatThread> parse(const std::string& msgstorePath,
                                  const std::string& keyPath,
                                  const std::string& waDbPath);

    // Upgraded signature with media root for full media-aware parsing
    std::vector<ChatThread> parse(const std::string& msgstorePath,
                                  const std::string& keyPath,
                                  const std::string& waDbPath,
                                  const std::string& mediaRootPath);

private:
    // Contacts
    void loadContactNames(const std::string& waDbPath);
    std::string resolveContactName(const std::string& jid) const;

    // Message helpers
    std::string formatTimestampToSeconds(int64_t rawTimestampMs) const; // returns seconds as string
    std::string detectMediaType(int mediaType, const std::string& mime) const;
    std::string extractEmoji(const std::string& message) const;
    std::string extractReaction(const std::string& raw) const;

    // Media path resolution and IDs
    std::string locateMediaFile(const std::string& mediaRootPath,
                                const std::string& mediaType,
                                const std::string& mime,
                                const std::string& mediaName) const;

    std::string generateMessageId(const ChatMessage& msg) const; // matches IOSBuilder

    // Utils
    static std::string toLower(std::string s);
    static bool fileExists(const std::string& path);

    // Extra helpers
    static bool isGroupJid(const std::string& jid);
    static std::string stripJidSuffix(const std::string& jid);
    static std::string normalizeMimeHint(const std::string& mime);

    // Contact cache
    std::unordered_map<std::string, std::string> contactMap;
};

#endif