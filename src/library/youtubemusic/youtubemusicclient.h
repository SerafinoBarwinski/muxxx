#pragma once

#include <QHash>
#include <QJsonObject>
#include <QObject>
#include <QSet>
#include <QString>
#include <QUrl>
#include <functional>

class QNetworkAccessManager;
class QNetworkReply;
class QNetworkRequest;

// Sends requests to YouTube's InnerTube API, the interface that the YouTube
// and YouTube Music web pages use as well.
class YoutubeMusicClient : public QObject {
    Q_OBJECT

  public:
    // Clients that can be emulated for a request. YouTube serves different
    // responses depending on the client, so some requests are repeated with
    // another client until one of them succeeds.
    enum class Client {
        // The YouTube Music web client, used for the library, playlists
        // and search.
        WebMusic,
        // Clients that may provide direct stream URLs without running the
        // player script of the website.
        VisionOS,
        TvDowngraded,
        Tv,
        // Streams uploaded through the producer API, served with direct
        // URLs.
        IosProducer,
    };

    // Parsed result of a request.
    struct Response {
        QJsonObject json;
        int statusCode = 0;
        // Network error or reason why the response could not be read.
        QString errorMessage;
        // Status name that YouTube reports in error responses, e.g.
        // "UNAUTHENTICATED".
        QString errorStatus;

        bool isSuccess() const {
            return errorMessage.isEmpty() && statusCode >= 200 && statusCode < 300 &&
                    !json.isEmpty();
        }
    };

    typedef std::function<void(const Response&)> Callback;

    explicit YoutubeMusicClient(QObject* parent = nullptr);
    ~YoutubeMusicClient() override;

    // Cookies of a signed in YouTube session. Without cookies all requests
    // are anonymous and only public content is available.
    void setCookies(const QHash<QString, QString>& cookies);
    const QHash<QString, QString>& cookies() const;

    // Sends a POST request to an endpoint (e.g. "browse" or "search") and
    // invokes the callback with the response. The body is completed with the
    // context of the client. The request is anonymous if no cookies are set.
    void post(
            Client client,
            const QString& endpoint,
            const QJsonObject& body,
            Callback callback);

    // Request for downloading a media file, e.g. a stream or a thumbnail.
    QNetworkRequest mediaRequest(const QUrl& url) const;
    QNetworkReply* get(const QNetworkRequest& request);

  private:
    QNetworkRequest buildRequest(
            const QString& host,
            const QUrl& url,
            bool sendCookies) const;

    void handleReply(QNetworkReply* reply, const Callback& callback);

    QNetworkAccessManager* const m_pNetworkAccessManager;
    QHash<QString, QString> m_cookies;
    // Visitor data that YouTube assigned to the session, per host.
    QHash<QString, QString> m_visitorDataByHost;
    QSet<QNetworkReply*> m_pendingReplies;
};
