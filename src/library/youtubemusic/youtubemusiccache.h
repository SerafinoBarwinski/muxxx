#pragma once

#include <QFileInfoList>
#include <QString>

#include "preferences/usersettings.h"

// Stores YouTube Music tracks that have been downloaded for playback as
// audio files on disk. Every track is stored as <videoId>.m4a, its cover
// (if downloaded) as <videoId>.jpg next to it.
class YoutubeMusicCache final {
  public:
    explicit YoutubeMusicCache(UserSettingsPointer pConfig);
    ~YoutubeMusicCache() = default;

    // Directory that holds the cached files. Created on demand.
    QString directory() const;

    // Path of the cached audio file of a video, empty if it is not cached.
    QString cachedFilePath(const QString& videoId) const;
    bool isCached(const QString& videoId) const;

    // Path of the audio file of a video, whether it exists or not.
    QString filePath(const QString& videoId) const;
    // Path of the file that receives the download before it is complete.
    QString partialFilePath(const QString& videoId) const;
    QString coverFilePath(const QString& videoId) const;

    // Sum of the sizes of all cached files in bytes.
    qint64 totalSize() const;

    // Deletes the files that have been downloaded first until the cache
    // fits into the configured size limit.
    void enforceLimit();

    // Deletes all cached files.
    void clear();

  private:
    QList<QFileInfo> cachedFiles(const QStringList& nameFilters) const;

    const UserSettingsPointer m_pConfig;
};
