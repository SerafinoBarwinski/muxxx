#pragma once

#include <QObject>
#include <QString>

#include "preferences/usersettings.h"

class QAbstractItemView;
class QModelIndex;

class YoutubeMusicTableModel;

// Handles track interactions on the shared track table for YouTube Music.
//
// Tracks that have not been downloaded into the cache cannot be used by
// Muxxx, which only plays local files. This filter adds handling for
// double-clicks, drag attempts and the context menu of tracks that are not
// downloaded yet. All other events and tracks are passed through to the
// view.
class YoutubeMusicTrackTableFilter final : public QObject {
    Q_OBJECT

  public:
    enum class TrackIntent {
        Download,
        LoadToNextDeck,
        LoadToPreviewDeck,
        LoadToSampler,
        AddToAutoDJBottom,
        AddToAutoDJTop,
    };

    explicit YoutubeMusicTrackTableFilter(
            QObject* parent, UserSettingsPointer pConfig);
    ~YoutubeMusicTrackTableFilter() override = default;

    // Installs the filter on the viewport of pView.
    void installOn(QAbstractItemView* pView);

    bool eventFilter(QObject* pObject, QEvent* pEvent) override;

  signals:
    // A not downloaded track should be downloaded into the cache and
    // then used, e.g. loaded into a deck.
    void trackActionRequested(
            const QString& videoId,
            const QString& title,
            TrackIntent intent);
    void openOnYouTubeRequested(const QString& videoId);
    void copyLinkRequested(const QString& videoId);
    void userMessageRequested(const QString& message);

  private:
    QAbstractItemView* m_pView = nullptr;
    const UserSettingsPointer m_pConfig;
};
