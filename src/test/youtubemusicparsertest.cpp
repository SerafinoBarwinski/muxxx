#include <gtest/gtest.h>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStringList>

#include "library/youtubemusic/youtubemusicparser.h"

namespace {

QJsonObject runsText(const QString& text) {
    QJsonArray runs;
    QJsonObject run;
    run.insert(QStringLiteral("text"), text);
    runs.append(run);
    QJsonObject textObject;
    textObject.insert(QStringLiteral("runs"), runs);
    return textObject;
}

QJsonObject listItem(const QString& videoId, const QString& title) {
    QJsonObject watchEndpoint;
    watchEndpoint.insert(QStringLiteral("videoId"), videoId);
    QJsonObject playNavigationEndpoint;
    playNavigationEndpoint.insert(QStringLiteral("watchEndpoint"), watchEndpoint);
    QJsonObject playButtonRenderer;
    playButtonRenderer.insert(QStringLiteral("playNavigationEndpoint"), playNavigationEndpoint);
    QJsonObject content;
    content.insert(QStringLiteral("musicPlayButtonRenderer"), playButtonRenderer);
    QJsonObject thumbnailOverlayRenderer;
    thumbnailOverlayRenderer.insert(QStringLiteral("content"), content);
    QJsonObject overlay;
    overlay.insert(QStringLiteral("musicItemThumbnailOverlayRenderer"), thumbnailOverlayRenderer);

    QJsonArray titleRuns;
    QJsonObject titleRun;
    titleRun.insert(QStringLiteral("text"), title);
    QJsonObject titleWatchEndpoint;
    titleWatchEndpoint.insert(QStringLiteral("videoId"), videoId);
    QJsonObject titleNavigationEndpoint;
    titleNavigationEndpoint.insert(QStringLiteral("watchEndpoint"), titleWatchEndpoint);
    titleRun.insert(QStringLiteral("navigationEndpoint"), titleNavigationEndpoint);
    titleRuns.append(titleRun);
    QJsonObject titleText;
    titleText.insert(QStringLiteral("runs"), titleRuns);
    QJsonObject titleColumnRenderer;
    titleColumnRenderer.insert(QStringLiteral("text"), titleText);
    QJsonObject titleColumn;
    titleColumn.insert(
            QStringLiteral("musicResponsiveListItemFlexColumnRenderer"),
            titleColumnRenderer);
    QJsonArray flexColumns;
    flexColumns.append(titleColumn);

    QJsonObject item;
    item.insert(QStringLiteral("overlay"), overlay);
    item.insert(QStringLiteral("flexColumns"), flexColumns);
    item.insert(QStringLiteral("playlistItemData"),
            QJsonObject{{QStringLiteral("videoId"), videoId}});
    return item;
}

} // namespace

TEST(YoutubeMusicParserTest, SapisidHashKnownVector) {
    // Verified against an independent SHA-1 implementation.
    const QString expected =
            QStringLiteral("SAPISIDHASH 1700000000_1c53e55e272c24f27426b7ed8959e935454f60ea");
    EXPECT_EQ(expected,
            YoutubeMusicParser::sapisidHashAuthorization(
                    QStringLiteral("abcdef"),
                    QStringLiteral("https://music.youtube.com"),
                    1700000000));
}

TEST(YoutubeMusicParserTest, ParseCookieHeader) {
    const QHash<QString, QString> cookies = YoutubeMusicParser::parseCookieHeader(
            QStringLiteral("a=1; b=2; a=3;\nCookie: c=4; d=5"));
    EXPECT_EQ(QStringLiteral("3"), cookies.value(QStringLiteral("a")));
    EXPECT_EQ(QStringLiteral("2"), cookies.value(QStringLiteral("b")));
    EXPECT_EQ(QStringLiteral("4"), cookies.value(QStringLiteral("c")));
    EXPECT_EQ(QStringLiteral("5"), cookies.value(QStringLiteral("d")));
    EXPECT_EQ(4, cookies.size()); // a, b, c, d
}

TEST(YoutubeMusicParserTest, ParseCookieHeaderEmpty) {
    EXPECT_TRUE(YoutubeMusicParser::parseCookieHeader(QString()).isEmpty());
    EXPECT_TRUE(YoutubeMusicParser::parseCookieHeader(
            QStringLiteral("no pairs here"))
                    .isEmpty());
}

TEST(YoutubeMusicParserTest, ParseNetscapeCookies) {
    const QString fileContents = QStringLiteral(
            "# Netscape HTTP Cookie File\n"
            ".youtube.com\tTRUE\t/\tTRUE\t1893456000\tSAPISID\tabc123\n"
            "music.youtube.com\tFALSE\t/\tTRUE\t1893456000\tLOGIN_INFO\txyz\n"
            "#HttpOnly_.youtube.com\tTRUE\t/\tTRUE\t1893456000\tSID\tsidvalue\n"
            ".google.com\tTRUE\t/\tTRUE\t1893456000\tSID\tnot-youtube\n"
            ".youtube.com\tTRUE\t/\tTRUE\t1000000000\tOLD\texpired\n"
            ".youtube.com\tTRUE\t/\tTRUE\t1893456000\tEMPTY\t\n");
    const QHash<QString, QString> cookies =
            YoutubeMusicParser::parseNetscapeCookies(fileContents);
    EXPECT_EQ(QStringLiteral("abc123"), cookies.value(QStringLiteral("SAPISID")));
    EXPECT_EQ(QStringLiteral("xyz"), cookies.value(QStringLiteral("LOGIN_INFO")));
    EXPECT_EQ(QStringLiteral("sidvalue"), cookies.value(QStringLiteral("SID")));
    EXPECT_FALSE(cookies.contains(QStringLiteral("OLD")));
    EXPECT_FALSE(cookies.contains(QStringLiteral("EMPTY")));
    EXPECT_FALSE(cookies.value(QStringLiteral("SID")).isEmpty());
}

TEST(YoutubeMusicParserTest, HasLoginCookies) {
    QHash<QString, QString> cookies;
    EXPECT_FALSE(YoutubeMusicParser::hasLoginCookies(cookies));
    cookies.insert(QStringLiteral("SAPISID"), QStringLiteral("x"));
    EXPECT_FALSE(YoutubeMusicParser::hasLoginCookies(cookies));
    cookies.insert(QStringLiteral("LOGIN_INFO"), QStringLiteral("x"));
    EXPECT_TRUE(YoutubeMusicParser::hasLoginCookies(cookies));
}

TEST(YoutubeMusicParserTest, CookieRequestHeader) {
    QHash<QString, QString> cookies;
    cookies.insert(QStringLiteral("ZLAST"), QStringLiteral("1"));
    cookies.insert(QStringLiteral("SAPISID"), QStringLiteral("2"));
    cookies.insert(QStringLiteral("ALAST"), QStringLiteral("3"));
    const QString header = YoutubeMusicParser::cookieRequestHeader(cookies);
    EXPECT_TRUE(header.contains(QStringLiteral("SAPISID=2")));
    EXPECT_TRUE(header.contains(QStringLiteral("ZLAST=1")));
    EXPECT_TRUE(header.contains(QStringLiteral("ALAST=3")));
    // SAPISID comes first, remaining cookies follow in alphabetical order.
    EXPECT_TRUE(header.startsWith(QStringLiteral("SAPISID=2; ALAST=3; ZLAST=1")));
}

TEST(YoutubeMusicParserTest, ParseSearchResultsSynthetic) {
    QJsonObject artistBrowseEndpoint;
    artistBrowseEndpoint.insert(QStringLiteral("browseId"), QStringLiteral("UC123"));
    QJsonObject browseEndpointContextMusicConfig;
    browseEndpointContextMusicConfig.insert(
            QStringLiteral("pageType"), QStringLiteral("MUSIC_PAGE_TYPE_ARTIST"));
    QJsonObject browseEndpointContextSupportedConfigs;
    browseEndpointContextSupportedConfigs.insert(
            QStringLiteral("browseEndpointContextMusicConfig"), browseEndpointContextMusicConfig);
    artistBrowseEndpoint.insert(QStringLiteral("browseEndpointContextSupportedConfigs"),
            browseEndpointContextSupportedConfigs);
    QJsonObject artistNavigationEndpoint;
    artistNavigationEndpoint.insert(QStringLiteral("browseEndpoint"), artistBrowseEndpoint);
    QJsonArray artistRuns;
    QJsonObject artistRun;
    artistRun.insert(QStringLiteral("text"), QStringLiteral("Daft Punk"));
    artistRun.insert(QStringLiteral("navigationEndpoint"), artistNavigationEndpoint);
    artistRuns.append(artistRun);
    QJsonObject artistText;
    artistText.insert(QStringLiteral("runs"), artistRuns);
    QJsonObject artistColumnRenderer;
    artistColumnRenderer.insert(QStringLiteral("text"), artistText);
    QJsonObject artistColumn;
    artistColumn.insert(
            QStringLiteral("musicResponsiveListItemFlexColumnRenderer"),
            artistColumnRenderer);

    QJsonArray artistFixedTextRuns;
    QJsonObject durationRun;
    durationRun.insert(QStringLiteral("text"), QStringLiteral("4:12"));
    artistFixedTextRuns.append(durationRun);
    QJsonObject durationText;
    durationText.insert(QStringLiteral("runs"), artistFixedTextRuns);
    QJsonObject durationColumnRenderer;
    durationColumnRenderer.insert(QStringLiteral("text"), durationText);
    QJsonObject durationColumn;
    durationColumn.insert(
            QStringLiteral("musicResponsiveListItemFixedColumnRenderer"),
            durationColumnRenderer);

    QJsonObject item = listItem(QStringLiteral("Jb6gcoR266U"), QStringLiteral("Around the World"));
    QJsonArray flexColumns = item.value(QStringLiteral("flexColumns")).toArray();
    flexColumns.append(artistColumn);
    item.insert(QStringLiteral("flexColumns"), flexColumns);
    QJsonArray fixedColumns;
    fixedColumns.append(durationColumn);
    item.insert(QStringLiteral("fixedColumns"), fixedColumns);

    QJsonArray items;
    QJsonObject itemWrapper;
    itemWrapper.insert(QStringLiteral("musicResponsiveListItemRenderer"), item);
    items.append(itemWrapper);
    QJsonArray itemSectionContents;
    itemSectionContents.append(items.first());
    QJsonObject itemSectionRenderer;
    itemSectionRenderer.insert(QStringLiteral("contents"), items);
    QJsonArray sections;
    QJsonObject section;
    section.insert(QStringLiteral("itemSectionRenderer"), itemSectionRenderer);
    sections.append(section);

    QJsonObject sectionListRenderer;
    sectionListRenderer.insert(QStringLiteral("contents"), sections);
    QJsonObject tabRenderer;
    tabRenderer.insert(QStringLiteral("content"),
            QJsonObject{{QStringLiteral("sectionListRenderer"),
                    sectionListRenderer}});
    QJsonObject tab;
    tab.insert(QStringLiteral("tabRenderer"), tabRenderer);
    tab.insert(QStringLiteral("selected"), true);
    QJsonArray tabs;
    tabs.append(tab);
    QJsonObject tabbedSearchResultsRenderer;
    tabbedSearchResultsRenderer.insert(QStringLiteral("tabs"), tabs);
    QJsonObject contents;
    contents.insert(QStringLiteral("tabbedSearchResultsRenderer"), tabbedSearchResultsRenderer);
    QJsonObject response;
    response.insert(QStringLiteral("contents"), contents);

    const YoutubeMusicTrackList tracks = YoutubeMusicParser::parseSearchResults(response);
    ASSERT_EQ(1, tracks.size());
    const YoutubeMusicTrack& track = tracks.first();
    EXPECT_EQ(QStringLiteral("Jb6gcoR266U"), track.videoId);
    EXPECT_EQ(QStringLiteral("Around the World"), track.title);
    EXPECT_EQ(QStringLiteral("Daft Punk"), track.artist);
    EXPECT_DOUBLE_EQ(252.0, track.durationSeconds);
}

TEST(YoutubeMusicParserTest, ParsePlaylistItems) {
    QJsonArray items;
    QJsonObject first = listItem(QStringLiteral("AAAAAAAAAAA"), QStringLiteral("First"));
    QJsonObject second = listItem(QStringLiteral("BBBBBBBBBBB"), QStringLiteral("Second"));
    QJsonObject firstWrapper;
    firstWrapper.insert(QStringLiteral("musicResponsiveListItemRenderer"), first);
    QJsonObject secondWrapper;
    secondWrapper.insert(QStringLiteral("musicResponsiveListItemRenderer"), second);
    items.append(firstWrapper);
    items.append(secondWrapper);
    QJsonObject continuationCommand;
    continuationCommand.insert(QStringLiteral("token"), QStringLiteral("MORE_TOKEN"));
    QJsonObject continuationEndpoint;
    continuationEndpoint.insert(QStringLiteral("continuationCommand"), continuationCommand);
    QJsonObject continuationRenderer;
    continuationRenderer.insert(QStringLiteral("continuationEndpoint"), continuationEndpoint);
    QJsonObject continuation;
    continuation.insert(QStringLiteral("continuationItemRenderer"), continuationRenderer);
    items.append(continuation);

    const YoutubeMusicTrackList tracks = YoutubeMusicParser::parseListItems(items);
    EXPECT_EQ(2, tracks.size());
    EXPECT_EQ(QStringLiteral("MORE_TOKEN"), YoutubeMusicParser::parseContinuationToken(items));
}

TEST(YoutubeMusicParserTest, FindTrackShelfAndTitle) {
    QJsonObject shelf;
    shelf.insert(QStringLiteral("contents"), QJsonArray());
    QJsonArray shelves;
    QJsonObject shelfWrapper;
    shelfWrapper.insert(QStringLiteral("musicPlaylistShelfRenderer"), shelf);
    shelves.append(shelfWrapper);
    QJsonObject response;
    QJsonObject secondarySectionListRenderer;
    secondarySectionListRenderer.insert(QStringLiteral("contents"), shelves);
    QJsonObject secondaryContents;
    secondaryContents.insert(QStringLiteral("sectionListRenderer"), secondarySectionListRenderer);
    QJsonObject twoColumn;
    twoColumn.insert(QStringLiteral("secondaryContents"), secondaryContents);
    QJsonObject contents;
    contents.insert(QStringLiteral("twoColumnBrowseResultsRenderer"), twoColumn);
    response.insert(QStringLiteral("contents"), contents);

    const QJsonObject foundShelf = YoutubeMusicParser::findTrackShelf(response);
    EXPECT_TRUE(foundShelf.contains(QStringLiteral("contents")));
}

TEST(YoutubeMusicParserTest, ParseAudioStreamSelectsPreferredItag) {
    QJsonArray formats;
    formats.append(QJsonObject{
            {QStringLiteral("itag"), 249},
            {QStringLiteral("mimeType"), QStringLiteral("audio/webm; codecs=\"opus\"")},
            {QStringLiteral("url"), QStringLiteral("https://example.com/249")},
            {QStringLiteral("contentLength"), QStringLiteral("12345")}});
    formats.append(QJsonObject{
            {QStringLiteral("itag"), 141}, // premium only, not in the list
            {QStringLiteral("mimeType"), QStringLiteral("audio/mp4")},
            {QStringLiteral("url"), QStringLiteral("https://example.com/141")}});
    formats.append(QJsonObject{
            {QStringLiteral("itag"), 140},
            {QStringLiteral("mimeType"), QStringLiteral("audio/mp4; codecs=\"mp4a.40.2\"")},
            {QStringLiteral("url"), QStringLiteral("https://example.com/140")},
            {QStringLiteral("contentLength"), QStringLiteral("9999")}});
    formats.append(QJsonObject{
            {QStringLiteral("itag"), 137},
            {QStringLiteral("mimeType"), QStringLiteral("video/mp4")},
            {QStringLiteral("url"), QStringLiteral("https://example.com/137")}});
    QJsonObject playerResponse;
    playerResponse.insert(QStringLiteral("playabilityStatus"),
            QJsonObject{{QStringLiteral("status"), QStringLiteral("OK")}});
    playerResponse.insert(QStringLiteral("streamingData"),
            QJsonObject{{QStringLiteral("adaptiveFormats"), formats}});
    playerResponse.insert(QStringLiteral("videoDetails"),
            QJsonObject{{QStringLiteral("lengthSeconds"), QStringLiteral("245")}});

    const YoutubeMusicStream stream =
            YoutubeMusicParser::parseAudioStream(playerResponse, {140, 139});
    ASSERT_TRUE(stream.hasUrl());
    EXPECT_EQ(140, stream.itag);
    EXPECT_EQ(QStringLiteral("https://example.com/140"), stream.url);
    EXPECT_EQ(9999, stream.contentLength);
    EXPECT_DOUBLE_EQ(245.0, stream.durationSeconds);
}

TEST(YoutubeMusicParserTest, ParseAudioStreamRejectsCipherAndSkipsOthers) {
    QJsonArray formats;
    formats.append(QJsonObject{
            {QStringLiteral("itag"), 140},
            {QStringLiteral("mimeType"), QStringLiteral("audio/mp4")},
            {QStringLiteral("signatureCipher"), QStringLiteral("s=...&url=...")}});
    formats.append(QJsonObject{
            {QStringLiteral("itag"), 141}, // not in preferredItags
            {QStringLiteral("mimeType"), QStringLiteral("audio/mp4")},
            {QStringLiteral("url"), QStringLiteral("https://example.com/141")}});
    QJsonObject playerResponse;
    playerResponse.insert(QStringLiteral("playabilityStatus"),
            QJsonObject{{QStringLiteral("status"), QStringLiteral("OK")}});
    playerResponse.insert(QStringLiteral("streamingData"),
            QJsonObject{{QStringLiteral("adaptiveFormats"), formats}});

    const YoutubeMusicStream stream =
            YoutubeMusicParser::parseAudioStream(playerResponse, {140, 139});
    EXPECT_FALSE(stream.hasUrl());
}

TEST(YoutubeMusicParserTest, ParseAudioStreamNotPlayable) {
    QJsonObject playerResponse;
    playerResponse.insert(QStringLiteral("playabilityStatus"),
            QJsonObject{{QStringLiteral("status"), QStringLiteral("LOGIN_REQUIRED")},
                    {QStringLiteral("reason"), QStringLiteral("Sign in to confirm")}});
    const YoutubeMusicStream stream =
            YoutubeMusicParser::parseAudioStream(playerResponse, {140});
    EXPECT_FALSE(stream.hasUrl());
    EXPECT_EQ(QStringLiteral("LOGIN_REQUIRED"), stream.playabilityStatus);
    EXPECT_EQ(QStringLiteral("Sign in to confirm"), stream.playabilityReason);
}

TEST(YoutubeMusicParserTest, ParseAccountName) {
    QJsonObject activeAccountHeaderRenderer;
    activeAccountHeaderRenderer.insert(QStringLiteral("accountName"),
            runsText(QStringLiteral("Sample User")));
    QJsonObject header;
    header.insert(QStringLiteral("activeAccountHeaderRenderer"), activeAccountHeaderRenderer);
    QJsonObject multiPageMenuRenderer;
    multiPageMenuRenderer.insert(QStringLiteral("header"), header);
    QJsonObject popup;
    popup.insert(QStringLiteral("multiPageMenuRenderer"), multiPageMenuRenderer);
    QJsonObject openPopupAction;
    openPopupAction.insert(QStringLiteral("popup"), popup);
    QJsonArray actions;
    QJsonObject action;
    action.insert(QStringLiteral("openPopupAction"), openPopupAction);
    actions.append(action);
    QJsonObject response;
    response.insert(QStringLiteral("actions"), actions);
    EXPECT_EQ(QStringLiteral("Sample User"), YoutubeMusicParser::parseAccountName(response));
}

TEST(YoutubeMusicParserTest, TextOf) {
    EXPECT_EQ(QStringLiteral("simple"), YoutubeMusicParser::textOf(QStringLiteral("simple")));
    QJsonObject simpleText;
    simpleText.insert(QStringLiteral("simpleText"), QStringLiteral("hello"));
    EXPECT_EQ(QStringLiteral("hello"), YoutubeMusicParser::textOf(simpleText));
    EXPECT_EQ(QStringLiteral("ab"), YoutubeMusicParser::textOf([] {
        QJsonArray runs;
        QJsonObject a;
        a.insert(QStringLiteral("text"), QStringLiteral("a"));
        QJsonObject b;
        b.insert(QStringLiteral("text"), QStringLiteral("b"));
        runs.append(a);
        runs.append(b);
        QJsonObject object;
        object.insert(QStringLiteral("runs"), runs);
        return object;
    }()));
}
