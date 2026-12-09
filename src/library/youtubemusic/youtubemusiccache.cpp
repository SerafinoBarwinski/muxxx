#include "library/youtubemusic/youtubemusiccache.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QRegularExpression>
#include <algorithm>

#include "util/logger.h"

namespace {

const muxxx::Logger kLogger("YoutubeMusicCache");

const QString kConfigGroup = QStringLiteral("[YouTubeMusic]");
const QString kCacheSizeKey = QStringLiteral("cache_size_mb");
constexpr int kDefaultCacheSizeMb = 2048;

const QString kCacheDirectoryName = QStringLiteral("youtubemusic-cache");
const QString kAudioSuffix = QStringLiteral("m4a");
const QString kCoverSuffix = QStringLiteral("jpg");
const QString kPartialSuffix = QStringLiteral("part");

const QRegularExpression kVideoIdRegex(QStringLiteral("^[A-Za-z0-9_-]{11}$"));

} // namespace

YoutubeMusicCache::YoutubeMusicCache(UserSettingsPointer pConfig)
        : m_pConfig(std::move(pConfig)) {
}

QString YoutubeMusicCache::directory() const {
    QDir dir(m_pConfig->getSettingsPath());
    if (!dir.exists(kCacheDirectoryName) && !dir.mkpath(kCacheDirectoryName)) {
        kLogger.warning()
                << "Failed to create the YouTube Music cache directory"
                << dir.filePath(kCacheDirectoryName);
    }
    return dir.filePath(kCacheDirectoryName);
}

QString YoutubeMusicCache::filePath(const QString& videoId) const {
    if (!kVideoIdRegex.match(videoId).hasMatch()) {
        return QString();
    }
    return QDir(directory()).filePath(videoId + QLatin1Char('.') + kAudioSuffix);
}

QString YoutubeMusicCache::partialFilePath(const QString& videoId) const {
    if (!kVideoIdRegex.match(videoId).hasMatch()) {
        return QString();
    }
    return QDir(directory()).filePath(videoId + QLatin1Char('.') + kPartialSuffix);
}

QString YoutubeMusicCache::coverFilePath(const QString& videoId) const {
    if (!kVideoIdRegex.match(videoId).hasMatch()) {
        return QString();
    }
    return QDir(directory()).filePath(videoId + QLatin1Char('.') + kCoverSuffix);
}

QString YoutubeMusicCache::cachedFilePath(const QString& videoId) const {
    const QString path = filePath(videoId);
    if (path.isEmpty()) {
        return QString();
    }
    const QFileInfo fileInfo(path);
    if (!fileInfo.isFile() || fileInfo.size() <= 0) {
        return QString();
    }
    return path;
}

bool YoutubeMusicCache::isCached(const QString& videoId) const {
    return !cachedFilePath(videoId).isEmpty();
}

QFileInfoList YoutubeMusicCache::cachedFiles(const QStringList& nameFilters) const {
    const QDir dir(directory());
    if (!dir.exists()) {
        return QFileInfoList();
    }
    return dir.entryInfoList(nameFilters, QDir::Files, QDir::Name);
}

qint64 YoutubeMusicCache::totalSize() const {
    qint64 size = 0;
    const QFileInfoList files =
            cachedFiles({QStringLiteral("*.") + kAudioSuffix,
                    QStringLiteral("*.") + kCoverSuffix});
    for (const QFileInfo& fileInfo : files) {
        size += fileInfo.size();
    }
    return size;
}

void YoutubeMusicCache::enforceLimit() {
    const qint64 limitBytes =
            static_cast<qint64>(m_pConfig->getValue(
                    ConfigKey(kConfigGroup, kCacheSizeKey), kDefaultCacheSizeMb)) *
            1024 * 1024;
    qint64 size = totalSize();
    // Delete the files that have been downloaded first while the cache
    // exceeds its size limit.
    QFileInfoList files = cachedFiles({QStringLiteral("*.") + kAudioSuffix});
    std::sort(files.begin(),
            files.end(),
            [](const QFileInfo& left, const QFileInfo& right) {
                return left.lastModified() < right.lastModified();
            });
    for (int i = 0; i < files.size() && size > limitBytes; ++i) {
        const QFileInfo fileInfo = files.at(i);
        const QString videoId = fileInfo.completeBaseName();
        const QString coverPath = coverFilePath(videoId);
        QFile coverFile(coverPath);
        if (coverFile.exists()) {
            size -= coverFile.size();
            coverFile.remove();
        }
        size -= fileInfo.size();
        QFile audioFile(fileInfo.absoluteFilePath());
        if (!audioFile.remove()) {
            kLogger.warning()
                    << "Failed to delete cached YouTube Music track"
                    << fileInfo.absoluteFilePath();
        }
    }
}

void YoutubeMusicCache::clear() {
    const QFileInfoList files =
            cachedFiles({QStringLiteral("*.") + kAudioSuffix,
                    QStringLiteral("*.") + kCoverSuffix,
                    QStringLiteral("*.") + kPartialSuffix});
    for (const QFileInfo& fileInfo : files) {
        QFile(fileInfo.absoluteFilePath()).remove();
    }
}
