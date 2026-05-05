#ifndef CHATEXPORTER_H
#define CHATEXPORTER_H

#include <QObject>
#include <QString>
#include <vector>
#include <functional>

#include "models/ChatThread.h"
#include "utils/JsonUtils.h"
#include "utils/Logger.h"
#include "utils/FileUtils.h"
#include "nlohmann/json.hpp"
#include "common/CommonTypes.h"

class ChatExporter : public QObject {
    Q_OBJECT

public:
    explicit ChatExporter(QObject* parent = nullptr);

    // Reflectively invoked by TransferOrchestrator
    Q_INVOKABLE bool exportJson(const std::vector<ChatThread>& chats,
                                const QString& outputDir);

    Q_INVOKABLE bool exportJson(const std::vector<ChatThread>& chats,
                                const QString& outputDir,
                                SimpleProgressFn progress,
                                LogFn log);
};

#endif // CHATEXPORTER_H
