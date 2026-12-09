#pragma once

#include <QAbstractTableModel>
#include <QList>
#include <QMap>

#include "library/trackmodel.h"
#include "library/youtubemusic/youtubemusicservice.h"
#include "library/youtubemusic/youtubemusictrack.h"

class TrackCollectionManager;

// Lists tracks of YouTube Music (search results or the tracks of a
// playlist). Tracks are kept in memory, only tracks that have been
// downloaded into the cache are also available as library tracks.
class YoutubeMusicTableModel final : public QAbstractTableModel,
                                     public virtual TrackModel {
    Q_OBJECT

  public:
    enum Column {
        COLUMN_ARTIST = 0,
        COLUMN_TITLE,
        COLUMN_ALBUM,
        COLUMN_DURATION,
        COLUMN_YEAR,
        COLUMN_STATUS,
        NUM_COLUMNS
    };

    YoutubeMusicTableModel(
            QObject* parent,
            TrackCollectionManager* pTrackCollectionManager,
            YoutubeMusicService* pService);
    ~YoutubeMusicTableModel() override;

    // Replaces the listed tracks.
    void setTracks(
            const QString& listKey,
            const QString& title,
            const YoutubeMusicTrackList& tracks);
    const QString& listKey() const {
        return m_listKey;
    }
    const QString& title() const {
        return m_title;
    }
    // True if the track of the row has been downloaded into the cache.
    bool isCached(const QModelIndex& index) const;
    QString videoId(const QModelIndex& index) const;
    // The track at index, nullptr if invalid.
    const YoutubeMusicTrack* trackAtIndex(const QModelIndex& index) const;
    // The listed track with the given id, an invalid track if it is not listed.
    YoutubeMusicTrack findTrack(const QString& videoId) const;
    // Emits dataChanged for all rows of a video, e.g. after it has been
    // downloaded.
    void notifyTrackStatusChanged(const QString& videoId);

    // TrackModel
    TrackPointer getTrack(const QModelIndex& index) const override;
    TrackPointer getTrackByRef(const TrackRef& trackRef) const override;
    QUrl getTrackUrl(const QModelIndex& index) const override;
    QString getTrackLocation(const QModelIndex& index) const override;
    TrackId getTrackId(const QModelIndex& index) const override;
    CoverInfo getCoverInfo(const QModelIndex& index) const override;
    const QVector<int> getTrackRows(TrackId trackId) const override;
    void search(const QString& searchText) override;
    const QString currentSearch() const override;
    bool isColumnInternal(int column) override;
    bool isColumnHiddenByDefault(int column) override;
    const QList<int>& searchColumns() const override;
    bool isColumnSortable(int column) const override;
    QAbstractItemDelegate* delegateForColumn(const int i, QObject* pParent) override;
    Capabilities getCapabilities() const override;
    QString modelKey(bool noSearch) const override;
    TrackModel::SortColumnId sortColumnIdFromColumnIndex(int index) const override;
    int columnIndexFromSortColumnId(TrackModel::SortColumnId sortColumn) const override;
    bool updateTrackGenre(
            Track* pTrack,
            const QString& genre) const override;
#if defined(__EXTRA_METADATA__)
    bool updateTrackMood(
            Track* pTrack,
            const QString& mood) const override;
#endif // __EXTRA_METADATA__

    // QAbstractTableModel
    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QVariant headerData(
            int section,
            Qt::Orientation orientation,
            int role = Qt::DisplayRole) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    void sort(int column, Qt::SortOrder order = Qt::AscendingOrder) override;

  private:
    void updateVisibleTracks();
    QString displayText(const YoutubeMusicTrack& track, int column) const;

    TrackCollectionManager* const m_pTrackCollectionManager;
    YoutubeMusicService* const m_pService;

    // Identifies the listed tracks, e.g. "search" or the browseId of a
    // playlist.
    QString m_listKey;
    QString m_title;
    // All tracks as they have been loaded.
    YoutubeMusicTrackList m_allTracks;
    // Tracks that match the current search and sort order.
    YoutubeMusicTrackList m_visibleTracks;
    QString m_currentSearch;
    int m_sortColumn;
    Qt::SortOrder m_sortOrder;
    QList<int> m_searchColumns;
    int m_columnIndexBySortColumnId[static_cast<int>(TrackModel::SortColumnId::IdMax)];
    QMap<int, TrackModel::SortColumnId> m_sortColumnIdByColumnIndex;
};
