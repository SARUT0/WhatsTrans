#pragma once

#include <QObject>
#include <QString>
#include <QStringList>
#include <functional>
#include <string>
#include "common/CommonTypes.h"

using LogFn = std::function<void(QString)>;

class MinimalTarExtractor : public QObject {
    Q_OBJECT

public:
    explicit MinimalTarExtractor(QObject* parent = nullptr);

    Q_INVOKABLE void setTargetDir(const QString& targetDir);

    // Original method
    Q_INVOKABLE bool extract(const QString& tarPath);

    // Overload with skipVideos and progress callback
    Q_INVOKABLE bool extract(const QString& tarPath,
                             bool skipVideos,
                             SimpleProgressFn progress,
                             LogFn log);

    // Multi-file overload
    Q_INVOKABLE bool extract(const QString& tarPath,
                             const QStringList& entryNames,
                             bool skipVideos,
                             SimpleProgressFn progress,
                             LogFn log);

    bool extractSingle(const std::string& tarPath,
                       const std::string& entryName,
                       const std::string& outputPath,
                       TarProgressFn progress = nullptr);

private:
    std::string _targetDir;
};