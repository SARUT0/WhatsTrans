#ifndef MEDIAPREVIEWER_H
#define MEDIAPREVIEWER_H

#include <QString>
#include <QPixmap>
#include <QCache>
#include <QReadWriteLock>
#include <QDateTime>
#include <QImage>
#include <QFuture>
#include <QtConcurrent>
#include <QtConcurrentRun>
#include <QUrl>
#include <optional>
#include "utils/Logger.h"

struct MediaPreview {
    QString    originalFilename;
    QString    type;
    bool       found = false;
    qint64     fileSize = 0;
    QDateTime  lastModified;
    QPixmap    thumbnail;
    QString    diagnosticNote;
};

class MediaPreviewer {
public:
    // Synchronous APIs
    static MediaPreview loadPreview(const QString& mediaPath, int maxSize);
    static QPixmap    loadThumbnail(const QString& mediaPath, int maxSize);

    // QUrl overloads for future remote/qrc support
    static MediaPreview loadPreview(const QUrl& mediaUrl, int maxSize) {
        return loadPreview(mediaUrl.toLocalFile(), maxSize);
    }
    static QPixmap loadThumbnail(const QUrl& mediaUrl, int maxSize) {
        return loadThumbnail(mediaUrl.toLocalFile(), maxSize);
    }

    // Asynchronous API
#include <QFuture>
#include <QtConcurrentRun>

static QFuture<MediaPreview> loadPreviewAsync(const QString& mediaPath, int maxSize) {
    // capture args and forward to the correct overload
    return QtConcurrent::run([=]() {
        return MediaPreviewer::loadPreview(mediaPath, maxSize);
    });
}


    // Clear all caches
    static void clearCaches();

private:
    // Core helpers
    static QString                cacheKey(const QString& path, int size);
    static std::optional<QImage>  readScaledImage(const QString& path, int maxSize, QString& diagOut);
    static void                   fillFileMeta(const QString& path, MediaPreview& out);
    static bool                   isStickerHeuristic(const QString& path);
    static QString                extOf(const QString& path);
    static QString                detectMediaType(const QString& mediaPath);
    static QString                classifyByExtension(const QString& extLower);

    // Thumbnail generation
    static QPixmap    fallbackThumbnail(const QString& type, int size);
    static QPixmap    makeLabeledSquare(int size,
                                        const QColor& bg,
                                        const QString& label,
                                        const QColor& fg);
    static QString    prettyLabelForType(const QString& type);

    // Sticker-specific preview
    static QPixmap    generateStickerPreview(const QString& path,
                                              int size,
                                              QString& diagOut);
    static bool       isAnimatedWebp(const QString& path);
    static bool       isTgsFile(const QString& ext);
    static QPixmap    renderFirstFrameFromAnimatedWebp(const QString& path, int size);
    static QPixmap    renderFirstFrameFromTgs(const QString& path, int size);

private:
    // Thread-safe, bounded caches
    static QCache<QString, QPixmap>      s_thumbnailCache;   // stores QPixmap*
    static QCache<QString, MediaPreview> s_previewCache;     // stores MediaPreview*
    static QReadWriteLock               s_cacheLock;

    // Static lookup tables
    static const QHash<QString, QString>              s_extTypeMap;
    static const QHash<QString, QString>              s_typeDefaultNotes;
    static const QHash<QString, QPair<QColor, QString>> s_typeStyles;
};

#endif // MEDIAPREVIEWER_H