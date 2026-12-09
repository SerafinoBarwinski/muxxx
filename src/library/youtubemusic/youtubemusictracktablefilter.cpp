#include "library/youtubemusic/youtubemusictracktablefilter.h"

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QContextMenuEvent>
#include <QEvent>
#include <QItemSelectionModel>
#include <QMenu>
#include <QMouseEvent>
#include <QToolTip>

#include "library/library_prefs.h"
#include "library/youtubemusic/youtubemusictablemodel.h"
#include "moc_youtubemusictracktablefilter.cpp"
#include "preferences/dialog/dlgpreflibrary.h"
#include "preferences/usersettings.h"
#include "util/dnd.h"

namespace {

QString displayName(const YoutubeMusicTrack& track) {
    if (track.artist.isEmpty()) {
        return track.title;
    }
    return track.artist + QStringLiteral(" - ") + track.title;
}

} // namespace

YoutubeMusicTrackTableFilter::YoutubeMusicTrackTableFilter(
        QObject* parent, UserSettingsPointer pConfig)
        : QObject(parent),
          m_pConfig(std::move(pConfig)) {
}

void YoutubeMusicTrackTableFilter::installOn(QAbstractItemView* pView) {
    m_pView = pView;
    if (m_pView && m_pView->viewport()) {
        m_pView->viewport()->installEventFilter(this);
    }
}

bool YoutubeMusicTrackTableFilter::eventFilter(QObject* pObject, QEvent* pEvent) {
    Q_UNUSED(pObject);
    if (!m_pView) {
        return false;
    }
    YoutubeMusicTableModel* pTrackModel =
            dynamic_cast<YoutubeMusicTableModel*>(m_pView->model());
    if (!pTrackModel) {
        return false;
    }

    switch (pEvent->type()) {
    case QEvent::MouseButtonDblClick: {
        auto* pMouseEvent = static_cast<QMouseEvent*>(pEvent);
        if (pMouseEvent->button() != Qt::LeftButton) {
            break;
        }
        const QModelIndex index =
                m_pView->indexAt(pMouseEvent->position().toPoint());
        if (!index.isValid() || pTrackModel->isCached(index)) {
            break;
        }
        const YoutubeMusicTrack* pTrack = pTrackModel->trackAtIndex(index);
        if (!pTrack || !pTrack->isValid()) {
            break;
        }
        // Tracks that are not downloaded cannot be added to Auto DJ or
        // loaded without downloading them first.
        TrackIntent intent = TrackIntent::LoadToNextDeck;
        const int doubleClickAction =
                m_pConfig->getValue(
                        muxxx::library::prefs::kTrackDoubleClickActionConfigKey,
                        static_cast<int>(DlgPrefLibrary::TrackDoubleClickAction::LoadToDeck));
        switch (static_cast<DlgPrefLibrary::TrackDoubleClickAction>(doubleClickAction)) {
        case DlgPrefLibrary::TrackDoubleClickAction::Ignore:
            return true;
        case DlgPrefLibrary::TrackDoubleClickAction::AddToAutoDJBottom:
            intent = TrackIntent::AddToAutoDJBottom;
            break;
        case DlgPrefLibrary::TrackDoubleClickAction::AddToAutoDJTop:
            intent = TrackIntent::AddToAutoDJTop;
            break;
        case DlgPrefLibrary::TrackDoubleClickAction::LoadToDeck:
            intent = TrackIntent::LoadToNextDeck;
            break;
        }
        emit trackActionRequested(pTrack->videoId, displayName(*pTrack), intent);
        return true;
    }
    case QEvent::MouseMove: {
        auto* pMouseEvent = static_cast<QMouseEvent*>(pEvent);
        if (!(pMouseEvent->buttons() & Qt::LeftButton)) {
            break;
        }
        if (!DragAndDropHelper::mouseMoveInitiatesDrag(pMouseEvent)) {
            break;
        }
        QItemSelectionModel* pSelectionModel = m_pView->selectionModel();
        if (!pSelectionModel) {
            break;
        }
        const QModelIndexList selectedRows = pSelectionModel->selectedRows();
        if (selectedRows.isEmpty()) {
            break;
        }
        bool anyUncached = false;
        for (const QModelIndex& index : selectedRows) {
            if (index.isValid() && !pTrackModel->isCached(index)) {
                anyUncached = true;
                break;
            }
        }
        if (!anyUncached) {
            break;
        }
        // Dragging not downloaded tracks is not possible because Muxxx only
        // plays local files. Download them and let the user drag again.
        for (const QModelIndex& index : selectedRows) {
            if (!index.isValid() || pTrackModel->isCached(index)) {
                continue;
            }
            const YoutubeMusicTrack* pTrack = pTrackModel->trackAtIndex(index);
            if (pTrack && pTrack->isValid()) {
                emit trackActionRequested(
                        pTrack->videoId,
                        displayName(*pTrack),
                        TrackIntent::Download);
            }
        }
        emit userMessageRequested(tr(
                "Tracks are being downloaded. Once they are downloaded, "
                "drag them again."));
        return true;
    }
    case QEvent::ContextMenu: {
        auto* pContextMenuEvent = static_cast<QContextMenuEvent*>(pEvent);
        const QModelIndex index = m_pView->indexAt(pContextMenuEvent->pos());
        if (!index.isValid() || pTrackModel->isCached(index)) {
            break; // nothing to offer, or the regular track menu
        }
        const YoutubeMusicTrack* pTrack = pTrackModel->trackAtIndex(index);
        if (!pTrack || !pTrack->isValid()) {
            break;
        }
        const QString videoId = pTrack->videoId;
        const QString title = displayName(*pTrack);

        QMenu menu(m_pView);
        QAction* pDownloadAction = menu.addAction(tr("Download to cache"));
        QAction* pLoadToDeckAction = menu.addAction(tr("Download and load to deck"));
        QAction* pLoadToSamplerAction = menu.addAction(tr("Download and load to sampler"));
        QAction* pLoadToPreviewDeckAction =
                menu.addAction(tr("Download and load to preview deck"));
        QAction* pAddToAutoDJBottomAction =
                menu.addAction(tr("Download and add to Auto DJ (bottom)"));
        QAction* pAddToAutoDJTopAction =
                menu.addAction(tr("Download and add to Auto DJ (top)"));
        menu.addSeparator();
        QAction* pOpenOnYouTubeAction = menu.addAction(tr("Open on YouTube Music"));
        QAction* pCopyLinkAction = menu.addAction(tr("Copy YouTube Music link"));

        QAction* pChosen = menu.exec(pContextMenuEvent->globalPos());
        if (pChosen == pDownloadAction) {
            emit trackActionRequested(videoId, title, TrackIntent::Download);
        } else if (pChosen == pLoadToDeckAction) {
            emit trackActionRequested(videoId, title, TrackIntent::LoadToNextDeck);
        } else if (pChosen == pLoadToSamplerAction) {
            emit trackActionRequested(videoId, title, TrackIntent::LoadToSampler);
        } else if (pChosen == pLoadToPreviewDeckAction) {
            emit trackActionRequested(videoId, title, TrackIntent::LoadToPreviewDeck);
        } else if (pChosen == pAddToAutoDJBottomAction) {
            emit trackActionRequested(videoId, title, TrackIntent::AddToAutoDJBottom);
        } else if (pChosen == pAddToAutoDJTopAction) {
            emit trackActionRequested(videoId, title, TrackIntent::AddToAutoDJTop);
        } else if (pChosen == pOpenOnYouTubeAction) {
            emit openOnYouTubeRequested(videoId);
        } else if (pChosen == pCopyLinkAction) {
            emit copyLinkRequested(videoId);
        }
        return true;
    }
    default:
        break;
    }
    return false;
}
