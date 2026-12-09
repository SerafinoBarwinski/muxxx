#include "library/youtubemusic/youtubemusicservice.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProgressDialog>
#include <limits>

#include "library/coverart.h"
#include "library/trackcollectionmanager.h"
#include "library/youtubemusic/youtubemusicparser.h"
#include "moc_youtubemusicservice.cpp"
#include "track/track.h"
#include "track/trackref.h"
#include "util/duration.h"
#include "util/logger.h"

namespace {

const muxxx::Logger kLogger("YoutubeMusicService");

const QString kConfigGroup = QStringLiteral("[YouTubeMusic]");
const QString kCookiesKey = QStringLiteral("cookies");
const QString kAccountNameKey = QStringLiteral("account_name");

// Audio only streams that YouTube provides to every account, best quality
// first. Streams that are reserved for Premium subscriptions are not listed
// and are therefore never requested or used.
const QList<int> kPreferredItags = {140 /* AAC 128 kbit/s, M4A */,
        139 /* AAC 48 kbit/s, M4A */};

// Clients that are tried in this order to get a direct stream URL. The
// first one that provides a usable URL wins.
const QList<YoutubeMusicClient::Client> kPlayerClients = {
        YoutubeMusicClient::Client::IosProducer,
        YoutubeMusicClient::Client::VisionOS,
        YoutubeMusicClient::Client::TvDowngraded,
        YoutubeMusicClient::Client::Tv,
        YoutubeMusicClient::Client::WebMusic};

constexpr int kMaxPlaylistPages = 10;
// YouTube throttles downloads without Range requests; read in chunks.
constexpr qint64 kDownloadChunkBytes = 512 * 1024;

const QString kLikedMusicBrowseId = QStringLiteral("LM");
const QString kPlaylistsBrowseId = QStringLiteral("FEmusic_liked_playlists");
const QString kAlbumsBrowseId = QStringLiteral("FEmusic_liked_albums");

const QString kPlaylistRequest = QStringLiteral("playlist");
const QString kSearchRequest = QStringLiteral("search");
const QString kPlaylistsRequest = QStringLiteral("playlists");
const QString kAlbumsRequest = QStringLiteral("albums");

QString describeStreamError(const YoutubeMusicStream& stream) {
    if (stream.playabilityStatus != QStringLiteral("OK")) {
        if (!stream.playabilityReason.isEmpty()) {
            return stream.playabilityReason;
        }
        return stream.playabilityStatus;
    }
    return YoutubeMusicService::tr(
            "YouTube did not provide a direct stream URL for this track.");
}

} // namespace

struct YoutubeMusicService::DownloadJob {
    QString videoId;
    QString title;
    // Index of the client that is used for the current attempt.
    int clientIndex = 0;
    QPointer<QNetworkReply> reply;
    // Size of the stream as announced by YouTube, 0 if unknown.
    qint64 expectedBytes = 0;
    // The URL of the stream that is being downloaded.
    QString streamUrl;
    // Number of bytes that have been written to the cache file.
    qint64 offset = 0;
};

YoutubeMusicService::YoutubeMusicService(
        UserSettingsPointer pConfig,
        TrackCollectionManager* pTrackCollectionManager,
        QObject* parent)
        : QObject(parent),
          m_pConfig(std::move(pConfig)),
          m_pTrackCollectionManager(pTrackCollectionManager),
          m_cache(m_pConfig),
          m_client(this) {
    m_client.setCookies(YoutubeMusicParser::parseCookieHeader(
            m_pConfig->getValueString(ConfigKey(kConfigGroup, kCookiesKey))));
    m_accountName =
            m_pConfig->getValueString(ConfigKey(kConfigGroup, kAccountNameKey));
    kLogger.info() << "Loading stored session;" << m_client.cookies().size()
                   << "cookies; logged in:" << isLoggedIn()
                   << "; settings file:" << m_pConfig->getSettingsPath();
}

YoutubeMusicService::~YoutubeMusicService() {
    cancelDownloads();
    delete m_pProgressDialog;
}

bool YoutubeMusicService::isLoggedIn() const {
    return YoutubeMusicParser::hasLoginCookies(m_client.cookies());
}

QString YoutubeMusicService::accountName() const {
    return m_accountName;
}

int YoutubeMusicService::nextGeneration(const QString& requestKind) {
    const int generation = m_generations.value(requestKind, 0) + 1;
    m_generations.insert(requestKind, generation);
    return generation;
}

void YoutubeMusicService::forgetCookies() {
    m_client.setCookies(QHash<QString, QString>());
    m_accountName.clear();
    m_pConfig->remove(ConfigKey(kConfigGroup, kCookiesKey));
    m_pConfig->remove(ConfigKey(kConfigGroup, kAccountNameKey));
    m_pConfig->save();
}

void YoutubeMusicService::login(const QHash<QString, QString>& cookies) {
    if (!YoutubeMusicParser::hasLoginCookies(cookies)) {
        emit loginFailed(tr(
                "The cookies are incomplete. Sign in to YouTube in your "
                "browser and copy the cookies of a request to music.youtube.com "
                "again."));
        return;
    }
    const QHash<QString, QString> previousCookies = m_client.cookies();
    m_client.setCookies(cookies);
    QJsonObject body;
    m_client.post(YoutubeMusicClient::Client::WebMusic,
            QStringLiteral("account/account_menu"),
            body,
            [this, cookies, previousCookies](
                    const YoutubeMusicClient::Response& response) {
                const QString accountName =
                        YoutubeMusicParser::parseAccountName(response.json);
                if (response.isSuccess() && !accountName.isEmpty()) {
                    m_accountName = accountName;
                    const QString serializedCookies =
                            YoutubeMusicParser::cookieRequestHeader(cookies);
                    m_pConfig->setValue(ConfigKey(kConfigGroup, kCookiesKey),
                            serializedCookies);
                    m_pConfig->setValue(
                            ConfigKey(kConfigGroup, kAccountNameKey), accountName);
                    const bool saved = m_pConfig->save();
                    kLogger.info()
                            << "Login OK; storing" << cookies.size()
                            << "cookies; account:" << accountName;
                    kLogger.info() << "Cookie header length:" << serializedCookies.size();
                    kLogger.info() << "SAPISID present:"
                                   << cookies.contains(QStringLiteral("SAPISID"))
                                   << "__Secure-3PAPISID present:"
                                   << cookies.contains(QStringLiteral("__Secure-3PAPISID"))
                                   << "LOGIN_INFO present:"
                                   << cookies.contains(QStringLiteral("LOGIN_INFO"));
                    kLogger.info() << "Settings file:" << m_pConfig->getSettingsPath();
                    if (!saved) {
                        kLogger.warning() << "Could not save settings";
                    }
                    kLogger.info() << "Re-read check: logged in after save ="
                                   << isLoggedIn();
                    emit loginSucceeded(accountName);
                } else {
                    m_client.setCookies(previousCookies);
                    QString reason;
                    if (response.isSuccess()) {
                        reason = tr("The cookies do not belong to a signed in session.");
                    } else {
                        reason = tr("YouTube did not accept the cookies.") +
                                QLatin1Char(' ') + response.errorMessage;
                    }
                    emit loginFailed(reason);
                }
            });
}

void YoutubeMusicService::logout() {
    forgetCookies();
    emit loggedOut();
}

void YoutubeMusicService::failRequest(
        const YoutubeMusicClient::Response& response,
        const QString& message) {
    if (isLoggedIn() &&
            (response.statusCode == 401 ||
                    response.errorStatus ==
                            QStringLiteral("UNAUTHENTICATED"))) {
        kLogger.warning() << "YouTube rejected the stored cookies";
        forgetCookies();
        emit authenticationLost();
    }
    emit requestFailed(message + QLatin1Char(' ') + response.errorMessage);
}

void YoutubeMusicService::requestPlaylists() {
    requestLibraryGrid(kPlaylistsBrowseId, true);
}

void YoutubeMusicService::requestAlbums() {
    requestLibraryGrid(kAlbumsBrowseId, false);
}

void YoutubeMusicService::requestLibraryGrid(const QString& browseId, bool playlists) {
    const QString requestKind = playlists ? kPlaylistsRequest : kAlbumsRequest;
    const int generation = nextGeneration(requestKind);
    QJsonObject body;
    body.insert(QStringLiteral("browseId"), browseId);
    m_client.post(YoutubeMusicClient::Client::WebMusic,
            QStringLiteral("browse"),
            body,
            [this, generation, requestKind, playlists](
                    const YoutubeMusicClient::Response& response) {
                if (generation != m_generations.value(requestKind)) {
                    return;
                }
                if (!response.isSuccess()) {
                    failRequest(response,
                            playlists ? tr("The playlists could not be loaded.")
                                      : tr("The albums could not be loaded."));
                    return;
                }
                YoutubeMusicPlaylistList entries =
                        YoutubeMusicParser::parseLibraryGrid(response.json);
                if (playlists) {
                    // Liked Music has its own entry in the sidebar.
                    for (int i = entries.size() - 1; i >= 0; --i) {
                        const QString browseId = entries.at(i).browseId;
                        if (browseId == QStringLiteral("VLLM") || browseId == kLikedMusicBrowseId) {
                            entries.removeAt(i);
                        }
                    }
                    emit playlistsLoaded(entries);
                } else {
                    emit albumsLoaded(entries);
                }
            });
}

void YoutubeMusicService::requestPlaylist(const QString& browseId) {
    if (browseId.isEmpty()) {
        return;
    }
    QString id = browseId;
    if (!id.startsWith(QStringLiteral("VL")) && !id.startsWith(QStringLiteral("MPRE"))) {
        id.prepend(QStringLiteral("VL"));
    }
    const int generation = nextGeneration(kPlaylistRequest);
    const QString title = id == QStringLiteral("VLLM")
            ? tr("Liked Music")
            : QString();
    QJsonObject body;
    body.insert(QStringLiteral("browseId"), id);
    m_client.post(YoutubeMusicClient::Client::WebMusic,
            QStringLiteral("browse"),
            body,
            [this, id, title, generation](
                    const YoutubeMusicClient::Response& response) {
                if (generation != m_generations.value(kPlaylistRequest)) {
                    return;
                }
                if (!response.isSuccess()) {
                    failRequest(response, tr("The playlist could not be loaded."));
                    return;
                }
                const QJsonObject shelf = YoutubeMusicParser::findTrackShelf(response.json);
                const QJsonArray items = YoutubeMusicParser::shelfItems(shelf);
                YoutubeMusicTrackList tracks = YoutubeMusicParser::parseListItems(items);
                QString continuation = YoutubeMusicParser::parseContinuationToken(items);
                if (continuation.isEmpty()) {
                    continuation = YoutubeMusicParser::shelfContinuationToken(shelf);
                }
                const QString playlistTitle =
                        title.isEmpty() ? YoutubeMusicParser::parseShelfTitle(response.json)
                                        : title;
                loadPlaylistContinuation(
                        id, playlistTitle, generation, continuation, tracks, 1);
            });
}

void YoutubeMusicService::loadPlaylistContinuation(
        const QString& browseId,
        const QString& title,
        int generation,
        const QString& continuationToken,
        YoutubeMusicTrackList tracks,
        int pagesLoaded) {
    if (continuationToken.isEmpty() || pagesLoaded >= kMaxPlaylistPages) {
        emit playlistLoaded(browseId, title.isEmpty() ? browseId : title, tracks);
        return;
    }
    QJsonObject body;
    body.insert(QStringLiteral("continuation"), continuationToken);
    m_client.post(YoutubeMusicClient::Client::WebMusic,
            QStringLiteral("browse"),
            body,
            [this, browseId, title, generation, tracks = std::move(tracks), pagesLoaded](
                    const YoutubeMusicClient::Response& response) mutable {
                if (generation != m_generations.value(kPlaylistRequest)) {
                    return;
                }
                if (!response.isSuccess()) {
                    // Keep the tracks that have been loaded so far.
                    kLogger.warning()
                            << "Failed to load further tracks of" << browseId
                            << response.errorMessage;
                    emit playlistLoaded(browseId, title.isEmpty() ? browseId : title, tracks);
                    return;
                }
                const QJsonArray items = YoutubeMusicParser::parseContinuationItems(response.json);
                tracks.append(YoutubeMusicParser::parseListItems(items));
                loadPlaylistContinuation(browseId,
                        title,
                        generation,
                        YoutubeMusicParser::parseContinuationToken(items),
                        std::move(tracks),
                        pagesLoaded + 1);
            });
}

void YoutubeMusicService::search(const QString& query) {
    const QString trimmed = query.trimmed();
    if (trimmed.isEmpty()) {
        emit searchFinished(query, YoutubeMusicTrackList());
        return;
    }
    const int generation = nextGeneration(kSearchRequest);
    QJsonObject body;
    body.insert(QStringLiteral("query"), query);
    m_client.post(YoutubeMusicClient::Client::WebMusic,
            QStringLiteral("search"),
            body,
            [this, query, generation](const YoutubeMusicClient::Response& response) {
                if (generation != m_generations.value(kSearchRequest)) {
                    return;
                }
                if (!response.isSuccess()) {
                    failRequest(response, tr("The search failed."));
                    return;
                }
                emit searchFinished(query,
                        YoutubeMusicParser::parseSearchResults(response.json));
            });
}

bool YoutubeMusicService::isCached(const QString& videoId) const {
    return m_cache.isCached(videoId);
}

void YoutubeMusicService::clearCache() {
    m_cache.clear();
}

qint64 YoutubeMusicService::cacheSize() const {
    return m_cache.totalSize();
}

QString YoutubeMusicService::cacheDirectory() const {
    return m_cache.directory();
}

void YoutubeMusicService::requestTrack(const QString& videoId, const QString& title) {
    if (videoId.isEmpty()) {
        return;
    }
    if (m_cache.isCached(videoId)) {
        emit trackCached(videoId);
        return;
    }
    if (m_downloadQueue.contains(videoId)) {
        return;
    }
    if (m_pDownloadJob && m_pDownloadJob->videoId == videoId) {
        return;
    }
    m_downloadQueue.append(videoId);
    if (!title.isEmpty()) {
        m_downloadTitles.insert(videoId, title);
    }
    updateProgressDialog();
    if (!m_pDownloadJob) {
        startNextDownload();
    }
}

void YoutubeMusicService::cancelDownloads() {
    m_downloadQueue.clear();
    m_downloadTitles.clear();
    if (m_pCoverReply) {
        QNetworkReply* reply = m_pCoverReply;
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
        m_pCoverReply = nullptr;
    }
    if (!m_pDownloadJob) {
        updateProgressDialog();
        return;
    }
    if (m_pDownloadJob->reply) {
        QNetworkReply* reply = m_pDownloadJob->reply;
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
        m_pDownloadJob->reply = nullptr;
    }
    m_downloadFile.close();
    if (!m_downloadFile.fileName().isEmpty()) {
        QFile::remove(m_downloadFile.fileName());
        m_downloadFile.setFileName(QString());
    }
    m_pDownloadJob.reset();
    updateProgressDialog();
}

void YoutubeMusicService::startNextDownload() {
    if (m_pDownloadJob || m_downloadQueue.isEmpty()) {
        updateProgressDialog();
        return;
    }
    m_pDownloadJob = std::make_unique<DownloadJob>();
    m_pDownloadJob->videoId = m_downloadQueue.takeFirst();
    m_pDownloadJob->title = m_downloadTitles.value(m_pDownloadJob->videoId);
    updateProgressDialog();
    resolveStream();
}

void YoutubeMusicService::resolveStream() {
    DownloadJob& job = *m_pDownloadJob;
    const int clientIndex = job.clientIndex;
    const YoutubeMusicClient::Client client = kPlayerClients.at(clientIndex);
    QJsonObject body;
    body.insert(QStringLiteral("videoId"), job.videoId);
    // Some InnerTube deployments use the snake_case variant of the field.
    body.insert(QStringLiteral("video_id"), job.videoId);
    body.insert(QStringLiteral("contentCheckOk"), true);
    body.insert(QStringLiteral("racyCheckOk"), true);
    QJsonObject contentPlaybackContext;
    // Number of days since the epoch, as used by the web client.
    contentPlaybackContext.insert(QStringLiteral("signatureTimestamp"),
            QDateTime::currentSecsSinceEpoch() / 86400 - 1);
    // Playback context of the web client.
    contentPlaybackContext.insert(
            QStringLiteral("html5Preference"), QStringLiteral("HTML5_PREF_WANTS"));
    QJsonObject playbackContext;
    playbackContext.insert(QStringLiteral("contentPlaybackContext"), contentPlaybackContext);
    body.insert(QStringLiteral("playbackContext"), playbackContext);
    m_client.post(client,
            QStringLiteral("player"),
            body,
            [this, videoId = job.videoId, clientIndex, client](
                    const YoutubeMusicClient::Response& response) {
                if (!m_pDownloadJob || m_pDownloadJob->videoId != videoId) {
                    return;
                }
                QString reason;
                if (response.isSuccess()) {
                    const YoutubeMusicStream stream =
                            YoutubeMusicParser::parseAudioStream(response.json,
                                    kPreferredItags);
                    if (stream.hasUrl()) {
                        m_pDownloadJob->expectedBytes = stream.contentLength;
                        startMediaDownload(stream.url);
                        return;
                    }
                    reason = describeStreamError(stream);
                    logPlayerDiagnostic(videoId, clientIndex, response.json);
                } else {
                    reason = response.errorMessage;
                    kLogger.warning()
                            << "Player request failed for" << videoId
                            << "client" << clientIndex
                            << "http" << response.statusCode
                            << "status" << response.errorStatus
                            << "message" << response.errorMessage;
                    kLogger.warning()
                            << "Player response body (truncated):"
                            << QJsonDocument(response.json)
                                       .toJson(QJsonDocument::Compact)
                                       .left(4000);
                }
                kLogger.warning()
                        << "No stream for" << videoId << "with client"
                        << clientIndex << "emulated as"
                        << static_cast<int>(client) << ":" << reason;
                ++m_pDownloadJob->clientIndex;
                if (m_pDownloadJob->clientIndex >= kPlayerClients.size()) {
                    finishDownload(false, reason);
                } else {
                    updateProgressDialog();
                    resolveStream();
                }
            });
}

// Prints what kind of streaming data YouTube returned, for diagnosis.
void YoutubeMusicService::logPlayerDiagnostic(
        const QString& videoId,
        int clientIndex,
        const QJsonObject& response) {
    const QJsonObject playabilityStatus =
            response.value(QStringLiteral("playabilityStatus")).toObject();
    const QJsonObject streamingData =
            response.value(QStringLiteral("streamingData")).toObject();
    const QJsonArray adaptiveFormats =
            streamingData.value(QStringLiteral("adaptiveFormats")).toArray();
    const QJsonArray formats =
            streamingData.value(QStringLiteral("formats")).toArray();
    int audioFormats = 0;
    int formatsWithUrl = 0;
    int formatsWithCipher = 0;
    QStringList audioItags;
    QStringList audioKeys;
    QStringList allKeys;
    QStringList wantedKeys;
    for (const QJsonValue& formatValue : adaptiveFormats) {
        const QJsonObject format = formatValue.toObject();
        const QStringList keys = format.keys();
        if (allKeys.size() < 3) {
            allKeys.append(keys.join(QStringLiteral(",")));
        }
        const QString mimeType = format.value(QStringLiteral("mimeType")).toString();
        if (!mimeType.startsWith(QStringLiteral("audio/"))) {
            continue;
        }
        ++audioFormats;
        audioItags.append(QString::number(format.value(QStringLiteral("itag")).toInt()));
        audioKeys.append(keys.join(QStringLiteral(",")));
        if (!format.value(QStringLiteral("url")).toString().isEmpty()) {
            ++formatsWithUrl;
        }
        if (format.contains(QStringLiteral("signatureCipher")) ||
                format.contains(QStringLiteral("cipher"))) {
            ++formatsWithCipher;
        }
        const QString itag = QString::number(format.value(QStringLiteral("itag")).toInt());
        if (itag == QStringLiteral("140") || itag == QStringLiteral("139")) {
            wantedKeys.append(keys.join(QStringLiteral(",")));
        }
    }
    kLogger.warning() << "Player diagnostic for" << videoId
                      << "client" << clientIndex;
    kLogger.warning() << "  playabilityStatus:"
                      << playabilityStatus.value(QStringLiteral("status")).toString()
                      << "reason:" << playabilityStatus.value(QStringLiteral("reason")).toString();
    kLogger.warning() << "  playability keys:"
                      << playabilityStatus.keys().join(QStringLiteral(","));
    kLogger.warning() << "  streamingData keys:" << streamingData.keys().join(QStringLiteral(","));
    kLogger.warning() << "  adaptiveFormats:" << adaptiveFormats.size()
                      << "formats:" << formats.size()
                      << "audioFormats:" << audioFormats
                      << "withUrl:" << formatsWithUrl
                      << "withCipher:" << formatsWithCipher;
    kLogger.warning() << "  audio itags:" << audioItags.join(QStringLiteral(","));
    kLogger.warning() << "  audio keys sample:" << audioKeys.mid(0, 4).join(QStringLiteral(" | "));
    kLogger.warning() << "  wanted(140/139) keys:" << wantedKeys.join(QStringLiteral(" | "));
    kLogger.warning() << "  streamingData snippet:"
                      << QJsonDocument(streamingData)
                                 .toJson(QJsonDocument::Compact)
                                 .left(3000);
}

void YoutubeMusicService::startMediaDownload(const QString& url) {
    const QString partialPath = m_cache.partialFilePath(m_pDownloadJob->videoId);
    m_downloadFile.setFileName(partialPath);
    if (partialPath.isEmpty() ||
            !m_downloadFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        kLogger.warning() << "Cannot write" << partialPath;
        m_downloadFile.setFileName(QString());
        finishDownload(false, tr("The cache directory is not writable."));
        return;
    }
    m_pDownloadJob->streamUrl = url;
    m_pDownloadJob->offset = 0;

    if (m_pDownloadJob->expectedBytes > 0) {
        // YouTube throttles downloads without Range requests, so the file
        // is read in chunks.
        fetchNextChunk();
        return;
    }

    // Size unknown, read the whole stream at once.
    QNetworkReply* reply = m_client.get(m_client.mediaRequest(QUrl(url)));
    m_pDownloadJob->reply = reply;
    connect(reply, &QIODevice::readyRead, this, [this, reply] {
        if (m_downloadFile.isOpen()) {
            m_downloadFile.write(reply->readAll());
        }
    });
    connect(reply,
            &QNetworkReply::downloadProgress,
            this,
            [this](qint64 received, qint64 total) {
                updateDownloadProgress(received, total);
            });
    connect(reply,
            &QNetworkReply::finished,
            this,
            &YoutubeMusicService::onMediaDownloadFinished);
}

void YoutubeMusicService::fetchNextChunk() {
    if (!m_pDownloadJob) {
        return;
    }
    const qint64 total = m_pDownloadJob->expectedBytes;
    const qint64 offset = m_pDownloadJob->offset;
    const qint64 remaining = total - offset;
    if (remaining <= 0) {
        completeDownload();
        return;
    }
    const qint64 chunkSize = qMin<qint64>(kDownloadChunkBytes, remaining);
    const qint64 lastByte = offset + chunkSize - 1;
    QNetworkRequest request = m_client.mediaRequest(QUrl(m_pDownloadJob->streamUrl));
    request.setRawHeader("Range",
            QStringLiteral("bytes=%1-%2").arg(offset).arg(lastByte).toUtf8());
    QNetworkReply* reply = m_client.get(request);
    m_pDownloadJob->reply = reply;
    connect(reply,
            &QNetworkReply::downloadProgress,
            this,
            [this, offset](qint64 received, qint64 totalChunk) {
                Q_UNUSED(totalChunk);
                if (m_pDownloadJob) {
                    updateDownloadProgress(offset + received, m_pDownloadJob->expectedBytes);
                }
            });
    connect(reply,
            &QNetworkReply::finished,
            this,
            &YoutubeMusicService::onChunkDownloadFinished);
}

void YoutubeMusicService::onChunkDownloadFinished() {
    if (!m_pDownloadJob) {
        return;
    }
    QNetworkReply* reply = m_pDownloadJob->reply;
    if (!reply) {
        return;
    }
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorString = reply->errorString();
    const int statusCode =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray data = reply->readAll();
    reply->deleteLater();
    m_pDownloadJob->reply = nullptr;

    if (error != QNetworkReply::NoError ||
            (statusCode != 200 && statusCode != 206 && statusCode != 0) ||
            data.isEmpty()) {
        handleDownloadFailure(error, statusCode, errorString);
        return;
    }
    if (m_downloadFile.isOpen()) {
        m_downloadFile.write(data);
        m_downloadFile.flush();
    }
    m_pDownloadJob->offset += data.size();
    if (m_pDownloadJob->offset >= m_pDownloadJob->expectedBytes) {
        completeDownload();
    } else {
        fetchNextChunk();
    }
}

void YoutubeMusicService::onMediaDownloadFinished() {
    if (!m_pDownloadJob) {
        return;
    }
    QNetworkReply* reply = m_pDownloadJob->reply;
    if (!reply) {
        return;
    }
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorString = reply->errorString();
    const int statusCode =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    reply->deleteLater();
    m_pDownloadJob->reply = nullptr;

    // Read the remaining data before closing the file.
    if (m_downloadFile.isOpen()) {
        m_downloadFile.write(reply->readAll());
    }
    m_downloadFile.close();
    const QString partialPath = m_downloadFile.fileName();
    const qint64 size = QFileInfo(partialPath).size();
    const bool complete = error == QNetworkReply::NoError &&
            statusCode >= 200 && statusCode < 300 && size > 0;
    if (complete) {
        completeDownload();
        return;
    }
    handleDownloadFailure(error, statusCode, errorString);
}

void YoutubeMusicService::completeDownload() {
    if (!m_pDownloadJob) {
        return;
    }
    m_downloadFile.close();
    const QString partialPath = m_downloadFile.fileName();
    const QString videoId = m_pDownloadJob->videoId;
    const QString finalPath = m_cache.filePath(videoId);
    QFile::remove(finalPath);
    if (!QFile::rename(partialPath, finalPath)) {
        QFile::remove(partialPath);
        m_downloadFile.setFileName(QString());
        kLogger.warning() << "Could not move" << partialPath << "to" << finalPath;
        finishDownload(false,
                tr("The downloaded track could not be stored in the cache."));
        return;
    }
    m_downloadFile.setFileName(QString());
    m_cache.enforceLimit();
    fetchCover();
}

void YoutubeMusicService::handleDownloadFailure(
        int error,
        int statusCode,
        const QString& errorString) {
    if (!m_pDownloadJob) {
        return;
    }
    const QString videoId = m_pDownloadJob->videoId;
    const QString partialPath = m_downloadFile.fileName();
    m_downloadFile.close();
    if (!partialPath.isEmpty()) {
        QFile::remove(partialPath);
    }
    m_downloadFile.setFileName(QString());

    QString reason;
    if (error == QNetworkReply::OperationCanceledError) {
        reason = tr("The download was cancelled.");
    } else {
        reason = tr("The download failed.");
        if (statusCode > 0) {
            reason += QStringLiteral(" HTTP %1").arg(statusCode);
        } else if (!errorString.isEmpty()) {
            reason += QLatin1Char(' ') + errorString;
        }
    }
    // YouTube refuses streams of some clients depending on the session,
    // so give the other clients a chance.
    if ((statusCode == 403 || statusCode == 429) &&
            m_pDownloadJob->clientIndex + 1 < kPlayerClients.size()) {
        kLogger.warning() << "Stream for" << videoId << "refused with"
                          << statusCode << ", trying another client";
        ++m_pDownloadJob->clientIndex;
        updateProgressDialog();
        resolveStream();
        return;
    }
    kLogger.warning() << "Download of" << videoId << "failed:" << reason
                      << "(HTTP" << statusCode << ")" << errorString;
    finishDownload(false, reason);
}

void YoutubeMusicService::updateDownloadProgress(qint64 received, qint64 total) {
    if (!m_pProgressDialog) {
        return;
    }
    m_pProgressDialog->setMaximum(
            static_cast<int>(qMin<qint64>(total, std::numeric_limits<int>::max())));
    m_pProgressDialog->setValue(
            static_cast<int>(qMin<qint64>(received, std::numeric_limits<int>::max())));
}

void YoutubeMusicService::fetchCover() {
    const QString videoId = m_pDownloadJob->videoId;
    const QString coverPath = m_cache.coverFilePath(videoId);
    QNetworkReply* reply = m_client.get(m_client.mediaRequest(
            QUrl(QStringLiteral("https://i.ytimg.com/vi/") + videoId +
                    QStringLiteral("/hqdefault.jpg"))));
    m_pCoverReply = reply;
    connect(reply,
            &QNetworkReply::finished,
            this,
            [this, reply, coverPath, videoId] {
                const QByteArray data = reply->readAll();
                const bool success = reply->error() == QNetworkReply::NoError;
                reply->deleteLater();
                if (m_pCoverReply == reply) {
                    m_pCoverReply = nullptr;
                }
                if (success && !data.isEmpty() && !coverPath.isEmpty()) {
                    QFile coverFile(coverPath);
                    if (coverFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                        coverFile.write(data);
                    }
                }
                if (m_pDownloadJob && m_pDownloadJob->videoId == videoId) {
                    finishDownload(true, QString());
                }
            });
}

void YoutubeMusicService::finishDownload(bool success, const QString& reason) {
    if (!m_pDownloadJob) {
        return;
    }
    const QString videoId = m_pDownloadJob->videoId;
    m_pDownloadJob.reset();
    m_downloadTitles.remove(videoId);
    if (success) {
        emit trackCached(videoId);
    } else {
        emit trackDownloadFailed(videoId, reason);
    }
    startNextDownload();
}

void YoutubeMusicService::updateProgressDialog() {
    const int pending = m_downloadQueue.size() + (m_pDownloadJob ? 1 : 0);
    if (pending == 0) {
        if (m_pProgressDialog) {
            m_pProgressDialog->reset();
            m_pProgressDialog->hide();
        }
        return;
    }
    if (!m_pProgressDialog) {
        m_pProgressDialog = new QProgressDialog(
                tr("Downloading from YouTube Music"), tr("Cancel"), 0, 100);
        m_pProgressDialog->setWindowTitle(tr("YouTube Music"));
        m_pProgressDialog->setWindowModality(Qt::NonModal);
        m_pProgressDialog->setAutoClose(false);
        m_pProgressDialog->setAutoReset(false);
        m_pProgressDialog->setMinimumDuration(0);
        connect(m_pProgressDialog,
                &QProgressDialog::canceled,
                this,
                &YoutubeMusicService::cancelDownloads);
    }
    QString label = tr("Downloading from YouTube Music");
    if (m_pDownloadJob) {
        const QString title = m_pDownloadJob->title.isEmpty()
                ? m_pDownloadJob->videoId
                : m_pDownloadJob->title;
        label += QStringLiteral(": ") + title;
    }
    if (!m_downloadQueue.isEmpty()) {
        label += QLatin1Char('\n') +
                tr("%n more track(s) queued", nullptr, m_downloadQueue.size());
    }
    m_pProgressDialog->setLabelText(label);
    if (!m_pDownloadJob || !m_pDownloadJob->reply) {
        // The stream URL is still being resolved.
        m_pProgressDialog->setMaximum(0);
    }
    m_pProgressDialog->show();
}

TrackPointer YoutubeMusicService::trackForCachedVideo(
        const YoutubeMusicTrack& youTubeMusicTrack) {
    const QString path = m_cache.cachedFilePath(youTubeMusicTrack.videoId);
    if (path.isEmpty() || !m_pTrackCollectionManager) {
        return TrackPointer();
    }
    bool alreadyInLibrary = false;
    TrackPointer pTrack = m_pTrackCollectionManager->getOrAddTrack(
            TrackRef::fromFilePath(path), &alreadyInLibrary);
    if (!pTrack || alreadyInLibrary) {
        return pTrack;
    }
    // The audio streams do not contain tags, so the metadata of YouTube
    // Music is used instead.
    pTrack->setTitle(youTubeMusicTrack.title);
    pTrack->setArtist(youTubeMusicTrack.artist);
    pTrack->setAlbum(youTubeMusicTrack.album);
    if (!youTubeMusicTrack.year.isEmpty()) {
        pTrack->setYear(youTubeMusicTrack.year);
    }
    if (youTubeMusicTrack.durationSeconds > 0.0) {
        pTrack->setDuration(
                muxxx::Duration::fromSeconds(youTubeMusicTrack.durationSeconds));
    }
    const QString coverPath = m_cache.coverFilePath(youTubeMusicTrack.videoId);
    if (QFileInfo::exists(coverPath)) {
        CoverInfoRelative coverInfo;
        coverInfo.source = CoverInfoRelative::GUESSED;
        coverInfo.type = CoverInfoRelative::FILE;
        // The cover is stored next to the audio file.
        coverInfo.coverLocation = QFileInfo(coverPath).fileName();
        pTrack->setCoverInfo(coverInfo);
    }
    return pTrack;
}
