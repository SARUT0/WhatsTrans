#include "utils/Logger.h"
#include <iostream>
#include <chrono>
#include <ctime>

Logger::Logger(const std::string& logFilePath) : filePath(logFilePath) {
    logFile.open(filePath, std::ios::trunc);
    logEntries = nlohmann::json::array();
}

Logger::~Logger() {
    if (logFile.is_open()) {
        logFile.close();
    }
}

void Logger::setVerbosity(Verbosity level) {
    verbosity = level;
}

void Logger::log(const std::string& message) {
    std::lock_guard<std::mutex> lock(logMutex);
    std::string time = timestamp();

    if (verbosity != Verbosity::Quiet) {
        std::cout << "[" << time << "] " << message << std::endl;
    }

    logEntries.push_back({
        {"timestamp", time},
        {"type", "info"},
        {"message", message}
    });

    if (logFile.is_open()) {
        logFile.seekp(0);
        logFile << logEntries.dump(2);
    }
}

void Logger::logError(const std::string& error) {
    std::lock_guard<std::mutex> lock(logMutex);
    std::string time = timestamp();

    if (verbosity != Verbosity::Quiet) {
        std::cerr << "[" << time << "] [ERROR] " << error << std::endl;
    }

    logEntries.push_back({
        {"timestamp", time},
        {"type", "error"},
        {"message", error}
    });

    if (logFile.is_open()) {
        logFile.seekp(0);
        logFile << logEntries.dump(2);
    }
}

void Logger::logFidelityScore(const std::string& threadId,
                              double score,
                              const std::string& badgeColor,
                              const std::string& diagnosticNote) {
    std::lock_guard<std::mutex> lock(logMutex);
    std::string time = timestamp();

    if (verbosity == Verbosity::Verbose) {
        std::cout << "[" << time << "] Fidelity Score → "
                  << threadId << " | " << score << " | " << badgeColor
                  << " | " << diagnosticNote << std::endl;
    }

    logEntries.push_back({
        {"timestamp", time},
        {"type", "fidelity"},
        {"threadId", threadId},
        {"score", score},
        {"badgeColor", badgeColor},
        {"note", diagnosticNote}
    });

    if (logFile.is_open()) {
        logFile.seekp(0);
        logFile << logEntries.dump(2);
    }
}

void Logger::logSkippedMedia(const std::string& relPath) {
    std::lock_guard<std::mutex> lock(logMutex);
    std::string time = timestamp();

    if (verbosity == Verbosity::Verbose) {
        std::cout << "[" << time << "] ⏭ Skipped media: " << relPath << std::endl;
    }

    logEntries.push_back({
        {"timestamp", time},
        {"type", "skipped"},
        {"path", relPath}
    });

    if (logFile.is_open()) {
        logFile.seekp(0);
        logFile << logEntries.dump(2);
    }
}

void Logger::logUnmatchedFile(const std::string& relPath, const std::string& reason) {
    std::lock_guard<std::mutex> lock(logMutex);
    std::string time = timestamp();

    if (verbosity != Verbosity::Quiet) {
        std::cerr << "[" << time << "] ❌ Unmatched file: " << relPath
                  << " | Reason: " << reason << std::endl;
    }

    logEntries.push_back({
        {"timestamp", time},
        {"type", "unmatched"},
        {"path", relPath},
        {"reason", reason}
    });

    if (logFile.is_open()) {
        logFile.seekp(0);
        logFile << logEntries.dump(2);
    }
}

void Logger::clear() {
    std::lock_guard<std::mutex> lock(logMutex);
    logEntries.clear();
    logFile.close();
    logFile.open(filePath, std::ios::trunc);
}

std::string Logger::timestamp() {
    auto now = std::chrono::system_clock::now();
    std::time_t timeNow = std::chrono::system_clock::to_time_t(now);
    char buffer[20];
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%d %H:%M:%S", std::localtime(&timeNow));
    return std::string(buffer);
}

//Global logger instance 
Logger logger;