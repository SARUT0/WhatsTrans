#include "gui/MediaPreviewer.h"
#include <QImageReader>
#include <QFileInfo>
#include <QPainter>
#include <QPainterPath>
#include <QMovie>
#include <QDebug>
#ifdef QT_LOTTIE
#include <QtLottieAnimation>
#endif

// Initialize caches with a max capacity of 100 entries each
QCache<QString, QPixmap>      MediaPreviewer::s_thumbnailCache(100);
QCache<QString, MediaPreview> MediaPreviewer::s_previewCache(100);
QReadWriteLock               MediaPreviewer::s_cacheLock;

// Extension → media type
const QHash<QString, QString> MediaPreviewer::s_extTypeMap = []() {
    QHash<QString, QString> m;
    // images
    for (auto ext : { "jpg","jpeg","png","webp","bmp","gif","tif","tiff" })
        m.insert(ext, "image");
    // video
    for (auto ext : { "mp4","mov","avi","mkv","3gp","webm","m4v","wmv" })
        m.insert(ext, "video");
    // audio
    for (auto ext : { "ogg","mp3","m4a","aac","wav","flac" })
        m.insert(ext, "audio");
    // docs & office
    m.insert("pdf", "document");
    for (auto ext : { "doc","docx","ppt","pptx","xls","xlsx" })
        m.insert(ext, "office");
    // text
    for (auto ext : { "txt","md","csv","log" })
        m.insert(ext, "text");
    // archives
    for (auto ext : { "zip","rar","7z","tar","gz","bz2" })
        m.insert(ext, "archive");
    // apk
    m.insert("apk", "apk");
    // sticker
    m.insert("tgs",   "sticker");
    m.insert("webp",  "sticker");
    return m;
}();

// Type → default diagnostic note
const QHash<QString, QString> MediaPreviewer::s_typeDefaultNotes = []() {
    QHash<QString, QString> m;
    m.insert("apk",   "APK is not installable on iOS. Consider IPA.");
    m.insert("video", "Video preview not generated; using type badge.");
    m.insert("audio", "Audio preview not generated; using type badge.");
    return m;
}();

// Type → (background color, label)
const QHash<QString, QPair<QColor, QString>> MediaPreviewer::s_typeStyles = []() {
    QHash<QString, QPair<QColor, QString>> m;
    m.insert("image",    qMakePair(QColor("#c5e1a5"), QString("IMG")));
    m.insert("video",    qMakePair(QColor("#ffcc80"), QString("VID")));
    m.insert("audio",    qMakePair(QColor("#b3e5fc"), QString("AUD")));
    m.insert("document", qMakePair(QColor("#c5cae9"), QString("PDF")));
    m.insert("office",   qMakePair(QColor("#d1c4e9"), QString("DOC")));
    m.insert("text",     qMakePair(QColor("#eeeeee"), QString("TXT")));
    m.insert("apk",      qMakePair(QColor("#ffccbc"), QString("APK")));
    m.insert("archive",  qMakePair(QColor("#ffe0b2"), QString("ZIP")));
    m.insert("sticker",  qMakePair(QColor("#f8bbd0"), QString("STK")));
    m.insert("unknown",  qMakePair(QColor("#e0e0e0"), QString("FILE")));
    return m;
}();

// Public API
MediaPreview MediaPreviewer::loadPreview(const QString& mediaPath, int maxSize) {
    const QString key = cacheKey(mediaPath, maxSize);

    // 1) Try read-lock cache
    {
        QReadLocker locker(&s_cacheLock);
        if (auto *cached = s_previewCache.object(key)) {
            return *cached;
        }
    }

    // 2) Miss → compute it
    MediaPreview out;
    out.originalFilename = QFileInfo(mediaPath).fileName();
    out.type             = detectMediaType(mediaPath);
    out.found            = QFileInfo(mediaPath).exists();
    fillFileMeta(mediaPath, out);

    QString diag;
    auto maybeImg = readScaledImage(mediaPath, maxSize, diag);
    if (maybeImg.has_value()) {
        out.thumbnail = QPixmap::fromImage(*maybeImg);
        if (!out.found) {
            out.diagnosticNote = "File missing, displayed cached/invalid thumbnail.";
            qWarning().noquote() << out.diagnosticNote;
        }
    } else {
        if (!diag.isEmpty()) {
            out.diagnosticNote = diag;
            qWarning().noquote() << diag;
        }
        // Type-specific default note
        if (s_typeDefaultNotes.contains(out.type)) {
            if (!out.diagnosticNote.isEmpty()) out.diagnosticNote += " ";
            out.diagnosticNote += s_typeDefaultNotes.value(out.type);
        }

        // Sticker branch
        if (out.type == "sticker") {
            out.thumbnail      = generateStickerPreview(mediaPath, maxSize, out.diagnosticNote);
        } else {
            out.thumbnail = fallbackThumbnail(out.type, maxSize);
        }
    }

    // 3) Write-lock caches
    {
        QWriteLocker locker(&s_cacheLock);
        s_previewCache.insert(key, new MediaPreview(out));
        s_thumbnailCache.insert(key, new QPixmap(out.thumbnail));
    }
    return out;
}

QPixmap MediaPreviewer::loadThumbnail(const QString& mediaPath, int maxSize) {
    const QString key = cacheKey(mediaPath, maxSize);
    {
        QReadLocker locker(&s_cacheLock);
        if (auto *cached = s_thumbnailCache.object(key)) {
            return *cached;
        }
    }
    // fallback to full preview
    return loadPreview(mediaPath, maxSize).thumbnail;
}

void MediaPreviewer::clearCaches() {
    QWriteLocker locker(&s_cacheLock);
    s_previewCache.clear();
    s_thumbnailCache.clear();
}

// Helpers
QString MediaPreviewer::cacheKey(const QString& path, int size) {
    return path + "|" + QString::number(size);
}

std::optional<QImage> MediaPreviewer::readScaledImage(const QString& path,
                                                      int maxSize,
                                                      QString& diagOut)
{
    QFileInfo info(path);
    if (!info.exists()) {
        diagOut = "File does not exist.";
        qWarning().noquote() << diagOut;
        return std::nullopt;
    }
    QString ext = extOf(path).toLower();
    static const QSet<QString> imageExts = { "jpg","jpeg","png","webp","bmp","gif","tif","tiff" };
    if (!imageExts.contains(ext)) {
        return std::nullopt;
    }

    QImageReader reader(path);
    reader.setAutoTransform(true);
    QSize s = reader.size();
    if (s.isValid() && (s.width() > maxSize || s.height() > maxSize)) {
        double scale = std::min(double(maxSize)/s.width(), double(maxSize)/s.height());
        reader.setScaledSize(QSize(int(s.width()*scale), int(s.height()*scale)));
    }

    QImage img = reader.read();
    if (img.isNull()) {
        diagOut = QString("Failed to decode image (%1).").arg(reader.errorString());
        qWarning().noquote() << diagOut;
        return std::nullopt;
    }
    return img;
}

void MediaPreviewer::fillFileMeta(const QString& path, MediaPreview& out) {
    QFileInfo fi(path);
    out.found        = fi.exists();
    out.fileSize     = out.found ? fi.size() : 0;
    out.lastModified = out.found ? fi.lastModified() : QDateTime{};
}

bool MediaPreviewer::isStickerHeuristic(const QString& path) {
    return path.toLower().contains("sticker");
}

QString MediaPreviewer::extOf(const QString& path) {
    return QFileInfo(path).suffix();
}

QString MediaPreviewer::detectMediaType(const QString& mediaPath) {
    if (isStickerHeuristic(mediaPath)) return "sticker";
    QString ext = extOf(mediaPath).toLower();
    if (ext.isEmpty()) return "unknown";
    return classifyByExtension(ext);
}

QString MediaPreviewer::classifyByExtension(const QString& extLower) {
    return s_extTypeMap.value(extLower, "unknown");
}

QPixmap MediaPreviewer::fallbackThumbnail(const QString& type, int size) {
    auto pair = s_typeStyles.value(type, s_typeStyles.value("unknown"));
    return makeLabeledSquare(size, pair.first, pair.second, Qt::black);
}

QPixmap MediaPreviewer::makeLabeledSquare(int size,
                                          const QColor& bg,
                                          const QString& label,
                                          const QColor& fg)
{
    QPixmap pix(size, size);
    pix.fill(bg);
    QPainter p(&pix);
    p.setRenderHint(QPainter::Antialiasing, true);

    QRect r(2, 2, size-4, size-4);
    QPainterPath path;
    path.addRoundedRect(r, 10, 10);
    p.fillPath(path, bg.darker(100));

    QFont font("Segoe UI", std::max(10, size/6), QFont::DemiBold);
    p.setFont(font);
    p.setPen(fg);
    p.drawText(r, Qt::AlignCenter, label);
    p.end();

    return pix;
}

// Sticker preview encapsulation
QPixmap MediaPreviewer::generateStickerPreview(const QString& path,
                                               int size,
                                               QString& diagOut)
{
    QString ext = extOf(path).toLower();
    if (isTgsFile(ext)) {
#ifdef QT_LOTTIE
        diagOut = "Animated sticker (TGS)";
        return renderFirstFrameFromTgs(path, size);
#else
        diagOut = "TGS format requires QT_LOTTIE";
        qWarning().noquote() << diagOut;
        return fallbackThumbnail("sticker", size);
#endif
    }
    if (isAnimatedWebp(path)) {
        diagOut = "Animated sticker (WEBP)";
        return renderFirstFrameFromAnimatedWebp(path, size);
    }
    // static fallback
    return fallbackThumbnail("sticker", size);
}

bool MediaPreviewer::isAnimatedWebp(const QString& path) {
    QMovie movie(path);
    return movie.isValid() && movie.frameCount() > 1;
}

bool MediaPreviewer::isTgsFile(const QString& ext) {
    return ext == "tgs";
}

QPixmap MediaPreviewer::renderFirstFrameFromAnimatedWebp(const QString& path, int size) {
    QMovie movie(path);
    if (movie.isValid()) {
        movie.jumpToFrame(0);
        QImage img = movie.currentImage()
                         .scaled(size, size,
                                 Qt::KeepAspectRatio,
                                 Qt::SmoothTransformation);
        return QPixmap::fromImage(img);
    }
    return fallbackThumbnail("sticker", size);
}

QPixmap MediaPreviewer::renderFirstFrameFromTgs(const QString& path, int size) {
#ifdef QT_LOTTIE
    QQuickLottieAnimation anim;
    anim.setSource(QUrl::fromLocalFile(path));
    anim.setSize(QSize(size, size));
    anim.setCurrentFrame(0);
    QImage img(size, size, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    anim.render(&p);
    p.end();
    return QPixmap::fromImage(img);
#else
    return fallbackThumbnail("sticker", size);
#endif
}