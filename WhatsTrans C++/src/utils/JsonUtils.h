#ifndef JSONUTILS_H
#define JSONUTILS_H
#include <string>
#include <vector>
#include <map>
#include "nlohmann/json.hpp"

// Include your models so that to_json/from_json know their definitions
#include "models/ChatMessage.h"
#include "models/ChatThread.h"

namespace JsonUtils {
    using json = nlohmann::json;

    json loadFromFile(const std::string& path);
    bool saveToFile(const std::string& path, const json& data);

    std::vector<std::string> getStringArray(const json& j, const std::string& key);
    std::map<std::string, std::string> getStringMap(const json& j, const std::string& key);

    std::string prettyPrint(const json& j);
}

// These free functions let nlohmann::json automatically (de)serialize your models.
// They must live at global scope (same namespace as your ChatMessage and ChatThread).

// ChatMessage serialization
void to_json(JsonUtils::json& j, const ChatMessage& msg);
void from_json(const JsonUtils::json& j, ChatMessage& msg);

// ChatThread serialization
void to_json(JsonUtils::json& j, const ChatThread& thread);
void from_json(const JsonUtils::json& j, ChatThread& thread);

#endif // JSONUTILS_H
