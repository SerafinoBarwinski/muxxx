#include "library/youtubemusic/youtubemusictablemodel.h"

#include <QRegularExpression>
#include <QUrl>
#include <algorithm>

#include "library/trackcollection.h"
#include "library/trackcollectionmanager.h"
#include "moc_youtubemusictablemodel.cpp"
#include "track/track.h"
#include "util/duration.h"

namespace {

QString columnLabel(int column) {
    switch (column) {
    case YoutubeMusicTableModel::COLUMN_ARTIST:
        return YoutubeMusicTableModel::tr("Artist");
    case YoutubeMusicTableModel::COLUMN_TITLE:
        return YoutubeMusicTableModel::tr("Title");
    case YoutubeMusicTableModel::COLUMN_ALBUM:
        return YoutubeMusicTableModel::tr("Album");
    case YoutubeMusicTableModel::COLUMN_DURATION:
        return YoutubeMusicTableModel::tr("Duration");
    case YoutubeMusicTableModel::COLUMN_YEAR:
        return YoutubeMusicTableModel::tr("Year");
    case YoutubeMusicTableModel::COLUMN_STATUS:
        return YoutubeMusicTableModel::tr("Downloaded");
    default:
        return QString();
    }
}

bool lessThan(
        const YoutubeMusicTrack& left,
        const YoutubeMusicTrack& right,
        int column,
        const YoutubeMusicService* pService) {
    switch (column) {
    case YoutubeMusicTableModel::COLUMN_ARTIST:
        return QString::localeAwareCompare(left.artist, right.artist) < 0;
    case YoutubeMusicTableModel::COLUMN_ALBUM:
        return QString::localeAwareCompare(left.album, right.album) < 0;
    case YoutubeMusicTableModel::COLUMN_DURATION:
        return left.durationSeconds < right.durationSeconds;
    case YoutubeMusicTableModel::COLUMN_YEAR:
        return QString::localeAwareCompare(left.year, right.year) < 0;
    case YoutubeMusicTableModel::COLUMN_STATUS:
        return pService->isCached(left.videoId) < pService->isCached(right.videoId);
    case YoutubeMusicTableModel::COLUMN_TITLE:
    default:
        return QString::localeAwareCompare(left.title, right.title) < 0;
    }
}

const QRegularExpression kWhitespaceRegex(QStringLiteral("\\s+"));

// Identifies the list with results of the search.
const QString kSearchListKey = QStringLiteral("search");

} // namespace

YoutubeMusicTableModel::YoutubeMusicTableModel(
        QObject* parent,
        TrackCollectionManager* pTrackCollectionManager,
        YoutubeMusicService* pService)
        : TrackModel(pTrackCollectionManager->internalCollection()->database(),
                  "muxxx.db.model.youtubemusic"),
          QAbstractTableModel(parent),
          m_pTrackCollectionManager(pTrackCollectionManager),
          m_pService(pService),
          m_sortColumn(COLUMN_TITLE),
          m_sortOrder(Qt::AscendingOrder) {
    setDefaultSort(COLUMN_TITLE, Qt::AscendingOrder);

    m_searchColumns = {COLUMN_ARTIST, COLUMN_TITLE, COLUMN_ALBUM};

    for (int i = 0; i < static_cast<int>(TrackModel::SortColumnId::IdMax); ++i) {
        m_columnIndexBySortColumnId[i] = -1;
    }
    m_columnIndexBySortColumnId[static_cast<int>(TrackModel::SortColumnId::Artist)] =
            COLUMN_ARTIST;
    m_columnIndexBySortColumnId[static_cast<int>(TrackModel::SortColumnId::Title)] =
            COLUMN_TITLE;
    m_columnIndexBySortColumnId[static_cast<int>(TrackModel::SortColumnId::Album)] =
            COLUMN_ALBUM;
    m_columnIndexBySortColumnId[static_cast<int>(TrackModel::SortColumnId::Year)] =
            COLUMN_YEAR;
    m_columnIndexBySortColumnId[static_cast<int>(TrackModel::SortColumnId::Duration)] =
            COLUMN_DURATION;

    for (int i = static_cast<int>(TrackModel::SortColumnId::IdMin);
            i < static_cast<int>(TrackModel::SortColumnId::IdMax);
            ++i) {
        const int columnIndex = m_columnIndexBySortColumnId[i];
        if (columnIndex >= 0) {
            m_sortColumnIdByColumnIndex.insert(
                    columnIndex, static_cast<TrackModel::SortColumnId>(i));
        }
    }
}

YoutubeMusicTableModel::~YoutubeMusicTableModel() = default;

void YoutubeMusicTableModel::setTracks(
        const QString& listKey,
        const QString& title,
        const YoutubeMusicTrackList& tracks) {
    beginResetModel();
    if (listKey != m_listKey) {
        m_currentSearch.clear();
    }
    m_listKey = listKey;
    m_title = title;
    m_allTracks = tracks;
    updateVisibleTracks();
    endResetModel();
}

const YoutubeMusicTrack* YoutubeMusicTableModel::trackAtIndex(
        const QModelIndex& index) const {
    if (!index.isValid() || index.row() < 0 || index.row() >= m_visibleTracks.size()) {
        return nullptr;
    }
    return &m_visibleTracks.at(index.row());
}

void YoutubeMusicTableModel::updateVisibleTracks() {
    m_visibleTracks.clear();
    const QStringList words =
            m_currentSearch.split(kWhitespaceRegex, Qt::SkipEmptyParts);
    for (const YoutubeMusicTrack& track : m_allTracks) {
        bool matches = true;
        if (!words.isEmpty() && m_listKey != kSearchListKey) {
            const QString haystack = QStringLiteral("%1 %2 %3")
                                             .arg(track.artist, track.title, track.album);
            for (const QString& word : words) {
                if (!haystack.contains(word, Qt::CaseInsensitive)) {
                    matches = false;
                    break;
                }
            }
        }
        if (matches) {
            m_visibleTracks.append(track);
        }
    }
    if (m_sortColumn >= 0 && m_sortColumn < NUM_COLUMNS) {
        const Qt::SortOrder order = m_sortOrder;
        const int column = m_sortColumn;
        std::stable_sort(m_visibleTracks.begin(),
                m_visibleTracks.end(),
                [column, order, this](const YoutubeMusicTrack& left,
                        const YoutubeMusicTrack& right) {
                    const bool result = lessThan(left, right, column, m_pService);
                    return order == Qt::AscendingOrder ? result : !result;
                });
    }
}

bool YoutubeMusicTableModel::isCached(const QModelIndex& index) const {
    const YoutubeMusicTrack* pTrack = trackAtIndex(index);
    return pTrack && m_pService->isCached(pTrack->videoId);
}

QString YoutubeMusicTableModel::videoId(const QModelIndex& index) const {
    const YoutubeMusicTrack* pTrack = trackAtIndex(index);
    return pTrack ? pTrack->videoId : QString();
}

YoutubeMusicTrack YoutubeMusicTableModel::findTrack(const QString& videoId) const {
    for (const YoutubeMusicTrack& track : m_allTracks) {
        if (track.videoId == videoId) {
            return track;
        }
    }
    return YoutubeMusicTrack();
}

void YoutubeMusicTableModel::notifyTrackStatusChanged(const QString& videoId) {
    for (int row = 0; row < m_visibleTracks.size(); ++row) {
        if (m_visibleTracks.at(row).videoId == videoId) {
            emit dataChanged(index(row, 0), index(row, NUM_COLUMNS - 1));
        }
    }
}

QString YoutubeMusicTableModel::displayText(
        const YoutubeMusicTrack& track, int column) const {
    switch (column) {
    case COLUMN_ARTIST:
        return track.artist;
    case COLUMN_TITLE:
        return track.title;
    case COLUMN_ALBUM:
        return track.album;
    case COLUMN_DURATION:
        if (track.durationSeconds <= 0.0) {
            return QString();
        }
        return muxxx::Duration::formatTime(
                track.durationSeconds, muxxx::Duration::Precision::SECONDS);
    case COLUMN_YEAR:
        return track.year;
    case COLUMN_STATUS:
        return m_pService->isCached(track.videoId) ? tr("Yes") : tr("No");
    default:
        return QString();
    }
}

int YoutubeMusicTableModel::rowCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return m_visibleTracks.size();
}

int YoutubeMusicTableModel::columnCount(const QModelIndex& parent) const {
    if (parent.isValid()) {
        return 0;
    }
    return NUM_COLUMNS;
}

QVariant YoutubeMusicTableModel::data(const QModelIndex& index, int role) const {
    const YoutubeMusicTrack* pTrack = trackAtIndex(index);
    if (!pTrack) {
        return QVariant();
    }
    switch (role) {
    case Qt::DisplayRole:
    case Qt::EditRole:
        return displayText(*pTrack, index.column());
    case Qt::ToolTipRole: {
        QStringList lines;
        lines << pTrack->title;
        if (!pTrack->artist.isEmpty()) {
            lines << pTrack->artist;
        }
        if (!pTrack->album.isEmpty()) {
            lines << pTrack->album;
        }
        lines << tr("YouTube Music");
        if (!m_pService->isCached(pTrack->videoId)) {
            lines << tr("Double-click to download and load the track.");
        }
        return lines.join(QLatin1Char('\n'));
    }
    case Qt::TextAlignmentRole:
        if (index.column() == COLUMN_DURATION) {
            // Cast to int due to QTBUG-67582.
            return static_cast<int>(Qt::AlignVCenter | Qt::AlignRight);
        }
        break;
    default:
        break;
    }
    return QVariant();
}

QVariant YoutubeMusicTableModel::headerData(
        int section, Qt::Orientation orientation, int role) const {
    if (orientation != Qt::Horizontal ||
            section < 0 || section >= NUM_COLUMNS) {
        return QVariant();
    }
    if (role == Qt::DisplayRole || role == TrackModel::kHeaderNameRole) {
        return columnLabel(section);
    }
    return QVariant();
}

Qt::ItemFlags YoutubeMusicTableModel::flags(const QModelIndex& index) const {
    if (!index.isValid()) {
        return Qt::NoItemFlags;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
}

void YoutubeMusicTableModel::sort(int column, Qt::SortOrder order) {
    if (column < 0 || column >= NUM_COLUMNS) {
        return;
    }
    m_sortColumn = column;
    m_sortOrder = order;
    beginResetModel();
    updateVisibleTracks();
    endResetModel();
}

TrackPointer YoutubeMusicTableModel::getTrack(const QModelIndex& index) const {
    const YoutubeMusicTrack* pTrack = trackAtIndex(index);
    if (!pTrack || !m_pService->isCached(pTrack->videoId)) {
        return TrackPointer();
    }
    return m_pService->trackForCachedVideo(*pTrack);
}

TrackPointer YoutubeMusicTableModel::getTrackByRef(const TrackRef& trackRef) const {
    for (const YoutubeMusicTrack& track : m_allTracks) {
        if (!m_pService->isCached(track.videoId)) {
            continue;
        }
        TrackPointer pTrack = m_pService->trackForCachedVideo(track);
        if (pTrack && pTrack->getLocation() == trackRef.getLocation()) {
            return pTrack;
        }
    }
    return TrackPointer();
}

QUrl YoutubeMusicTableModel::getTrackUrl(const QModelIndex& index) const {
    const YoutubeMusicTrack* pTrack = trackAtIndex(index);
    if (!pTrack) {
        return QUrl();
    }
    const QString location = getTrackLocation(index);
    return location.isEmpty() ? pTrack->watchUrl() : QUrl::fromLocalFile(location);
}

QString YoutubeMusicTableModel::getTrackLocation(const QModelIndex& index) const {
    const YoutubeMusicTrack* pTrack = trackAtIndex(index);
    if (!pTrack || !m_pService->isCached(pTrack->videoId)) {
        return QString();
    }
    const TrackPointer pCachedTrack = m_pService->trackForCachedVideo(*pTrack);
    return pCachedTrack ? pCachedTrack->getLocation() : QString();
}

TrackId YoutubeMusicTableModel::getTrackId(const QModelIndex& index) const {
    const TrackPointer pTrack = getTrack(index);
    return pTrack ? pTrack->getId() : TrackId();
}

CoverInfo YoutubeMusicTableModel::getCoverInfo(const QModelIndex& index) const {
    const YoutubeMusicTrack* pTrack = trackAtIndex(index);
    if (!pTrack || !m_pService->isCached(pTrack->videoId)) {
        return CoverInfo();
    }
    const TrackPointer pCachedTrack = m_pService->trackForCachedVideo(*pTrack);
    if (!pCachedTrack) {
        return CoverInfo();
    }
    return CoverInfo(pCachedTrack->getCoverInfo(), pCachedTrack->getLocation());
}

const QVector<int> YoutubeMusicTableModel::getTrackRows(TrackId trackId) const {
    QVector<int> rows;
    if (!trackId.isValid()) {
        return rows;
    }
    for (int row = 0; row < m_visibleTracks.size(); ++row) {
        const QModelIndex rowIndex = index(row, 0);
        if (getTrackId(rowIndex) == trackId) {
            rows.append(row);
        }
    }
    return rows;
}

void YoutubeMusicTableModel::search(const QString& searchText) {
    if (m_currentSearch == searchText) {
        return;
    }
    m_currentSearch = searchText;
    if (m_listKey == kSearchListKey) {
        // Search YouTube Music and replace the results.
        if (!searchText.trimmed().isEmpty()) {
            m_pService->search(searchText);
        } else {
            beginResetModel();
            m_allTracks.clear();
            m_visibleTracks.clear();
            endResetModel();
        }
        return;
    }
    // Filter the listed tracks locally.
    beginResetModel();
    updateVisibleTracks();
    endResetModel();
}

const QString YoutubeMusicTableModel::currentSearch() const {
    return m_currentSearch;
}

bool YoutubeMusicTableModel::isColumnInternal(int column) {
    Q_UNUSED(column);
    return false;
}

bool YoutubeMusicTableModel::isColumnHiddenByDefault(int column) {
    return column == COLUMN_YEAR;
}

const QList<int>& YoutubeMusicTableModel::searchColumns() const {
    return m_searchColumns;
}

bool YoutubeMusicTableModel::isColumnSortable(int column) const {
    return column >= 0 && column < NUM_COLUMNS;
}

QAbstractItemDelegate* YoutubeMusicTableModel::delegateForColumn(
        const int i, QObject* pParent) {
    Q_UNUSED(i);
    Q_UNUSED(pParent);
    return nullptr;
}

TrackModel::Capabilities YoutubeMusicTableModel::getCapabilities() const {
    return Capability::AddToAutoDJ |
            Capability::AddToTrackSet |
            Capability::LoadToDeck |
            Capability::LoadToPreviewDeck |
            Capability::LoadToSampler |
            Capability::Properties |
            Capability::Sorting;
}

QString YoutubeMusicTableModel::modelKey(bool noSearch) const {
    QString key = QStringLiteral("youtubemusic:") + m_listKey;
    if (!noSearch) {
        key += QStringLiteral(":") + m_currentSearch;
    }
    return key;
}

TrackModel::SortColumnId YoutubeMusicTableModel::sortColumnIdFromColumnIndex(
        int index) const {
    return m_sortColumnIdByColumnIndex.value(index, TrackModel::SortColumnId::Invalid);
}

int YoutubeMusicTableModel::columnIndexFromSortColumnId(
        TrackModel::SortColumnId sortColumn) const {
    if (sortColumn < TrackModel::SortColumnId::IdMin ||
            sortColumn >= TrackModel::SortColumnId::IdMax) {
        return -1;
    }
    return m_columnIndexBySortColumnId[static_cast<int>(sortColumn)];
}

bool YoutubeMusicTableModel::updateTrackGenre(
        Track* pTrack,
        const QString& genre) const {
    return m_pTrackCollectionManager->updateTrackGenre(pTrack, genre);
}

#if defined(__EXTRA_METADATA__)
bool YoutubeMusicTableModel::updateTrackMood(
        Track* pTrack,
        const QString& mood) const {
    return m_pTrackCollectionManager->updateTrackMood(pTrack, mood);
}
#endif // __EXTRA_METADATA__
