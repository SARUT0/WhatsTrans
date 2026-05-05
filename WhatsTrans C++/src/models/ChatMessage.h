#pragma once

#include <string>

/// Represents a single WhatsApp message, real or synthetic.
struct ChatMessage {
    // Unique ID for deduplication (DB row or synthetic).
    std::string messageId;

    // Who sent it (display name or JID fallback).
    std::string sender;

    // Text content (empty for pure-media).
    std::string content;

    // Unix timestamp as string (seconds since 1970).
    std::string timestamp;

    // (Optional) server-side timestamp if available.
    std::string serverTimestamp;

    // If this message is from the local user.
    bool isFromMe = false;

    // Type of media: image | video | audio | sticker | document | unknown.
    std::string mediaType;

    // Path relative under WhatsApp/Media (or absolute after mapping).
    std::string mediaPath;

    // Original filename (before any hashing/renaming).
    std::string sourceFileName;

    // Optional preview thumbnail path.
    std::string thumbnailPath;

    // True if this media is an APK attachment.
    bool isApkAttachment = false;

    // Extracted first emoji in content (if any).
    std::string emoji;

    // Extracted first reaction in content (if any).
    std::string reaction;

    // System note for UI (e.g. "APK not downloadable on iOS").
    std::string systemNote;

    // Diagnostic note set during restore/preview (e.g. missing media warnings).
    std::string diagnosticNote;

    // --- New fields for fidelity & preview
    // Path under MediaDomain for restored media.
    std::string relativeMediaPath;

    // A score [0.0–1.0] reflecting how many assets matched successfully.
    double fidelityScore = 0.0;

    // Color code for badge display in preview UI.
    std::string badgeColor;

    // Marks if this message is a synthesized system note.
    bool isSystemNote = false;
};
