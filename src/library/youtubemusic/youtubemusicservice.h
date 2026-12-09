#pragma once

#include <QFile>
#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QStringList>
#include <memory>

#include "library/youtubemusic/youtubemusiccache.h"
#include "library/youtubemusic/youtubemusicclient.h"
#include "library/youtubemusic/youtubemusictrack.h"
#include "preferences/usersettings.h"
#include "track/track_decl.h"

class QNetworkReply;
class QProgressDialog;
class TrackCollectionManager;

// Provides access to YouTube Music: sign in, browse the library, search
// and download tracks into the cache for playback.
//
// All functions must be called from the thread of this object. Requests are
// answered asynchronously by signals.
class YoutubeMusicService : public QObject {
    Q_OBJECT

  public:
    explicit YoutubeMusicService(
            UserSettingsPointer pConfig,
            TrackCollectionManager* pTrackCollectionManager,
            QObject* parent);
    ~YoutubeMusicService() override;

    // True if cookies of a signed in session are stored. Whether YouTube
    // still accepts them is only known after the next request.
    bool isLoggedIn() const;
    QString accountName() const;

    // Checks the cookies of a signed in browser session and stores them if
    // YouTube accepts them. Results in loginSucceeded() or loginFailed().
    void login(const QHash<QString, QString>& cookies);
    // Forgets the stored cookies, results in loggedOut().
    void logout();

    // Playlists and albums of the user's library, answered by
    // playlistsLoaded() and albumsLoaded().
    void requestPlaylists();
    void requestAlbums();
    // Tracks of a playlist (browseId "VL<id>" or "LM") or an album
    // (browseId starting with "MPRE"), answered by playlistLoaded() or
    // requestFailed().
    void requestPlaylist(const QString& browseId);
    // Answered by searchFinished() or requestFailed().
    void search(const QString& query);

    // Downloads a track into the cache unless it is cached already. Answered
    // by trackCached() or trackDownloadFailed(). Downloads are processed one
    // after the other.
    void requestTrack(const QString& videoId, const QString& title);
    void cancelDownloads();

    bool isCached(const QString& videoId) const;
    // Returns the library track of the cached audio file with the metadata
    // of the given YouTube Music track. Returns null if the track is not
    // cached.
    TrackPointer trackForCachedVideo(const YoutubeMusicTrack& youTubeMusicTrack);

    // Deletes all downloaded files from the cache.
    void clearCache();
    // Size of the cache in bytes.
    qint64 cacheSize() const;
    QString cacheDirectory() const;

  signals:
    void loginSucceeded(const QString& accountName);
    void loginFailed(const QString& reason);
    void loggedOut();
    // YouTube did not accept the stored cookies anymore.
    void authenticationLost();
    void playlistsLoaded(const YoutubeMusicPlaylistList& playlists);
    void albumsLoaded(const YoutubeMusicPlaylistList& albums);
    void playlistLoaded(
            const QString& browseId,
            const QString& title,
            const YoutubeMusicTrackList& tracks);
    void searchFinished(const QString& query, const YoutubeMusicTrackList& tracks);
    // A library or search request could not be completed.
    void requestFailed(const QString& reason);
    void trackCached(const QString& videoId);
    void trackDownloadFailed(const QString& videoId, const QString& reason);

  private:
    struct DownloadJob;

    int nextGeneration(const QString& requestKind);
    void requestLibraryGrid(const QString& browseId, bool playlists);
    void loadPlaylistContinuation(
            const QString& browseId,
            const QString& title,
            int generation,
            const QString& continuationToken,
            YoutubeMusicTrackList tracks,
            int pagesLoaded);
    void failRequest(const YoutubeMusicClient::Response& response, const QString& message);
    void forgetCookies();

    void startNextDownload();
    void resolveStream();
    // Prints what kind of streaming data YouTube returned, for diagnosis.
    void logPlayerDiagnostic(
            const QString& videoId,
            int clientIndex,
            const QJsonObject& response);
    void startMediaDownload(const QString& url);
    void fetchNextChunk();
    void onChunkDownloadFinished();
    void onMediaDownloadFinished();
    void completeDownload();
    void handleDownloadFailure(
            int error,
            int statusCode,
            const QString& errorString);
    void updateDownloadProgress(qint64 received, qint64 total);
    void fetchCover();
    void finishDownload(bool success, const QString& reason);
    void updateProgressDialog();

    const UserSettingsPointer m_pConfig;
    TrackCollectionManager* const m_pTrackCollectionManager;
    YoutubeMusicCache m_cache;
    YoutubeMusicClient m_client;
    QString m_accountName;

    // Number of requests that have been started per request kind. Replies
    // of requests that have been superseded are ignored.
    QHash<QString, int> m_generations;

    QStringList m_downloadQueue;
    QHash<QString, QString> m_downloadTitles;
    std::unique_ptr<DownloadJob> m_pDownloadJob;
    QFile m_downloadFile;
    QPointer<QNetworkReply> m_pCoverReply;
    QProgressDialog* m_pProgressDialog = nullptr;
};
