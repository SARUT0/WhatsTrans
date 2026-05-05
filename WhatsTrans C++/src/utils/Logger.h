#ifndef LOGGER_H
#define LOGGER_H

#include <string>
#include <fstream>
#include <mutex>
#include <vector>
#include <nlohmann/json.hpp>

class Logger {
public:
    enum class Verbosity { Quiet, Normal, Verbose };

    explicit Logger(const std::string& logFilePath = "transfer_log.json");
    ~Logger();

    void log(const std::string& message);
    void logError(const std::string& error);
    void clear();

    // 🔹 New fidelity + media diagnostics
    void logFidelityScore(const std::string& threadId,
                          double score,
                          const std::string& badgeColor,
                          const std::string& diagnosticNote);

    void logSkippedMedia(const std::string& relPath);
    void logUnmatchedFile(const std::string& relPath, const std::string& reason);

    // 🔹 Verbosity control
    void setVerbosity(Verbosity level);

private:
    std::ofstream logFile;
    std::mutex logMutex;
    std::string filePath;
    nlohmann::json logEntries;
    Verbosity verbosity = Verbosity::Normal;

    std::string timestamp();
};
extern Logger logger;

#endif // LOGGER_H