#include "library/youtubemusic/youtubemusicclient.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <chrono>

#include "library/youtubemusic/youtubemusicparser.h"
#include "moc_youtubemusicclient.cpp"
#include "util/logger.h"

namespace {

const muxxx::Logger kLogger("YoutubeMusicClient");

// The API key is part of the YouTube Music web page and is not a secret.
const QString kApiKey = QStringLiteral("AIzaSyC9XL3ZjJddbfofhHe8rYGQ0dDnfEwQLgs");
const QByteArray kUserAgent =
        "Mozilla/5.0 (Windows NT 10.0; Win64; x64; rv:128.0) Gecko/20100101 "
        "Firefox/128.0";

constexpr int kRequestTimeoutMillis = 30000;

struct ClientProfile {
    YoutubeMusicClient::Client client;
    const char* host;
    int numericName;
    const char* name;
    const char* version;
    // User agent of the emulated device, nullptr uses the default one.
    const char* userAgent;
    bool usesApiKey;
    // Whether the client may receive cookies and authorization.
    bool supportsCookies;
};

// Client names and versions follow the defaults of yt-dlp.
constexpr ClientProfile kProfiles[] = {
        {YoutubeMusicClient::Client::WebMusic,
                "music.youtube.com",
                67,
                "WEB_REMIX",
                "1.20260707.12.00",
                nullptr,
                true,  // usesApiKey
                true}, // supportsCookies
        {YoutubeMusicClient::Client::VisionOS,
                "www.youtube.com",
                101,
                "VISIONOS",
                "1.02",
                "Mozilla/5.0 (Macintosh; Intel Mac OS X 15_7_3) "
                "AppleWebKit/605.1.15 (KHTML, like Gecko) Version/26.0 "
                "Safari/605.1.15",
                false,  // usesApiKey
                false}, // supportsCookies
        {YoutubeMusicClient::Client::TvDowngraded,
                "www.youtube.com",
                7,
                "TVHTML5",
                "5.20260707",
                "Mozilla/5.0 (ChromiumStylePlatform) Cobalt/Version",
                false, // usesApiKey
                true}, // supportsCookies
        {YoutubeMusicClient::Client::Tv,
                "www.youtube.com",
                7,
                "TVHTML5",
                "7.20260707.07.00",
                "Mozilla/5.0 (ChromiumStylePlatform) "
                "Cobalt/25.lts.30.1034943-gold (unlike Gecko), "
                "Unknown_TV_Unknown_0/Unknown (Unknown, Unknown)",
                false, // usesApiKey
                true}, // supportsCookies
        // Only H.264 and MP4 audio formats are available with this client.
        {YoutubeMusicClient::Client::IosProducer,
                "www.youtube.com",
                92,
                "IOS_PRODUCER",
                "0.147.945",
                "com.google.ios.youtubeproducer/0.147.945 "
                "(iPhone16,2; U; CPU iOS 18_3_2 like Mac OS X;)",
                false,  // usesApiKey
                false}, // supportsCookies
};

const ClientProfile& profileFor(YoutubeMusicClient::Client client) {
    for (const ClientProfile& profile : kProfiles) {
        if (profile.client == client) {
            return profile;
        }
    }
    return kProfiles[0];
}

QString originFor(const ClientProfile& profile) {
    return QStringLiteral("https://") + QString::fromLatin1(profile.host);
}

QByteArray userAgentFor(const ClientProfile& profile) {
    if (profile.userAgent) {
        return QByteArray(profile.userAgent);
    }
    return kUserAgent;
}

QJsonObject buildContext(const ClientProfile& profile, const QString& visitorData) {
    QJsonObject client;
    client.insert(QStringLiteral("clientName"), QString::fromLatin1(profile.name));
    client.insert(QStringLiteral("clientVersion"), QString::fromLatin1(profile.version));
    client.insert(QStringLiteral("hl"), QStringLiteral("en"));
    if (profile.userAgent) {
        client.insert(QStringLiteral("userAgent"), QString::fromLatin1(profile.userAgent));
    }
    if (profile.client == YoutubeMusicClient::Client::VisionOS) {
        client.insert(QStringLiteral("deviceMake"), QStringLiteral("Apple"));
        client.insert(QStringLiteral("deviceModel"), QStringLiteral("RealityDevice17,1"));
        client.insert(QStringLiteral("osName"), QStringLiteral("visionOS"));
        client.insert(QStringLiteral("osVersion"), QStringLiteral("26.5.23O471"));
    }
    if (profile.client == YoutubeMusicClient::Client::IosProducer) {
        client.insert(QStringLiteral("deviceMake"), QStringLiteral("Apple"));
        client.insert(QStringLiteral("deviceModel"), QStringLiteral("iPhone16,2"));
        client.insert(QStringLiteral("osName"), QStringLiteral("iPhone"));
        client.insert(QStringLiteral("osVersion"), QStringLiteral("18.3.2.22D82"));
    }
    if (!visitorData.isEmpty()) {
        client.insert(QStringLiteral("visitorData"), visitorData);
    }
    QJsonObject user;
    user.insert(QStringLiteral("enableSafetyMode"), false);
    QJsonObject context;
    context.insert(QStringLiteral("client"), client);
    context.insert(QStringLiteral("user"), user);
    return context;
}

void setTransferTimeout(QNetworkRequest* request, int timeoutMillis) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 7, 0)
    request->setTransferTimeout(std::chrono::milliseconds(timeoutMillis));
#else
    request->setTransferTimeout(timeoutMillis);
#endif
}

} // namespace

YoutubeMusicClient::YoutubeMusicClient(QObject* parent)
        : QObject(parent),
          m_pNetworkAccessManager(new QNetworkAccessManager(this)) {
}

YoutubeMusicClient::~YoutubeMusicClient() {
    // Pending replies must not invoke their callbacks while this object
    // is destroyed.
    for (QNetworkReply* reply : std::as_const(m_pendingReplies)) {
        disconnect(reply, nullptr, this, nullptr);
        reply->abort();
        reply->deleteLater();
    }
    m_pendingReplies.clear();
}

void YoutubeMusicClient::setCookies(const QHash<QString, QString>& cookies) {
    m_cookies = cookies;
}

const QHash<QString, QString>& YoutubeMusicClient::cookies() const {
    return m_cookies;
}

QNetworkRequest YoutubeMusicClient::buildRequest(
        const QString& host,
        const QUrl& url,
        bool sendCookies) const {
    QNetworkRequest request(url);
    request.setRawHeader("Content-Type", "application/json");
    request.setRawHeader("Accept", "*/*");
    request.setRawHeader("User-Agent", kUserAgent);
    const QString origin = QStringLiteral("https://") + host;
    request.setRawHeader("Origin", origin.toUtf8());
    const QString visitorData = m_visitorDataByHost.value(host);
    if (!visitorData.isEmpty()) {
        request.setRawHeader("X-Goog-Visitor-Id", visitorData.toUtf8());
    }
    if (!m_cookies.isEmpty() && sendCookies) {
        request.setRawHeader("Cookie",
                YoutubeMusicParser::cookieRequestHeader(m_cookies).toUtf8());
        const QString authorization = YoutubeMusicParser::sapisidHashesAuthorization(
                m_cookies, origin, QDateTime::currentSecsSinceEpoch());
        if (!authorization.isEmpty()) {
            request.setRawHeader("Authorization", authorization.toUtf8());
            request.setRawHeader("X-Origin", origin.toUtf8());
        }
        request.setRawHeader("X-Goog-AuthUser", "0");
        request.setRawHeader("X-Youtube-Bootstrap-Logged-In", "true");
    }
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
            QNetworkRequest::NoLessSafeRedirectPolicy);
    setTransferTimeout(&request, kRequestTimeoutMillis);
    return request;
}

void YoutubeMusicClient::post(
        Client client,
        const QString& endpoint,
        const QJsonObject& body,
        Callback callback) {
    const ClientProfile& profile = profileFor(client);
    const QString host = QString::fromLatin1(profile.host);
    QUrl url(originFor(profile) + QStringLiteral("/youtubei/v1/") + endpoint);
    QUrlQuery query;
    query.addQueryItem(QStringLiteral("prettyPrint"), QStringLiteral("false"));
    if (profile.usesApiKey) {
        query.addQueryItem(QStringLiteral("key"), kApiKey);
    }
    url.setQuery(query);

    QJsonObject requestBody = body;
    requestBody.insert(QStringLiteral("context"),
            buildContext(profile, m_visitorDataByHost.value(host)));
    const QByteArray data = QJsonDocument(requestBody).toJson(QJsonDocument::Compact);

    QNetworkRequest request = buildRequest(host, url, profile.supportsCookies);
    request.setRawHeader("User-Agent", userAgentFor(profile));
    request.setRawHeader("X-YouTube-Client-Name",
            QByteArray::number(profile.numericName));
    request.setRawHeader("X-YouTube-Client-Version", QByteArray(profile.version));
    if (kLogger.debugEnabled()) {
        kLogger.debug() << "Sending" << profile.name << "request" << endpoint;
    }

    QNetworkReply* reply = m_pNetworkAccessManager->post(request, data);
    m_pendingReplies.insert(reply);
    connect(reply, &QNetworkReply::finished, this, [this, reply, callback = std::move(callback)] {
        handleReply(reply, callback);
    });
}

QNetworkRequest YoutubeMusicClient::mediaRequest(const QUrl& url) const {
    QNetworkRequest request(url);
    request.setRawHeader("Accept", "*/*");
    request.setRawHeader("User-Agent", kUserAgent);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
            QNetworkRequest::NoLessSafeRedirectPolicy);
    // Abort a download that stalls for a minute.
    setTransferTimeout(&request, 60000);
    return request;
}

QNetworkReply* YoutubeMusicClient::get(const QNetworkRequest& request) {
    return m_pNetworkAccessManager->get(request);
}

void YoutubeMusicClient::handleReply(QNetworkReply* reply, const Callback& callback) {
    m_pendingReplies.remove(reply);

    Response response;
    response.statusCode =
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString host = reply->url().host();
    const QByteArray data = reply->readAll();
    const QNetworkReply::NetworkError error = reply->error();
    const QString errorString = reply->errorString();
    reply->deleteLater();
    if (error != QNetworkReply::NoError) {
        response.errorMessage = errorString;
    }

    if (!data.isEmpty()) {
        QJsonParseError parseError;
        const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
        if (document.isObject()) {
            response.json = document.object();
        } else if (response.errorMessage.isEmpty()) {
            response.errorMessage =
                    QStringLiteral("Invalid response: ") + parseError.errorString();
        }
    } else if (response.errorMessage.isEmpty()) {
        response.errorMessage = QStringLiteral("Empty response");
    }

    const QString visitorData =
            response.json.value(QStringLiteral("responseContext"))
                    .toObject()
                    .value(QStringLiteral("visitorData"))
                    .toString();
    if (!visitorData.isEmpty()) {
        m_visitorDataByHost.insert(host, visitorData);
    }

    // YouTube reports most errors in a JSON object.
    const QJsonObject errorObject = response.json.value(QStringLiteral("error")).toObject();
    if (!errorObject.isEmpty()) {
        response.errorStatus = errorObject.value(QStringLiteral("status")).toString();
        const QString message = errorObject.value(QStringLiteral("message")).toString();
        if (!message.isEmpty()) {
            response.errorMessage = message;
        }
    }
    if (!response.isSuccess() && kLogger.debugEnabled()) {
        kLogger.debug()
                << "Request failed with"
                << response.statusCode
                << response.errorMessage;
    }
    if (callback) {
        callback(response);
    }
}
