#pragma once

#include <QList>
#include <QString>
#include <QUrl>

// A single track as listed by YouTube Music.
struct YoutubeMusicTrack {
    QString videoId;
    QString title;
    QString artist;
    QString album;
    QString year;
    QString thumbnailUrl;
    // Duration in seconds, 0 if YouTube Music did not provide it.
    double durationSeconds = 0.0;

    bool isValid() const {
        return !videoId.isEmpty();
    }

    QUrl watchUrl() const {
        return QUrl(QStringLiteral("https://music.youtube.com/watch?v=") + videoId);
    }
};

typedef QList<YoutubeMusicTrack> YoutubeMusicTrackList;

// A playlist or album of the user's YouTube Music library.
struct YoutubeMusicPlaylistEntry {
    // browseId used to load the tracks, e.g. "VLPL..." or "MPREb...".
    QString browseId;
    QString title;
    // Secondary text, e.g. "Playlist" or "Artist - 2020".
    QString subtitle;
};

typedef QList<YoutubeMusicPlaylistEntry> YoutubeMusicPlaylistList;

// Result of looking for a downloadable audio stream in a player response.
struct YoutubeMusicStream {
    // Direct https URL of the stream, empty if none was found.
    QString url;
    int itag = 0;
    qint64 contentLength = 0;
    // Duration of the video in seconds, 0 if unknown.
    double durationSeconds = 0.0;
    // playabilityStatus of the response, e.g. "OK", "UNPLAYABLE" or
    // "LOGIN_REQUIRED".
    QString playabilityStatus;
    // Reason given by YouTube if the video is not playable.
    QString playabilityReason;

    bool hasUrl() const {
        return !url.isEmpty();
    }
};
