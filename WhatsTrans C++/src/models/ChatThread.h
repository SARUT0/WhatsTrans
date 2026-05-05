#pragma once

#include <string>
#include <vector>
#include "ChatMessage.h"

/// A conversation thread of WhatsApp messages.
struct ChatThread {
    // Unique thread identifier (DB or synthetic).
    std::string threadId;

    // Display name of the contact or group.
    std::string contactName;

    // WhatsApp JID (e.g. "12345@s.whatsapp.net").
    std::string jid;

    // True if this is a group chat.
    bool isGroup = false;

    // All messages in this thread.
    std::vector<ChatMessage> messages;

    // Fidelity scoring for preview (0–100).
    int fidelityScore = 100;

    // Color to badge this thread in UI: green | yellow | red.
    std::string badgeColor = "green";

    // Diagnostic note for missing data, shown in tooltip.
    std::string diagnosticNote;
};
