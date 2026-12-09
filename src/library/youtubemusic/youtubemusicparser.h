#pragma once

#include <QHash>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>

#include "library/youtubemusic/youtubemusictrack.h"

// Stateless helpers for reading YouTube Music (InnerTube) responses and for
// handling the cookie based authentication.
class YoutubeMusicParser final {
  public:
    YoutubeMusicParser() = delete;

    // Text of an InnerTube text object, which either uses "simpleText"
    // or "runs".
    static QString textOf(const QJsonValue& text);

    // Tracks
    // Parses a musicResponsiveListItemRenderer. Returns an invalid track
    // if the item does not reference a playable video.
    static YoutubeMusicTrack parseListItem(const QJsonObject& listItem);
    static YoutubeMusicTrackList parseListItems(const QJsonArray& items);
    static YoutubeMusicTrackList parseSearchResults(const QJsonObject& response);

    // Playlists
    // The first shelf with tracks of a browse response (musicPlaylistShelfRenderer
    // or musicShelfRenderer), an empty object if the response has none.
    static QJsonObject findTrackShelf(const QJsonObject& response);
    static QJsonArray shelfItems(const QJsonObject& shelf);
    // Continuation token stored in the shelf itself (older responses).
    static QString shelfContinuationToken(const QJsonObject& shelf);
    static QString parseShelfTitle(const QJsonObject& response);
    // Continuation requests: the items of the response and the token that
    // requests further items (empty if there are none).
    static QJsonArray parseContinuationItems(const QJsonObject& response);
    static QString parseContinuationToken(const QJsonArray& items);
    // Playlists or albums of the user's library, listed in a grid.
    static YoutubeMusicPlaylistList parseLibraryGrid(const QJsonObject& response);

    static QString parseAccountName(const QJsonObject& response);

    // Player
    // Searches the adaptive formats for the first audio only stream with a
    // direct URL whose itag is listed in preferredItags (highest priority
    // first). Formats that are not listed are never selected.
    static YoutubeMusicStream parseAudioStream(
            const QJsonObject& playerResponse,
            const QList<int>& preferredItags);

    // Cookies
    // Parses "name=value; name2=value2" or the "Cookie: ..." request
    // header line(s) copied from a browser.
    static QHash<QString, QString> parseCookieHeader(const QString& cookieHeader);
    // Parses a cookies.txt file in Netscape format and returns the cookies
    // that are valid for youtube.com.
    static QHash<QString, QString> parseNetscapeCookies(const QString& fileContents);
    // Value for the Cookie request header.
    static QString cookieRequestHeader(const QHash<QString, QString>& cookies);
    // Cookie value used for the SAPISIDHASH authorization, e.g. SAPISID
    // or __Secure-3PAPISID.
    static QString sapisid(const QHash<QString, QString>& cookies);
    // True if the cookies identify a signed in YouTube account.
    static bool hasLoginCookies(const QHash<QString, QString>& cookies);
    // "SAPISIDHASH <timestamp>_<sha1>" authorization value.
    static QString sapisidHashAuthorization(
            const QString& sapisid,
            const QString& origin,
            qint64 unixTimestamp);
    // Space separated authorization values for all SAPISID cookies that are
    // present (SAPISIDHASH, SAPISID1PHASH, SAPISID3PHASH), empty if none
    // is present.
    static QString sapisidHashesAuthorization(
            const QHash<QString, QString>& cookies,
            const QString& origin,
            qint64 unixTimestamp);
};
