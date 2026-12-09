#include "library/youtubemusic/youtubemusicparser.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonValue>
#include <QRegularExpression>

namespace {

// Names of the cookies that YouTube needs to identify a signed in session.
// They are sent first, all remaining cookies follow in alphabetical order.
const QStringList kPreferredCookieNames = {
        QStringLiteral("__Secure-3PSID"),
        QStringLiteral("__Secure-1PSID"),
        QStringLiteral("__Secure-3PSIDTS"),
        QStringLiteral("__Secure-1PSIDTS"),
        QStringLiteral("SID"),
        QStringLiteral("HSID"),
        QStringLiteral("SSID"),
        QStringLiteral("APISID"),
        QStringLiteral("SAPISID"),
        QStringLiteral("__Secure-1PAPISID"),
        QStringLiteral("__Secure-3PAPISID"),
        QStringLiteral("LOGIN_INFO"),
        QStringLiteral("SIDCC"),
        QStringLiteral("ACCOUNT_CHOOSER"),
        QStringLiteral("PREF"),
        QStringLiteral("SOCS"),
        QStringLiteral("VISITOR_INFO1_LIVE"),
        QStringLiteral("YSC"),
};

const QRegularExpression kDurationRegex(QStringLiteral("^(\\d+:)*(\\d+):(\\d{1,2})$"));
const QRegularExpression kYearRegex(QStringLiteral("^\\d{4}$"));
const QRegularExpression kViewsRegex(
        QStringLiteral("^\\d[\\d.,]*\\s*[KM]?\\s+(views|plays)$"));

// Reads a nested value: object keys and array indexes are accepted as keys.
QJsonValue nav(const QJsonValue& root, std::initializer_list<const char*> keys) {
    QJsonValue current = root;
    for (const char* key : keys) {
        if (current.isObject()) {
            current = current.toObject().value(QString::fromLatin1(key));
        } else if (current.isArray()) {
            bool ok = false;
            const int index = QByteArray(key).toInt(&ok);
            const QJsonArray array = current.toArray();
            if (!ok || index < 0 || index >= array.size()) {
                return QJsonValue();
            }
            current = array.at(index);
        } else {
            return QJsonValue();
        }
    }
    return current;
}

QJsonArray navArray(const QJsonValue& root, std::initializer_list<const char*> keys) {
    return nav(root, keys).toArray();
}

QJsonObject navObject(const QJsonValue& root, std::initializer_list<const char*> keys) {
    return nav(root, keys).toObject();
}

bool isSeparatorRun(const QString& text) {
    const QString trimmed = text.trimmed();
    return trimmed.isEmpty() || trimmed == QString(QChar(0x2022)) /* bullet */ ||
            trimmed == QStringLiteral("|");
}

// Parses "m:ss" or "h:mm:ss" into seconds.
double parseDurationSeconds(const QString& duration) {
    const QString trimmed = duration.trimmed();
    if (!kDurationRegex.match(trimmed).hasMatch()) {
        return 0.0;
    }
    double seconds = 0.0;
    const QStringList parts = trimmed.split(QLatin1Char(':'));
    for (const QString& part : parts) {
        seconds = seconds * 60.0 + part.toDouble();
    }
    return seconds;
}

// Joins the texts of all runs that link to a browse page of the given type.
// An empty pageType matches all linked runs.
QString linkedRunsText(const QJsonArray& runs, const QString& pageType) {
    QStringList texts;
    for (const QJsonValue& runValue : runs) {
        const QJsonObject run = runValue.toObject();
        const QJsonObject browseEndpoint =
                navObject(run, {"navigationEndpoint", "browseEndpoint"});
        if (browseEndpoint.isEmpty()) {
            continue;
        }
        if (!pageType.isEmpty()) {
            const QString type = nav(browseEndpoint,
                    {"browseEndpointContextSupportedConfigs",
                            "browseEndpointContextMusicConfig",
                            "pageType"})
                                         .toString();
            if (type != pageType) {
                continue;
            }
        }
        const QString text = run.value(QStringLiteral("text")).toString();
        if (!text.isEmpty()) {
            texts.append(text);
        }
    }
    return texts.join(QStringLiteral(", "));
}

// Fallback for search results, which list artists as plain text behind a
// leading type word ("Song") and a separator (" • ").
QString unlinkedRunsText(const QJsonArray& runs) {
    QStringList texts;
    bool skippedLeadingText = false;
    for (const QJsonValue& runValue : runs) {
        const QString text =
                runValue.toObject().value(QStringLiteral("text")).toString();
        if (isSeparatorRun(text)) {
            skippedLeadingText = true;
            continue;
        }
        if (!skippedLeadingText) {
            // The first run names the type of the item.
            skippedLeadingText = true;
            continue;
        }
        const QString trimmed = text.trimmed();
        if (kDurationRegex.match(trimmed).hasMatch() ||
                kYearRegex.match(trimmed).hasMatch() ||
                kViewsRegex.match(trimmed).hasMatch()) {
            continue;
        }
        texts.append(text);
    }
    return texts.join(QStringLiteral(", "));
}

QString largestThumbnailUrl(const QJsonValue& thumbnailValue) {
    const QJsonArray thumbnails = navArray(thumbnailValue,
            {"musicThumbnailRenderer", "thumbnail", "thumbnails"});
    for (int i = thumbnails.size() - 1; i >= 0; --i) {
        const QString url = thumbnails.at(i).toObject().value(QStringLiteral("url")).toString();
        if (!url.isEmpty()) {
            return url;
        }
    }
    return QString();
}

// Returns the first object below value that contains one of keys.
bool findObjectWithKey(const QJsonValue& value,
        const QStringList& keys,
        QJsonObject* pFound) {
    if (value.isObject()) {
        const QJsonObject object = value.toObject();
        for (const QString& key : keys) {
            if (object.contains(key) && object.value(key).isObject()) {
                *pFound = object.value(key).toObject();
                return true;
            }
        }
        for (const QString& key : object.keys()) {
            if (findObjectWithKey(object.value(key), keys, pFound)) {
                return true;
            }
        }
    } else if (value.isArray()) {
        const QJsonArray array = value.toArray();
        for (const QJsonValue& item : array) {
            if (findObjectWithKey(item, keys, pFound)) {
                return true;
            }
        }
    }
    return false;
}

// Selects the tab of a search response that holds the results.
QJsonObject selectedTabContent(const QJsonObject& contents) {
    const QJsonArray tabs =
            navArray(contents, {"tabbedSearchResultsRenderer", "tabs"});
    QJsonObject firstTab;
    for (const QJsonValue& tabValue : tabs) {
        const QJsonObject tab =
                tabValue.toObject().value(QStringLiteral("tabRenderer")).toObject();
        if (tab.isEmpty()) {
            continue;
        }
        if (firstTab.isEmpty()) {
            firstTab = tab;
        }
        if (tab.value(QStringLiteral("selected")).toBool()) {
            return navObject(tab, {"content"});
        }
    }
    return navObject(firstTab, {"content"});
}

} // namespace

QString YoutubeMusicParser::textOf(const QJsonValue& text) {
    if (text.isString()) {
        return text.toString();
    }
    const QJsonObject object = text.toObject();
    const QJsonValue simpleText = object.value(QStringLiteral("simpleText"));
    if (simpleText.isString()) {
        return simpleText.toString();
    }
    QStringList texts;
    const QJsonArray runs = object.value(QStringLiteral("runs")).toArray();
    for (const QJsonValue& runValue : runs) {
        texts.append(runValue.toObject().value(QStringLiteral("text")).toString());
    }
    return texts.join(QString());
}

YoutubeMusicTrack YoutubeMusicParser::parseListItem(const QJsonObject& listItem) {
    YoutubeMusicTrack track;

    QString videoId = nav(listItem,
            {"overlay",
                    "musicItemThumbnailOverlayRenderer",
                    "content",
                    "musicPlayButtonRenderer",
                    "playNavigationEndpoint",
                    "watchEndpoint",
                    "videoId"})
                              .toString();
    if (videoId.isEmpty()) {
        videoId = nav(listItem, {"playlistItemData", "videoId"}).toString();
    }
    if (videoId.isEmpty()) {
        videoId = nav(listItem, {"navigationEndpoint", "watchEndpoint", "videoId"})
                          .toString();
    }
    if (videoId.isEmpty()) {
        return YoutubeMusicTrack();
    }
    track.videoId = videoId;

    const QJsonArray flexColumns =
            listItem.value(QStringLiteral("flexColumns")).toArray();
    bool haveTitle = false;
    bool haveArtist = false;
    QString channelText;
    for (const QJsonValue& columnValue : flexColumns) {
        const QJsonObject column = columnValue.toObject()
                                           .value(QStringLiteral(
                                                   "musicResponsiveListItemFlexColumnRenderer"))
                                           .toObject();
        const QJsonArray runs = navArray(column, {"text", "runs"});
        if (runs.isEmpty()) {
            continue;
        }
        if (!haveTitle &&
                !navObject(runs.first(), {"navigationEndpoint", "watchEndpoint"})
                        .isEmpty()) {
            track.title = textOf(column.value(QStringLiteral("text")));
            haveTitle = true;
            continue;
        }
        if (!haveArtist) {
            QString artist =
                    linkedRunsText(runs, QStringLiteral("MUSIC_PAGE_TYPE_ARTIST"));
            if (artist.isEmpty()) {
                artist = linkedRunsText(runs, QStringLiteral("MUSIC_PAGE_TYPE_UNKNOWN"));
            }
            if (!artist.isEmpty()) {
                track.artist = artist;
                haveArtist = true;
                continue;
            }
        }
        QString album = linkedRunsText(runs, QStringLiteral("MUSIC_PAGE_TYPE_ALBUM"));
        if (album.isEmpty()) {
            album = linkedRunsText(runs, QStringLiteral("MUSIC_PAGE_TYPE_AUDIOBOOK"));
        }
        if (!album.isEmpty()) {
            track.album = album;
            continue;
        }
        if (channelText.isEmpty()) {
            channelText =
                    linkedRunsText(runs, QStringLiteral("MUSIC_PAGE_TYPE_USER_CHANNEL"));
        }
        // Plain text columns carry duration and year.
        for (const QJsonValue& runValue : runs) {
            const QString text = runValue.toObject()
                                         .value(QStringLiteral("text"))
                                         .toString()
                                         .trimmed();
            if (track.durationSeconds == 0.0 && kDurationRegex.match(text).hasMatch()) {
                track.durationSeconds = parseDurationSeconds(text);
            } else if (track.year.isEmpty() && kYearRegex.match(text).hasMatch()) {
                track.year = text;
            }
        }
    }

    if (!haveTitle && !flexColumns.isEmpty()) {
        track.title = textOf(nav(flexColumns.first(),
                {"musicResponsiveListItemFlexColumnRenderer", "text"}));
    }
    if (!haveArtist) {
        // Search results list the artists as plain text in the second column.
        if (flexColumns.size() > 1) {
            track.artist = unlinkedRunsText(navArray(flexColumns.at(1),
                    {"musicResponsiveListItemFlexColumnRenderer", "text", "runs"}));
        }
        if (track.artist.isEmpty()) {
            track.artist = channelText;
        }
    }

    // Playlists show the duration in a fixed column.
    const QJsonArray fixedColumns =
            listItem.value(QStringLiteral("fixedColumns")).toArray();
    if (!fixedColumns.isEmpty()) {
        const double seconds = parseDurationSeconds(textOf(nav(fixedColumns.first(),
                {"musicResponsiveListItemFixedColumnRenderer", "text"})));
        if (seconds > 0.0) {
            track.durationSeconds = seconds;
        }
    }

    track.thumbnailUrl =
            largestThumbnailUrl(listItem.value(QStringLiteral("thumbnail")));
    return track;
}

YoutubeMusicTrackList YoutubeMusicParser::parseListItems(const QJsonArray& items) {
    YoutubeMusicTrackList tracks;
    for (const QJsonValue& itemValue : items) {
        const QJsonObject listItem = itemValue.toObject()
                                             .value(QStringLiteral(
                                                     "musicResponsiveListItemRenderer"))
                                             .toObject();
        if (listItem.isEmpty()) {
            continue;
        }
        const YoutubeMusicTrack track = parseListItem(listItem);
        if (track.isValid()) {
            tracks.append(track);
        }
    }
    return tracks;
}

YoutubeMusicTrackList YoutubeMusicParser::parseSearchResults(
        const QJsonObject& response) {
    YoutubeMusicTrackList tracks;
    const QJsonObject contents = response.value(QStringLiteral("contents")).toObject();
    QJsonObject sectionList = navObject(contents, {"sectionListRenderer"});
    if (sectionList.isEmpty()) {
        sectionList = navObject(selectedTabContent(contents), {"sectionListRenderer"});
    }
    const QJsonArray sections = sectionList.value(QStringLiteral("contents")).toArray();
    for (const QJsonValue& sectionValue : sections) {
        const QJsonObject section = sectionValue.toObject();
        const QJsonObject itemSection =
                section.value(QStringLiteral("itemSectionRenderer")).toObject();
        if (!itemSection.isEmpty()) {
            tracks.append(parseListItems(
                    itemSection.value(QStringLiteral("contents")).toArray()));
            continue;
        }
        // The top hit of a search is a musicCardShelfRenderer.
        const QJsonObject card =
                section.value(QStringLiteral("musicCardShelfRenderer")).toObject();
        if (card.isEmpty()) {
            continue;
        }
        QString videoId = nav(card,
                {"thumbnailOverlay",
                        "musicItemThumbnailOverlayRenderer",
                        "content",
                        "musicPlayButtonRenderer",
                        "playNavigationEndpoint",
                        "watchEndpoint",
                        "videoId"})
                                  .toString();
        if (videoId.isEmpty()) {
            videoId = nav(card, {"onTap", "watchEndpoint", "videoId"}).toString();
        }
        if (videoId.isEmpty()) {
            const QJsonArray menuItems = navArray(card, {"menu", "menuRenderer", "items"});
            for (const QJsonValue& menuItemValue : menuItems) {
                videoId = nav(menuItemValue,
                        {"menuNavigationItemRenderer",
                                "navigationEndpoint",
                                "watchEndpoint",
                                "videoId"})
                                  .toString();
                if (!videoId.isEmpty()) {
                    break;
                }
            }
        }
        if (videoId.isEmpty()) {
            continue;
        }
        YoutubeMusicTrack track;
        track.videoId = videoId;
        track.title = textOf(card.value(QStringLiteral("title")));
        const QJsonArray subtitleRuns = navArray(card, {"subtitle", "runs"});
        track.artist = linkedRunsText(subtitleRuns, QString());
        if (track.artist.isEmpty()) {
            track.artist = unlinkedRunsText(subtitleRuns);
        }
        for (const QJsonValue& runValue : subtitleRuns) {
            const QString text = runValue.toObject()
                                         .value(QStringLiteral("text"))
                                         .toString()
                                         .trimmed();
            if (kDurationRegex.match(text).hasMatch()) {
                track.durationSeconds = parseDurationSeconds(text);
                break;
            }
        }
        track.thumbnailUrl = largestThumbnailUrl(card.value(QStringLiteral("thumbnail")));
        tracks.append(track);
    }
    return tracks;
}

QJsonObject YoutubeMusicParser::findTrackShelf(const QJsonObject& response) {
    QJsonObject shelf;
    findObjectWithKey(response.value(QStringLiteral("contents")),
            {QStringLiteral("musicPlaylistShelfRenderer"),
                    QStringLiteral("musicShelfRenderer")},
            &shelf);
    return shelf;
}

QJsonArray YoutubeMusicParser::shelfItems(const QJsonObject& shelf) {
    return shelf.value(QStringLiteral("contents")).toArray();
}

QString YoutubeMusicParser::shelfContinuationToken(const QJsonObject& shelf) {
    QString token = nav(shelf,
            {"continuations", "0", "nextContinuationData", "continuation"})
                            .toString();
    if (token.isEmpty()) {
        token = nav(shelf,
                {"continuations", "0", "reloadContinuationData", "continuation"})
                        .toString();
    }
    return token;
}

QString YoutubeMusicParser::parseShelfTitle(const QJsonObject& response) {
    QJsonObject header;
    findObjectWithKey(response.value(QStringLiteral("contents")),
            {QStringLiteral("musicResponsiveHeaderRenderer")},
            &header);
    QString title = textOf(header.value(QStringLiteral("title")));
    if (title.isEmpty()) {
        title = textOf(nav(response, {"header", "musicDetailHeaderRenderer", "title"}));
    }
    if (title.isEmpty()) {
        title = textOf(nav(response,
                {"header",
                        "musicEditablePlaylistDetailHeaderRenderer",
                        "header",
                        "musicResponsiveHeaderRenderer",
                        "title"}));
    }
    return title;
}

QJsonArray YoutubeMusicParser::parseContinuationItems(const QJsonObject& response) {
    const QJsonArray actions =
            response.value(QStringLiteral("onResponseReceivedActions")).toArray();
    for (const QJsonValue& actionValue : actions) {
        const QJsonArray items = navArray(actionValue,
                {"appendContinuationItemsAction", "continuationItems"});
        if (!items.isEmpty()) {
            return items;
        }
    }
    const QJsonObject continuationContents =
            response.value(QStringLiteral("continuationContents")).toObject();
    for (const QString& key : continuationContents.keys()) {
        const QJsonArray items = navArray(continuationContents.value(key),
                {"contents"});
        if (!items.isEmpty()) {
            return items;
        }
    }
    return QJsonArray();
}

QString YoutubeMusicParser::parseContinuationToken(const QJsonArray& items) {
    if (items.isEmpty()) {
        return QString();
    }
    const QJsonObject continuation =
            items.last().toObject().value(QStringLiteral("continuationItemRenderer")).toObject();
    if (continuation.isEmpty()) {
        return QString();
    }
    const QString token =
            nav(continuation, {"continuationEndpoint", "continuationCommand", "token"})
                    .toString();
    if (!token.isEmpty()) {
        return token;
    }
    // Continuation tokens may be nested in a commandExecutorCommand.
    const QJsonArray commands = navArray(continuation,
            {"continuationEndpoint", "commandExecutorCommand", "commands"});
    for (const QJsonValue& commandValue : commands) {
        const QString nestedToken =
                nav(commandValue, {"continuationCommand", "token"}).toString();
        if (!nestedToken.isEmpty()) {
            return nestedToken;
        }
    }
    return QString();
}

YoutubeMusicPlaylistList YoutubeMusicParser::parseLibraryGrid(
        const QJsonObject& response) {
    YoutubeMusicPlaylistList entries;
    QJsonObject grid;
    findObjectWithKey(response.value(QStringLiteral("contents")),
            {QStringLiteral("gridRenderer")},
            &grid);
    const QJsonArray items = grid.value(QStringLiteral("items")).toArray();
    for (const QJsonValue& itemValue : items) {
        const QJsonObject item = itemValue.toObject()
                                         .value(QStringLiteral("musicTwoRowItemRenderer"))
                                         .toObject();
        if (item.isEmpty()) {
            continue;
        }
        QString browseId = nav(item,
                {"title", "runs", "0", "navigationEndpoint", "browseEndpoint", "browseId"})
                                   .toString();
        if (browseId.isEmpty()) {
            browseId = nav(item, {"navigationEndpoint", "browseEndpoint", "browseId"})
                               .toString();
        }
        const QString title = textOf(item.value(QStringLiteral("title")));
        if (browseId.isEmpty() || title.isEmpty()) {
            continue;
        }
        YoutubeMusicPlaylistEntry entry;
        entry.browseId = browseId;
        entry.title = title;
        entry.subtitle = textOf(item.value(QStringLiteral("subtitle")));
        entries.append(entry);
    }
    return entries;
}

QString YoutubeMusicParser::parseAccountName(const QJsonObject& response) {
    return textOf(nav(response,
            {"actions",
                    "0",
                    "openPopupAction",
                    "popup",
                    "multiPageMenuRenderer",
                    "header",
                    "activeAccountHeaderRenderer",
                    "accountName"}));
}

YoutubeMusicStream YoutubeMusicParser::parseAudioStream(
        const QJsonObject& playerResponse,
        const QList<int>& preferredItags) {
    YoutubeMusicStream stream;
    const QJsonObject playability =
            playerResponse.value(QStringLiteral("playabilityStatus")).toObject();
    stream.playabilityStatus = playability.value(QStringLiteral("status")).toString();
    if (stream.playabilityStatus != QStringLiteral("OK")) {
        stream.playabilityReason = playability.value(QStringLiteral("reason")).toString();
        if (stream.playabilityReason.isEmpty()) {
            stream.playabilityReason =
                    textOf(nav(playability, {"errorScreen", "playerErrorRenderer", "reason"}));
        }
        return stream;
    }

    stream.durationSeconds =
            nav(playerResponse, {"videoDetails", "lengthSeconds"})
                    .toString()
                    .toDouble();

    const QJsonArray formats =
            navArray(playerResponse, {"streamingData", "adaptiveFormats"});
    QHash<int, QJsonObject> candidates;
    for (const QJsonValue& formatValue : formats) {
        const QJsonObject format = formatValue.toObject();
        const QString mimeType = format.value(QStringLiteral("mimeType")).toString();
        if (!mimeType.startsWith(QStringLiteral("audio/"))) {
            continue;
        }
        if (format.value(QStringLiteral("url")).toString().isEmpty()) {
            // Encrypted (signatureCipher) URLs cannot be decoded without
            // running YouTube's player script.
            continue;
        }
        candidates.insert(format.value(QStringLiteral("itag")).toInt(), format);
    }
    for (int itag : preferredItags) {
        const auto candidate = candidates.constFind(itag);
        if (candidate == candidates.constEnd()) {
            continue;
        }
        stream.url = candidate->value(QStringLiteral("url")).toString();
        stream.itag = itag;
        stream.contentLength =
                candidate->value(QStringLiteral("contentLength")).toString().toLongLong();
        return stream;
    }
    return stream;
}

QHash<QString, QString> YoutubeMusicParser::parseCookieHeader(const QString& cookieHeader) {
    QHash<QString, QString> cookies;
    const QStringList lines =
            cookieHeader.split(QRegularExpression(QStringLiteral("[\\r\\n]+")));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        const int colon = line.indexOf(QLatin1Char(':'));
        const int equals = line.indexOf(QLatin1Char('='));
        if (colon >= 0 && (equals < 0 || colon < equals)) {
            // A "Name: value" request header line, only the Cookie header
            // holds cookies.
            if (line.left(colon).trimmed().compare(
                        QStringLiteral("cookie"), Qt::CaseInsensitive) != 0) {
                continue;
            }
            line = line.mid(colon + 1);
        }
        const QStringList parts = line.split(QLatin1Char(';'));
        for (QString part : parts) {
            part = part.trimmed();
            const int separator = part.indexOf(QLatin1Char('='));
            if (separator <= 0) {
                continue;
            }
            const QString name = part.left(separator).trimmed();
            const QString value = part.mid(separator + 1).trimmed();
            if (!name.isEmpty() && !value.isEmpty()) {
                cookies.insert(name, value);
            }
        }
    }
    return cookies;
}

QHash<QString, QString> YoutubeMusicParser::parseNetscapeCookies(
        const QString& fileContents) {
    QHash<QString, QString> cookies;
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    const QStringList lines =
            fileContents.split(QRegularExpression(QStringLiteral("\\r?\\n")));
    for (QString line : lines) {
        line = line.trimmed();
        if (line.startsWith(QStringLiteral("#HttpOnly_"), Qt::CaseInsensitive)) {
            line = line.mid(10);
        } else if (line.isEmpty() || line.startsWith(QLatin1Char('#'))) {
            continue;
        }
        const QStringList fields = line.split(QLatin1Char('\t'));
        if (fields.size() < 7) {
            continue;
        }
        const QString domain = fields.at(0).trimmed();
        if (domain != QStringLiteral("youtube.com") &&
                !domain.endsWith(QStringLiteral(".youtube.com"))) {
            continue;
        }
        bool ok = false;
        const qint64 expiry = fields.at(4).trimmed().toLongLong(&ok);
        if (ok && expiry > 0 && expiry < now) {
            continue;
        }
        const QString name = fields.at(5).trimmed();
        const QString value = fields.at(6).trimmed();
        if (!name.isEmpty()) {
            cookies.insert(name, value);
        }
    }
    return cookies;
}

QString YoutubeMusicParser::cookieRequestHeader(const QHash<QString, QString>& cookies) {
    QStringList names = kPreferredCookieNames;
    QStringList remaining = cookies.keys();
    remaining.sort();
    for (const QString& name : std::as_const(remaining)) {
        if (!names.contains(name)) {
            names.append(name);
        }
    }
    QStringList pairs;
    for (const QString& name : std::as_const(names)) {
        const auto value = cookies.constFind(name);
        if (value != cookies.constEnd()) {
            pairs.append(name + QLatin1Char('=') + *value);
        }
    }
    return pairs.join(QStringLiteral("; "));
}

QString YoutubeMusicParser::sapisid(const QHash<QString, QString>& cookies) {
    QString value = cookies.value(QStringLiteral("SAPISID"));
    if (value.isEmpty()) {
        value = cookies.value(QStringLiteral("__Secure-3PAPISID"));
    }
    if (value.isEmpty()) {
        value = cookies.value(QStringLiteral("__Secure-1PAPISID"));
    }
    return value;
}

bool YoutubeMusicParser::hasLoginCookies(const QHash<QString, QString>& cookies) {
    return !cookies.value(QStringLiteral("LOGIN_INFO")).isEmpty() &&
            (!cookies.value(QStringLiteral("SAPISID")).isEmpty() ||
                    !cookies.value(QStringLiteral("__Secure-3PAPISID")).isEmpty() ||
                    !cookies.value(QStringLiteral("__Secure-1PAPISID")).isEmpty());
}

QString YoutubeMusicParser::sapisidHashAuthorization(
        const QString& sapisid,
        const QString& origin,
        qint64 unixTimestamp) {
    const QString timestamp = QString::number(unixTimestamp);
    const QByteArray input =
            QStringLiteral("%1 %2 %3").arg(timestamp, sapisid, origin).toUtf8();
    const QByteArray hash =
            QCryptographicHash::hash(input, QCryptographicHash::Sha1).toHex();
    return QStringLiteral("SAPISIDHASH %1_%2").arg(timestamp, QString::fromLatin1(hash));
}

QString YoutubeMusicParser::sapisidHashesAuthorization(
        const QHash<QString, QString>& cookies,
        const QString& origin,
        qint64 unixTimestamp) {
    const QString timestamp = QString::number(unixTimestamp);
    QStringList authorizations;
    // scheme + cookie value pairs, ordered as in the original web client
    const QList<QPair<QString, QString>> schemes = {
            {QStringLiteral("SAPISIDHASH"), sapisid(cookies)},
            {QStringLiteral("SAPISID1PHASH"),
                    cookies.value(QStringLiteral("__Secure-1PAPISID"))},
            {QStringLiteral("SAPISID3PHASH"),
                    cookies.value(QStringLiteral("__Secure-3PAPISID"))},
    };
    for (const auto& scheme : schemes) {
        if (scheme.second.isEmpty()) {
            continue;
        }
        const QByteArray input =
                QStringLiteral("%1 %2 %3").arg(timestamp, scheme.second, origin).toUtf8();
        const QByteArray hash =
                QCryptographicHash::hash(input, QCryptographicHash::Sha1).toHex();
        authorizations.append(scheme.first +
                QStringLiteral(" %1_%2").arg(timestamp, QString::fromLatin1(hash)));
    }
    return authorizations.join(QStringLiteral(" "));
}
