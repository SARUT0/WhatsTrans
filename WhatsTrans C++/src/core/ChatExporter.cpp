#include "core/ChatExporter.h"
#include <QString>
#include "utils/FileUtils.h"
#include "common/CommonTypes.h"

ChatExporter::ChatExporter(QObject* parent)
    : QObject(parent)
{}

// Simple wrapper when no progress/log callbacks are provided
bool ChatExporter::exportJson(const std::vector<ChatThread>& chats,
                              const QString& outputDir)
{
    // No-op lambdas for progress/log
    return exportJson(chats,
                      outputDir,
                      [](int){},
                      [](QString){});
}

bool ChatExporter::exportJson(const std::vector<ChatThread>& chats,
                              const QString& outputDir,
                              SimpleProgressFn progress,
                              LogFn log)
{
    const int totalThreads = static_cast<int>(chats.size());
    if (progress) progress(0);

    // Build root JSON
    JsonUtils::json root;
    root["threads"] = JsonUtils::json::array();

    for (int i = 0; i < totalThreads; ++i) {
        const ChatThread& thread = chats[i];
        if (log) {
            log(QString("Exporting thread: %1 (%2/%3)")
                .arg(QString::fromStdString(thread.threadId))
                .arg(i + 1)
                .arg(totalThreads));
        }

        JsonUtils::json t;
        t["contact_name"]    = thread.contactName;
        t["thread_id"]       = thread.threadId;
        t["fidelity_score"]  = thread.fidelityScore;
        t["badge_color"]     = thread.badgeColor;
        t["diagnostic_note"] = thread.diagnosticNote;

        t["messages"] = JsonUtils::json::array();
        for (const auto& msg : thread.messages) {
            JsonUtils::json m;
            m["message_id"]         = msg.messageId;
            m["sender"]             = msg.sender;
            m["content"]            = msg.content;
            m["timestamp"]          = msg.timestamp;
            m["server_timestamp"]   = msg.serverTimestamp;
            m["is_from_me"]         = msg.isFromMe;
            m["media_type"]         = msg.mediaType;
            m["media_path"]         = msg.mediaPath;
            m["source_file_name"]   = msg.sourceFileName;
            m["thumbnail_path"]     = msg.thumbnailPath;
            m["is_apk_attachment"]  = msg.isApkAttachment;
            m["emoji"]              = msg.emoji;
            m["reaction"]           = msg.reaction;
            m["system_note"]        = msg.systemNote;
            m["diagnostic_note"]    = msg.diagnosticNote;
            m["relative_media_path"]= msg.relativeMediaPath;
            m["fidelity_score"]     = msg.fidelityScore;
            m["badge_color"]        = msg.badgeColor;
            m["is_system_note"]     = msg.isSystemNote;

            t["messages"].push_back(std::move(m));
        }

        root["threads"].push_back(std::move(t));

        if (progress && totalThreads > 0) {
            progress(static_cast<int>((i + 1) * 100 / totalThreads));
        }
    }

    // Determine output path: <outputDir>/parsed_chats.json
    const QString jsonFileQ = FileUtils::joinPath(outputDir, "parsed_chats.json");
    const std::string filePath = jsonFileQ.toStdString();

    // Save JSON
    if (!JsonUtils::saveToFile(filePath, root)) {
        const QString errMsg = QString("❌ ChatExporter failed to write JSON to: %1").arg(jsonFileQ);
        if (log) log(errMsg);
        else logger.logError(errMsg.toStdString());
        return false;
    }

    // Final logs
    const QString okMsg = QString("✅ ChatExporter wrote JSON to: %1").arg(jsonFileQ);
    if (log) log(okMsg);
    logger.log(okMsg.toStdString());
    return true;
}