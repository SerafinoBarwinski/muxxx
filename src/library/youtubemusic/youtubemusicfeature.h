#pragma once

#include <QHash>
#include <QList>
#include <QPersistentModelIndex>
#include <QPoint>
#include <QString>
#include <QVariant>

#include "library/libraryfeature.h"
#include "library/treeitemmodel.h"
#include "library/youtubemusic/youtubemusictrack.h"
#include "library/youtubemusic/youtubemusictracktablefilter.h"
#include "util/parented_ptr.h"

class QAbstractItemView;
class WLibrary;
class WLibrarySidebar;
class WLibraryTextBrowser;

class YoutubeMusicService;
class YoutubeMusicTableModel;

// A library feature with tracks from YouTube Music. Tracks can be searched,
// the playlists and albums of the user's library can be browsed and tracks
// are downloaded into a local cache to be played.
class YoutubeMusicFeature : public LibraryFeature {
    Q_OBJECT

  public:
    YoutubeMusicFeature(Library* pLibrary, UserSettingsPointer pConfig);
    ~YoutubeMusicFeature() override;

    QVariant title() override;
    bool hasTrackTable() override {
        return true;
    }
    TreeItemModel* sidebarModel() const override;
    void bindLibraryWidget(WLibrary* pLibrary, KeyboardEventFilter* pKeyboard) override;
    void bindSidebarWidget(WLibrarySidebar* pSidebarWidget) override;

  public slots:
    void activate() override;
    void activateChild(const QModelIndex& index) override;
    void onRightClick(const QPoint& globalPos) override;
    void onRightClickChild(const QPoint& globalPos, const QModelIndex& index) override;
    void onLazyChildExpandation(const QModelIndex& index) override;

  private slots:
    void slotLogin();
    void slotLogout();
    void slotClearCache();
    void slotOpenYouTubeMusic();
    void slotLoginSucceeded(const QString& accountName);
    void slotLoggedOut();
    void slotLoginFailed(const QString& reason);
    void slotAuthenticationLost();
    void slotRequestFailed(const QString& reason);
    void slotPlaylistsLoaded(const YoutubeMusicPlaylistList& playlists);
    void slotAlbumsLoaded(const YoutubeMusicPlaylistList& albums);
    void slotPlaylistLoaded(
            const QString& browseId,
            const QString& title,
            const YoutubeMusicTrackList& tracks);
    void slotSearchFinished(const QString& query, const YoutubeMusicTrackList& tracks);
    void slotTrackCached(const QString& videoId);
    void slotTrackDownloadFailed(const QString& videoId, const QString& reason);
    void slotOpenOnYouTubeRequested(const QString& videoId);
    void slotCopyLinkRequested(const QString& videoId);
    void slotUserMessageRequested(const QString& message);

  private:
    enum class SidebarNode {
        Unknown,
        Search,
        Playlists,
        Albums,
        Playlist,
    };

    QString formatHomeView() const;
    void updateHomeView();
    void checkLoggedIn();
    SidebarNode nodeKind(const QModelIndex& index) const;
    QString nodeId(const QModelIndex& index) const;
    QString nodeTitle(const QModelIndex& index) const;
    QModelIndex findItemIndex(TreeItem* pItem) const;

    void requestPlaylists(const QModelIndex& parentIndex);
    void requestAlbums(const QModelIndex& parentIndex);

    void requestTrackForVideo(
            const QString& videoId,
            const QString& title,
            YoutubeMusicTrackTableFilter::TrackIntent intent);

    parented_ptr<TreeItemModel> m_pSidebarModel;
    parented_ptr<YoutubeMusicTableModel> m_pTrackModel;
    parented_ptr<YoutubeMusicTrackTableFilter> m_pTrackTableFilter;
    YoutubeMusicService* m_pService;

    TreeItem* m_pSearchItem = nullptr;
    TreeItem* m_pLikedMusicItem = nullptr;
    TreeItem* m_pPlaylistsItem = nullptr;
    TreeItem* m_pAlbumsItem = nullptr;

    WLibrary* m_pLibraryWidget = nullptr;
    WLibrarySidebar* m_pSidebarWidget = nullptr;
    WLibraryTextBrowser* m_pHomeView = nullptr;

    QPersistentModelIndex m_pendingPlaylistsIndex;
    QPersistentModelIndex m_pendingAlbumsIndex;
    bool m_playlistsLoaded = false;
    bool m_albumsLoaded = false;
    bool m_playlistsFetching = false;
    bool m_albumsFetching = false;

    QHash<QString, QList<int>> m_pendingIntents; // videoId -> intents
};
