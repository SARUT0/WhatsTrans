#include "utils/JsonUtils.h"
#include <fstream>
#include <iostream>

namespace JsonUtils {

json loadFromFile(const std::string& path) {
    std::ifstream file(path);
    if (!file.is_open()) {
        std::cerr << "[JsonUtils] Failed to open file: " << path << std::endl;
        return json{};
    }

    json j;
    try {
        file >> j;
    } catch (const std::exception& e) {
        std::cerr << "[JsonUtils] JSON parse error: " << e.what() << std::endl;
    }

    return j;
}

bool saveToFile(const std::string& path, const json& data) {
    std::ofstream file(path);
    if (!file.is_open()) {
        std::cerr << "[JsonUtils] Failed to write file: " << path << std::endl;
        return false;
    }

    file << data.dump(2);
    return true;
}

std::vector<std::string> getStringArray(const json& j, const std::string& key) {
    std::vector<std::string> result;
    if (j.contains(key) && j[key].is_array()) {
        for (const auto& item : j[key]) {
            if (item.is_string()) {
                result.push_back(item.get<std::string>());
            }
        }
    }
    return result;
}

std::map<std::string, std::string> getStringMap(const json& j, const std::string& key) {
    std::map<std::string, std::string> result;
    if (j.contains(key) && j[key].is_object()) {
        for (auto& [k, v] : j[key].items()) {
            if (v.is_string()) {
                result[k] = v.get<std::string>();
            }
        }
    }
    return result;
}

std::string prettyPrint(const json& j) {
    return j.dump(2);
}

} // namespace JsonUtils

//------------------------------------------------------------------------------
// ChatMessage <-> JSON
//------------------------------------------------------------------------------
void to_json(JsonUtils::json& j, const ChatMessage& msg) {
    j = JsonUtils::json{
        {"messageId",        msg.messageId},
        {"sender",           msg.sender},
        {"content",          msg.content},
        {"timestamp",        msg.timestamp},
        {"serverTimestamp",  msg.serverTimestamp},
        {"isFromMe",         msg.isFromMe},
        {"mediaType",        msg.mediaType},
        {"mediaPath",        msg.mediaPath},
        {"sourceFileName",   msg.sourceFileName},
        {"thumbnailPath",    msg.thumbnailPath},
        {"isApkAttachment",  msg.isApkAttachment},
        {"emoji",            msg.emoji},
        {"reaction",         msg.reaction},
        {"systemNote",       msg.systemNote},
        {"diagnosticNote",   msg.diagnosticNote},
        {"relativeMediaPath",msg.relativeMediaPath},
        {"fidelityScore",    msg.fidelityScore},
        {"badgeColor",       msg.badgeColor},
        {"isSystemNote",     msg.isSystemNote}
    };
}

void from_json(const JsonUtils::json& j, ChatMessage& msg) {
    j.at("messageId").        get_to(msg.messageId);
    j.at("sender").           get_to(msg.sender);
    j.at("content").          get_to(msg.content);
    j.at("timestamp").        get_to(msg.timestamp);
    j.at("serverTimestamp").  get_to(msg.serverTimestamp);
    j.at("isFromMe").         get_to(msg.isFromMe);
    j.at("mediaType").        get_to(msg.mediaType);
    j.at("mediaPath").        get_to(msg.mediaPath);
    j.at("sourceFileName").   get_to(msg.sourceFileName);
    j.at("thumbnailPath").    get_to(msg.thumbnailPath);
    j.at("isApkAttachment").  get_to(msg.isApkAttachment);
    j.at("emoji").            get_to(msg.emoji);
    j.at("reaction").         get_to(msg.reaction);
    j.at("systemNote").       get_to(msg.systemNote);
    j.at("diagnosticNote").   get_to(msg.diagnosticNote);
    j.at("relativeMediaPath").get_to(msg.relativeMediaPath);
    j.at("fidelityScore").    get_to(msg.fidelityScore);
    j.at("badgeColor").       get_to(msg.badgeColor);
    j.at("isSystemNote").     get_to(msg.isSystemNote);
}

//------------------------------------------------------------------------------
// ChatThread <-> JSON
//------------------------------------------------------------------------------
void to_json(JsonUtils::json& j, const ChatThread& thread) {
    j = JsonUtils::json{
        {"threadId",        thread.threadId},
        {"contactName",     thread.contactName},
        {"jid",             thread.jid},
        {"isGroup",         thread.isGroup},
        {"fidelityScore",   thread.fidelityScore},
        {"badgeColor",      thread.badgeColor},
        {"diagnosticNote",  thread.diagnosticNote},
        // messages is an array of ChatMessage, so adl_serializer will apply above
        {"messages",        thread.messages}
    };
}

void from_json(const JsonUtils::json& j, ChatThread& thread) {
    j.at("threadId").       get_to(thread.threadId);
    j.at("contactName").    get_to(thread.contactName);
    j.at("jid").            get_to(thread.jid);
    j.at("isGroup").        get_to(thread.isGroup);
    j.at("fidelityScore").  get_to(thread.fidelityScore);
    j.at("badgeColor").     get_to(thread.badgeColor);
    j.at("diagnosticNote"). get_to(thread.diagnosticNote);
    j.at("messages").       get_to(thread.messages);
}
