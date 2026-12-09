#include "library/youtubemusic/youtubemusicfeature.h"

#include <QAction>
#include <QClipboard>
#include <QCursor>
#include <QDesktopServices>
#include <QGuiApplication>
#include <QIcon>
#include <QMenu>
#include <QToolTip>

#include "library/dao/playlistdao.h"
#include "library/library.h"
#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "library/treeitem.h"
#include "library/youtubemusic/youtubemusiclogindialog.h"
#include "library/youtubemusic/youtubemusicservice.h"
#include "library/youtubemusic/youtubemusictablemodel.h"
#include "mixer/playermanager.h"
#include "moc_youtubemusicfeature.cpp"
#include "sources/soundsourceproxy.h"
#include "track/track.h"
#include "widget/wlibrary.h"
#include "widget/wlibrarysidebar.h"
#include "widget/wlibrarytextbrowser.h"
#include "widget/wtracktableview.h"

namespace {

const QString kViewName = QStringLiteral("YOUTUBEMUSIC_HOME");
const QString kIconFeature = QStringLiteral("youtubemusic");
const QString kIconPlaylist = QStringLiteral(":/images/library/ic_library_playlist.svg");
const QString kIconSearch = QStringLiteral(":/images/library/ic_library_prepare.svg");
const QString kIconAlbum = QStringLiteral(":/images/library/ic_library_tracks.svg");

// Keys of the sidebar items. The value of an item is a list of
// kind, id, title.
const QString kKindSearch = QStringLiteral("search");
const QString kKindPlaylists = QStringLiteral("playlists");
const QString kKindAlbums = QStringLiteral("albums");
const QString kKindPlaylist = QStringLiteral("playlist");

const QString kSearchListKey = QStringLiteral("search");

const QString kLikedMusicBrowseId = QStringLiteral("VLLM");

QString link(const QString& href, const QString& text) {
    return QStringLiteral("<a style=\"color:#0496FF;\" href=\"%1\">%2</a>")
            .arg(href, text.toHtmlEscaped());
}

} // namespace

YoutubeMusicFeature::YoutubeMusicFeature(
        Library* pLibrary,
        UserSettingsPointer pConfig)
        : LibraryFeature(pLibrary, pConfig, kIconFeature),
          m_pSidebarModel(make_parented<TreeItemModel>(this)),
          m_pTrackTableFilter(make_parented<YoutubeMusicTrackTableFilter>(
                  this, pConfig)) {
    m_pService = new YoutubeMusicService(
            pConfig, pLibrary->trackCollectionManager(), this);
    m_pTrackModel = make_parented<YoutubeMusicTableModel>(
            this, pLibrary->trackCollectionManager(), m_pService);

    // Sidebar
    std::unique_ptr<TreeItem> pRoot = TreeItem::newRoot(this);
    m_pSearchItem = pRoot->appendChild(tr("Search"),
            QVariantList{kKindSearch, QString(), tr("Search")});
    m_pSearchItem->setIcon(QIcon(kIconSearch));
    m_pLikedMusicItem = pRoot->appendChild(tr("Liked Music"),
            QVariantList{kKindPlaylist, kLikedMusicBrowseId, tr("Liked Music")});
    m_pLikedMusicItem->setIcon(QIcon(kIconPlaylist));
    m_pPlaylistsItem = pRoot->appendChild(tr("Playlists"),
            QVariantList{kKindPlaylists, QString(), tr("Playlists")});
    m_pPlaylistsItem->setIcon(QIcon(kIconPlaylist));
    m_pAlbumsItem = pRoot->appendChild(tr("Albums"),
            QVariantList{kKindAlbums, QString(), tr("Albums")});
    m_pAlbumsItem->setIcon(QIcon(kIconAlbum));
    m_pSidebarModel->setRootItem(std::move(pRoot));

    // Service
    connect(m_pService,
            &YoutubeMusicService::loginSucceeded,
            this,
            &YoutubeMusicFeature::slotLoginSucceeded);
    connect(m_pService,
            &YoutubeMusicService::loginFailed,
            this,
            &YoutubeMusicFeature::slotLoginFailed);
    connect(m_pService,
            &YoutubeMusicService::loggedOut,
            this,
            &YoutubeMusicFeature::slotLoggedOut);
    connect(m_pService,
            &YoutubeMusicService::authenticationLost,
            this,
            &YoutubeMusicFeature::slotAuthenticationLost);
    connect(m_pService,
            &YoutubeMusicService::playlistsLoaded,
            this,
            &YoutubeMusicFeature::slotPlaylistsLoaded);
    connect(m_pService,
            &YoutubeMusicService::albumsLoaded,
            this,
            &YoutubeMusicFeature::slotAlbumsLoaded);
    connect(m_pService,
            &YoutubeMusicService::playlistLoaded,
            this,
            &YoutubeMusicFeature::slotPlaylistLoaded);
    connect(m_pService,
            &YoutubeMusicService::searchFinished,
            this,
            &YoutubeMusicFeature::slotSearchFinished);
    connect(m_pService,
            &YoutubeMusicService::requestFailed,
            this,
            &YoutubeMusicFeature::slotRequestFailed);
    connect(m_pService,
            &YoutubeMusicService::trackCached,
            this,
            &YoutubeMusicFeature::slotTrackCached);
    connect(m_pService,
            &YoutubeMusicService::trackDownloadFailed,
            this,
            &YoutubeMusicFeature::slotTrackDownloadFailed);

    // Track interactions on the shared track table
    connect(m_pTrackTableFilter.get(),
            &YoutubeMusicTrackTableFilter::trackActionRequested,
            this,
            &YoutubeMusicFeature::requestTrackForVideo);
    connect(m_pTrackTableFilter.get(),
            &YoutubeMusicTrackTableFilter::openOnYouTubeRequested,
            this,
            &YoutubeMusicFeature::slotOpenOnYouTubeRequested);
    connect(m_pTrackTableFilter.get(),
            &YoutubeMusicTrackTableFilter::copyLinkRequested,
            this,
            &YoutubeMusicFeature::slotCopyLinkRequested);
    connect(m_pTrackTableFilter.get(),
            &YoutubeMusicTrackTableFilter::userMessageRequested,
            this,
            &YoutubeMusicFeature::slotUserMessageRequested);
}

YoutubeMusicFeature::~YoutubeMusicFeature() = default;

QVariant YoutubeMusicFeature::title() {
    return tr("YouTube Music");
}

TreeItemModel* YoutubeMusicFeature::sidebarModel() const {
    return m_pSidebarModel.get();
}

void YoutubeMusicFeature::bindLibraryWidget(
        WLibrary* pLibrary, KeyboardEventFilter* pKeyboard) {
    Q_UNUSED(pKeyboard);
    m_pLibraryWidget = pLibrary;
    if (!pLibrary) {
        return;
    }
    auto* pHomeView = new WLibraryTextBrowser(pLibrary);
    pHomeView->setOpenLinks(false);
    pHomeView->setHtml(formatHomeView());
    connect(pHomeView,
            &WLibraryTextBrowser::anchorClicked,
            this,
            [this](const QUrl& link) { // html links
                const QString target = link.path();
                if (target == QStringLiteral("login")) {
                    slotLogin();
                } else if (target == QStringLiteral("logout")) {
                    slotLogout();
                } else if (target == QStringLiteral("clear-cache")) {
                    slotClearCache();
                } else if (target == QStringLiteral("open-youtubemusic")) {
                    slotOpenYouTubeMusic();
                } else if (target == QStringLiteral("refresh")) {
                    updateHomeView();
                }
            });
    pLibrary->registerView(kViewName, pHomeView);
    m_pHomeView = pHomeView;

    // Handle tracks that are not downloaded yet when they are loaded or
    // dragged.
    if (auto* pTrackTableView = pLibrary->findChild<WTrackTableView*>()) {
        m_pTrackTableFilter->installOn(pTrackTableView);
    }
}

void YoutubeMusicFeature::bindSidebarWidget(WLibrarySidebar* pSidebarWidget) {
    m_pSidebarWidget = pSidebarWidget;
}

QString YoutubeMusicFeature::formatHomeView() const {
    QString title = tr("YouTube Music");
    QString html;
    html.append(QStringLiteral("<h2>%1</h2>").arg(title.toHtmlEscaped()));
    if (m_pService->isLoggedIn()) {
        QString account = m_pService->accountName();
        QString signedIn = tr("Signed in to YouTube Music.");
        if (!account.isEmpty()) {
            signedIn = tr("Signed in as %1.").arg(account.toHtmlEscaped());
        }
        html.append(QStringLiteral("<p>%1</p>").arg(signedIn));
        QStringList items;
        items << tr("Select Search to find music.")
              << tr("Liked Music lists the songs you liked in YouTube Music.")
              << tr("Playlists and Albums list your library.")
              << tr("Tracks are downloaded for playback when you load them.");
        html.append(QStringLiteral("<ul>"));
        for (const QString& item : std::as_const(items)) {
            html.append(QStringLiteral("<li>%1</li>").arg(item.toHtmlEscaped()));
        }
        html.append(QStringLiteral("</ul>"));
        html.append(QStringLiteral("<p>%1</p>")
                        .arg(link(QStringLiteral("logout"), tr("Log out"))));
    } else {
        html.append(QStringLiteral("<p>%1</p>")
                        .arg(tr("Connect your YouTube Music account to listen "
                                "to your music.")
                                        .toHtmlEscaped()));
        html.append(QStringLiteral("<p>%1</p>")
                        .arg(link(QStringLiteral("login"), tr("Log in"))));
    }
    html.append(QStringLiteral("<p>%1</p>")
                    .arg(link(QStringLiteral("open-youtubemusic"),
                            tr("Open YouTube Music in your browser"))));
    html.append(QStringLiteral("<p>%1</p>")
                    .arg(link(QStringLiteral("clear-cache"),
                            tr("Clear downloaded tracks"))));
    return html;
}

void YoutubeMusicFeature::updateHomeView() {
    if (m_pHomeView) {
        m_pHomeView->setHtml(formatHomeView());
    }
}

void YoutubeMusicFeature::activate() {
    emit enableCoverArtDisplay(true);
    emit switchToView(kViewName);
    emit disableSearch();
    updateHomeView();
}

void YoutubeMusicFeature::checkLoggedIn() {
    if (m_pService->isLoggedIn()) {
        return;
    }
    emit switchToView(kViewName);
    emit disableSearch();
    slotUserMessageRequested(tr("Log in to YouTube Music first."));
}

YoutubeMusicFeature::SidebarNode YoutubeMusicFeature::nodeKind(
        const QModelIndex& index) const {
    if (!index.isValid()) {
        return SidebarNode::Unknown;
    }
    TreeItem* pItem = m_pSidebarModel->getItem(index);
    if (!pItem || pItem->isRoot()) {
        return SidebarNode::Unknown;
    }
    const QVariantList data = pItem->getData().toList();
    if (data.isEmpty()) {
        return SidebarNode::Unknown;
    }
    const QString kind = data.at(0).toString();
    if (kind == kKindSearch) {
        return SidebarNode::Search;
    }
    if (kind == kKindPlaylists) {
        return SidebarNode::Playlists;
    }
    if (kind == kKindAlbums) {
        return SidebarNode::Albums;
    }
    if (kind == kKindPlaylist) {
        return SidebarNode::Playlist;
    }
    return SidebarNode::Unknown;
}

QString YoutubeMusicFeature::nodeId(const QModelIndex& index) const {
    if (!index.isValid()) {
        return QString();
    }
    TreeItem* pItem = m_pSidebarModel->getItem(index);
    if (!pItem) {
        return QString();
    }
    const QVariantList data = pItem->getData().toList();
    return data.size() > 1 ? data.at(1).toString() : QString();
}

QString YoutubeMusicFeature::nodeTitle(const QModelIndex& index) const {
    if (!index.isValid()) {
        return QString();
    }
    TreeItem* pItem = m_pSidebarModel->getItem(index);
    if (!pItem) {
        return QString();
    }
    const QVariantList data = pItem->getData().toList();
    if (data.size() > 2 && !data.at(2).toString().isEmpty()) {
        return data.at(2).toString();
    }
    return pItem->getLabel();
}

QModelIndex YoutubeMusicFeature::findItemIndex(TreeItem* pTarget) const {
    TreeItem* pRoot = m_pSidebarModel->getRootItem();
    if (!pRoot || !pTarget) {
        return QModelIndex();
    }
    const QModelIndex rootIndex = m_pSidebarModel->getRootIndex();
    for (int i = 0; i < pRoot->childRows(); ++i) {
        if (pRoot->child(i) == pTarget) {
            return m_pSidebarModel->index(i, 0, rootIndex);
        }
    }
    return QModelIndex();
}

void YoutubeMusicFeature::activateChild(const QModelIndex& index) {
    const SidebarNode kind = nodeKind(index);
    if (kind == SidebarNode::Unknown) {
        return;
    }
    checkLoggedIn();
    if (!m_pService->isLoggedIn()) {
        return;
    }

    emit enableCoverArtDisplay(true);

    switch (kind) {
    case SidebarNode::Search: {
        if (m_pTrackModel->listKey() != kSearchListKey) {
            m_pTrackModel->setTracks(
                    kSearchListKey, tr("Search"), YoutubeMusicTrackList());
        }
        emit showTrackModel(m_pTrackModel.get());
        emit restoreSearch(m_pTrackModel->currentSearch());
        break;
    }
    case SidebarNode::Playlists:
        requestPlaylists(index);
        break;
    case SidebarNode::Albums:
        requestAlbums(index);
        break;
    case SidebarNode::Playlist: {
        QString browseId = nodeId(index);
        const QString title = nodeTitle(index);
        if (browseId == QStringLiteral("LM")) {
            browseId = kLikedMusicBrowseId;
        }
        m_pTrackModel->setTracks(browseId, title, YoutubeMusicTrackList());
        emit showTrackModel(m_pTrackModel.get());
        emit restoreSearch(QString());
        m_pService->requestPlaylist(browseId);
        break;
    }
    case SidebarNode::Unknown:
        break;
    }
}

void YoutubeMusicFeature::requestPlaylists(const QModelIndex& parentIndex) {
    emit switchToView(kViewName); // nothing to show in the table for this node
    if (m_playlistsLoaded || m_playlistsFetching) {
        return;
    }
    m_playlistsFetching = true;
    m_pendingPlaylistsIndex = QPersistentModelIndex(parentIndex);
    m_pService->requestPlaylists();
}

void YoutubeMusicFeature::requestAlbums(const QModelIndex& parentIndex) {
    emit switchToView(kViewName); // nothing to show in the table for this node
    if (m_albumsLoaded || m_albumsFetching) {
        return;
    }
    m_albumsFetching = true;
    m_pendingAlbumsIndex = QPersistentModelIndex(parentIndex);
    m_pService->requestAlbums();
}

void YoutubeMusicFeature::slotPlaylistsLoaded(
        const YoutubeMusicPlaylistList& playlists) {
    m_playlistsFetching = false;
    m_playlistsLoaded = true;
    QModelIndex parentIndex = m_pendingPlaylistsIndex;
    if (!parentIndex.isValid()) {
        parentIndex = findItemIndex(m_pPlaylistsItem);
    }
    if (!parentIndex.isValid()) {
        return;
    }
    TreeItem* pParentItem = m_pSidebarModel->getItem(parentIndex);
    if (!pParentItem || pParentItem->isRoot()) {
        return;
    }
    m_pSidebarModel->removeRows(0, pParentItem->childRows(), parentIndex);
    std::vector<std::unique_ptr<TreeItem>> children;
    for (const YoutubeMusicPlaylistEntry& entry : playlists) {
        auto pChild = std::make_unique<TreeItem>(entry.title,
                QVariantList{kKindPlaylist, entry.browseId, entry.title});
        pChild->setIcon(QIcon(kIconPlaylist));
        children.push_back(std::move(pChild));
    }
    m_pSidebarModel->insertTreeItemRows(std::move(children), 0, parentIndex);
    m_pendingPlaylistsIndex = QPersistentModelIndex();
}

void YoutubeMusicFeature::slotAlbumsLoaded(const YoutubeMusicPlaylistList& albums) {
    m_albumsFetching = false;
    m_albumsLoaded = true;
    QModelIndex parentIndex = m_pendingAlbumsIndex;
    if (!parentIndex.isValid()) {
        parentIndex = findItemIndex(m_pAlbumsItem);
    }
    if (!parentIndex.isValid()) {
        return;
    }
    TreeItem* pParentItem = m_pSidebarModel->getItem(parentIndex);
    if (!pParentItem || pParentItem->isRoot()) {
        return;
    }
    m_pSidebarModel->removeRows(0, pParentItem->childRows(), parentIndex);
    std::vector<std::unique_ptr<TreeItem>> children;
    for (const YoutubeMusicPlaylistEntry& entry : albums) {
        auto pChild = std::make_unique<TreeItem>(entry.title,
                QVariantList{kKindPlaylist, entry.browseId, entry.title});
        pChild->setIcon(QIcon(kIconAlbum));
        children.push_back(std::move(pChild));
    }
    m_pSidebarModel->insertTreeItemRows(std::move(children), 0, parentIndex);
    m_pendingAlbumsIndex = QPersistentModelIndex();
}

void YoutubeMusicFeature::onLazyChildExpandation(const QModelIndex& index) {
    const SidebarNode kind = nodeKind(index);
    if (kind == SidebarNode::Playlists) {
        if (m_playlistsLoaded) {
            return;
        }
        requestPlaylists(index);
    } else if (kind == SidebarNode::Albums) {
        if (m_albumsLoaded) {
            return;
        }
        requestAlbums(index);
    }
}

void YoutubeMusicFeature::slotPlaylistLoaded(
        const QString& browseId,
        const QString& title,
        const YoutubeMusicTrackList& tracks) {
    const QString listTitle = title.isEmpty() ? browseId : title;
    m_pTrackModel->setTracks(browseId, listTitle, tracks);
    // The search box filters the listed tracks.
    // (The library emits restoreSearch() when showing the model.)
}

void YoutubeMusicFeature::slotSearchFinished(
        const QString& query, const YoutubeMusicTrackList& tracks) {
    Q_UNUSED(query);
    if (m_pTrackModel->listKey() != kSearchListKey) {
        return;
    }
    m_pTrackModel->setTracks(kSearchListKey, tr("Search results"), tracks);
}

void YoutubeMusicFeature::requestTrackForVideo(
        const QString& videoId,
        const QString& title,
        YoutubeMusicTrackTableFilter::TrackIntent intent) {
    if (videoId.isEmpty() || !m_pService->isLoggedIn()) {
        checkLoggedIn();
        return;
    }
    if (!SoundSourceProxy::isFileSuffixSupported(QStringLiteral("m4a"))) {
        slotUserMessageRequested(tr(
                "A decoder for AAC (M4A) is required to play YouTube Music "
                "tracks. Please build Muxxx with FFmpeg or an AAC decoder."));
        return;
    }
    m_pendingIntents[videoId].append(static_cast<int>(intent));
    m_pService->requestTrack(videoId, title);
}

void YoutubeMusicFeature::slotTrackCached(const QString& videoId) {
    m_pTrackModel->notifyTrackStatusChanged(videoId);
    const QList<int> intents = m_pendingIntents.take(videoId);
    if (intents.isEmpty()) {
        return;
    }
    YoutubeMusicTrack track = m_pTrackModel->findTrack(videoId);
    if (track.videoId.isEmpty()) {
        track.videoId = videoId;
    }
    TrackPointer pTrack = m_pService->trackForCachedVideo(track);
    if (!pTrack) {
        return;
    }
    for (int rawIntent : intents) {
        const auto intent =
                static_cast<YoutubeMusicTrackTableFilter::TrackIntent>(rawIntent);
        switch (intent) {
        case YoutubeMusicTrackTableFilter::TrackIntent::Download:
            break;
        case YoutubeMusicTrackTableFilter::TrackIntent::LoadToNextDeck:
            emit loadTrack(pTrack);
            break;
        case YoutubeMusicTrackTableFilter::TrackIntent::LoadToPreviewDeck:
            emit loadTrackToPlayer(
                    pTrack, PlayerManager::groupForPreviewDeck(0),
#ifdef __STEM__
                    muxxx::StemChannelSelection(),
#endif
                    true);
            break;
        case YoutubeMusicTrackTableFilter::TrackIntent::LoadToSampler:
            emit loadTrackToPlayer(
                    pTrack, PlayerManager::groupForSampler(0),
#ifdef __STEM__
                    muxxx::StemChannelSelection(),
#endif
                    false);
            break;
        case YoutubeMusicTrackTableFilter::TrackIntent::AddToAutoDJBottom:
        case YoutubeMusicTrackTableFilter::TrackIntent::AddToAutoDJTop: {
            TrackCollection* pTrackCollection =
                    m_pLibrary->trackCollectionManager()->internalCollection();
            if (pTrack->getId().isValid() && pTrackCollection) {
                PlaylistDAO& playlistDao = pTrackCollection->getPlaylistDAO();
                QList<TrackId> trackIds;
                trackIds.append(pTrack->getId());
                playlistDao.addTracksToAutoDJQueue(
                        trackIds,
                        intent == YoutubeMusicTrackTableFilter::TrackIntent::AddToAutoDJBottom
                                ? PlaylistDAO::AutoDJSendLoc::BOTTOM
                                : PlaylistDAO::AutoDJSendLoc::TOP);
            }
            break;
        }
        }
    }
}

void YoutubeMusicFeature::slotTrackDownloadFailed(
        const QString& videoId, const QString& reason) {
    m_pendingIntents.remove(videoId);
    m_pTrackModel->notifyTrackStatusChanged(videoId);
    slotUserMessageRequested(reason);
}

void YoutubeMusicFeature::slotRequestFailed(const QString& reason) {
    slotUserMessageRequested(reason);
}

void YoutubeMusicFeature::slotUserMessageRequested(const QString& message) {
    if (message.isEmpty()) {
        return;
    }
    QToolTip::showText(QCursor::pos(), message, m_pLibraryWidget);
}

void YoutubeMusicFeature::slotOpenOnYouTubeRequested(const QString& videoId) {
    QUrl url = QUrl(QStringLiteral("https://music.youtube.com/watch?v=") + videoId);
    QDesktopServices::openUrl(url);
}

void YoutubeMusicFeature::slotCopyLinkRequested(const QString& videoId) {
    QGuiApplication::clipboard()->setText(
            QStringLiteral("https://music.youtube.com/watch?v=") + videoId);
}

void YoutubeMusicFeature::slotLogin() {
    YoutubeMusicLoginDialog dialog(m_pService, m_pLibraryWidget);
    dialog.exec();
}

void YoutubeMusicFeature::slotLogout() {
    m_pService->logout();
}

void YoutubeMusicFeature::slotClearCache() {
    m_pService->clearCache();
    if (m_pTrackModel->rowCount() > 0) {
        emit m_pTrackModel->dataChanged(
                m_pTrackModel->index(0, 0),
                m_pTrackModel->index(
                        m_pTrackModel->rowCount() - 1,
                        m_pTrackModel->columnCount() - 1));
    }
}

void YoutubeMusicFeature::slotOpenYouTubeMusic() {
    QDesktopServices::openUrl(QUrl(QStringLiteral("https://music.youtube.com")));
}

void YoutubeMusicFeature::slotLoginSucceeded(const QString& accountName) {
    Q_UNUSED(accountName);
    updateHomeView();
    // Reload the library in case it was shown while logged out.
    m_playlistsLoaded = false;
    m_albumsLoaded = false;
    m_playlistsFetching = false;
    m_albumsFetching = false;
}

void YoutubeMusicFeature::slotLoginFailed(const QString& reason) {
    // The login dialog shows this, nothing to do in the feature.
    Q_UNUSED(reason);
}

void YoutubeMusicFeature::slotLoggedOut() {
    updateHomeView();
    QModelIndex playlistsIndex = findItemIndex(m_pPlaylistsItem);
    if (playlistsIndex.isValid()) {
        m_pSidebarModel->removeRows(0,
                m_pSidebarModel->getItem(playlistsIndex)->childRows(),
                playlistsIndex);
    }
    QModelIndex albumsIndex = findItemIndex(m_pAlbumsItem);
    if (albumsIndex.isValid()) {
        m_pSidebarModel->removeRows(0,
                m_pSidebarModel->getItem(albumsIndex)->childRows(),
                albumsIndex);
    }
    m_playlistsLoaded = false;
    m_albumsLoaded = false;
    m_playlistsFetching = false;
    m_albumsFetching = false;
}

void YoutubeMusicFeature::slotAuthenticationLost() {
    slotLoggedOut();
    slotUserMessageRequested(tr(
            "YouTube did not accept the stored session anymore. "
            "Please log in again."));
}

void YoutubeMusicFeature::onRightClick(const QPoint& globalPos) {
    QMenu menu(m_pSidebarWidget);
    if (m_pService->isLoggedIn()) {
        QAction* pLogoutAction = menu.addAction(tr("Log out"));
        connect(pLogoutAction, &QAction::triggered, this, &YoutubeMusicFeature::slotLogout);
        QAction* pClearCacheAction = menu.addAction(tr("Clear downloaded tracks"));
        connect(pClearCacheAction, &QAction::triggered, this, &YoutubeMusicFeature::slotClearCache);
    } else {
        QAction* pLoginAction = menu.addAction(tr("Log in..."));
        connect(pLoginAction, &QAction::triggered, this, &YoutubeMusicFeature::slotLogin);
    }
    menu.exec(globalPos);
}

void YoutubeMusicFeature::onRightClickChild(
        const QPoint& globalPos, const QModelIndex& index) {
    Q_UNUSED(index);
    onRightClick(globalPos);
}
