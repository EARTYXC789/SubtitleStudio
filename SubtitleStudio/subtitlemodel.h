#pragma once

#include <QColor>
#include <QFont>
#include <QHash>
#include <QMap>
#include <QSet>
#include <QString>
#include <QVariant>
#include <QVector>
#include <QtGlobal>

// ============================================================================
// 版本資訊與軌道配色
// ============================================================================

namespace StudioVersion {
inline constexpr const char *number  = "3.0.1";
inline constexpr const char *display = "v3.0.1-beta";
} // namespace StudioVersion

// 依穩定軌道 ID 以黃金角（約 137°）換算色相，重新開啟專案或調整軌道順序皆維持相同配色。
inline QColor subtitleTrackColor(quint64 id)
{
    return QColor::fromHsv(int((id % 360 * 137) % 360), 155, 245);
}

// ============================================================================
// 字幕樣式與三層繼承模型（專案預設 → 軌道覆寫 → 單筆字幕覆寫）
// ============================================================================

// 所有像素型距離（字級、描邊、內距、間距、陰影）皆以 1080p 顯示參考高度為基準單位。
struct SubtitleStyle {
    QString family = QStringLiteral("Sans Serif");
    int size = 36;
    QFont::Weight weight = QFont::DemiBold;
    QColor textColor = Qt::white;
    QColor outlineColor = Qt::black;
    qreal outlineWidth = 3;
    Qt::Alignment horizontalAlignment = Qt::AlignHCenter;
    qreal position = 0.5;
    qreal lineSpacing = 4;
    qreal trackSpacing = 12;
    qreal horizontalPadding = 12;
    qreal verticalPadding = 6;
    qreal safeHorizontal = 0.05;
    qreal safeVertical = 0.05;
    bool italic = false;
    bool underline = false;
    bool strikeOut = false;
    qreal letterSpacing = 0;
    Qt::Alignment verticalAlignment = Qt::AlignVCenter;
    QColor backgroundColor = Qt::transparent;
    qreal backgroundPadding = 0;
    qreal backgroundRadius = 0;
    QColor shadowColor = Qt::transparent;
    qreal shadowX = 0;
    qreal shadowY = 0;
    qreal shadowBlur = 0;

    bool operator==(const SubtitleStyle &rhs) const;
    bool operator!=(const SubtitleStyle &rhs) const { return !(*this == rhs); }
};

// 稀疏樣式覆寫表：鍵存在即代表明確覆寫（包含 0、false 與全透明色等合法值）。
using SubtitleStyleOverride = QMap<QString, QVariant>;

namespace SubtitleStyles {

inline const QString automaticFontFamily = QStringLiteral("Arial, PMingLiU");
inline constexpr int defaultCueSize = 72;
inline constexpr QFont::Weight defaultCueWeight = QFont::ExtraBold;

enum class Type {
    Family,
    Integer,
    Decimal,
    Boolean,
    Color,
    Horizontal,
    Vertical
};

// 樣式欄位中繼描述：統一驅動驗證、JSON 編解碼與樣式對話框表單生成。
struct Property {
    const char *key;
    const char *label;
    Type type;
    qreal minimum;
    qreal maximum;
    QVariant (*read)(const SubtitleStyle &);
    void (*write)(SubtitleStyle &, const QVariant &);
};

const QVector<Property> &properties();
bool valid(const Property &property, const QVariant &value);
SubtitleStyle resolve(const SubtitleStyle &base, const SubtitleStyleOverride &overrides);
SubtitleStyle resolveLayered(const SubtitleStyle &projectStyle,
                             const SubtitleStyleOverride &trackOverrides,
                             const SubtitleStyleOverride &cueOverrides);
SubtitleStyleOverride all(const SubtitleStyle &style);

} // namespace SubtitleStyles

// ============================================================================
// 正規化定位與字幕／軌道資料結構
// ============================================================================

// 定位座標與區域寬高皆以影片可見畫面比例（0.0 ~ 1.0）正規化儲存，跨解析度維持一致比例。
struct SubtitlePlacement {
    enum Anchor {
        TopLeft, Top, TopRight,
        Left,    Center, Right,
        BottomLeft, Bottom, BottomRight
    };

    bool manual = false;
    qreal x = 0.5;
    qreal y = 0.95;
    Anchor anchor = Bottom;
    qreal width = 0;   // 0 代表使用安全邊界寬度並依文字自然寬度排版。
    qreal height = 0;  // 0 代表依量測文字高度自動適配。
    bool wrap = true;

    bool operator==(const SubtitlePlacement &rhs) const
    {
        return manual == rhs.manual
            && x == rhs.x
            && y == rhs.y
            && anchor == rhs.anchor
            && width == rhs.width
            && height == rhs.height
            && wrap == rhs.wrap;
    }
    bool operator!=(const SubtitlePlacement &rhs) const { return !(*this == rhs); }

    static constexpr qreal minimumWidth = 0.02;
};

// 單筆字幕資料：時間以整數毫秒儲存（突破 QTime 24 小時上限），區間採左閉右開 [startMs, endMs)。
struct SubtitleItem {
    int number = 1;
    qint64 startMs = 0;
    qint64 endMs = 2000;
    QString text;
    quint64 trackId = 1;                     // SRT 預設匯入至第 1 軌，專案檔則保留實際軌道 ID。
    quint64 id = 0;                          // 穩定唯一識別碼，與檢視清單顯示編號獨立。
    SubtitleStyleOverride styleOverride{};
    SubtitlePlacement placement{};

    static QString formatTime(qint64 ms);
    static bool parseTime(const QString &text, qint64 &ms);
};

// 字幕軌道：QVector 排列順序即為視覺圖層順位（索引 0 為最上層）；穩定 ID 重排後不變且不重用。
struct SubtitleTrack {
    quint64 id = 1;
    QString name = QStringLiteral("S1");
    SubtitleStyleOverride styleOverride{};
    bool visible = true;        // 是否顯示於編輯預覽與互動命中。
    bool locked = false;        // 是否鎖定並禁止任何編輯修改。
    bool exportEnabled = true;  // 是否繪入純輸出預覽與最終 MP4 影片。
};

inline int subtitleTrackIndex(const QVector<SubtitleTrack> &tracks, quint64 id)
{
    for (int i = 0; i < tracks.size(); ++i) {
        if (tracks[i].id == id) {
            return i;
        }
    }
    return -1;
}

// 建立軌道 ID 對 0 起算順位的雜湊查表；未知 ID 的回退值由各呼叫端依語意指定。
QHash<quint64, int> subtitleTrackRanks(const QVector<SubtitleTrack> &tracks);

inline bool subtitleTrackNameValid(const QVector<SubtitleTrack> &tracks,
                                   const QString &name,
                                   quint64 except = 0,
                                   bool preserveLegacyNames = false)
{
    const QString trimmedName = name.trimmed();
    if (trimmedName.isEmpty()) {
        return false;
    }
    // Schema 1 歷史專案允許同名軌道，載入時保留原名並以穩定 ID 區分歸屬。
    if (preserveLegacyNames) {
        return true;
    }
    for (const auto &track : tracks) {
        if (track.id != except && track.name.trimmed() == trimmedName) {
            return false;
        }
    }
    return true;
}

inline QString subtitleTrackLabel(const SubtitleTrack &track)
{
    return QStringLiteral("%1 [#%2]").arg(track.name).arg(track.id);
}

// ============================================================================
// 時間範圍驗證政策與時間區段索引（SubtitleLookup）
// ============================================================================

namespace SubtitleTimePolicy {

// SRT 支援上限（1,000,000 小時 = 3,600,000,000,000 毫秒，開區間上界）。
constexpr qint64 limit = 3600000000000LL;

inline bool valid(qint64 start, qint64 end)
{
    return start >= 0 && end > start && end < limit;
}

// 已載入影片時禁止新增超出影片結尾的時間區段；但既有超界字幕允許保留原時間，或向內縮減超界範圍。
inline bool editAllowed(qint64 start, qint64 end,
                        qint64 oldStart, qint64 oldEnd,
                        qint64 mediaDuration = -1)
{
    if (!valid(start, end)) {
        return false;
    }
    if (mediaDuration < 0 || end <= mediaDuration) {
        return true;
    }
    if (start == oldStart && end == oldEnd) {
        return true;
    }
    return oldEnd > mediaDuration
        && end <= oldEnd
        && qMax(start, mediaDuration) >= qMax(oldStart, mediaDuration);
}

} // namespace SubtitleTimePolicy

// 預覽與影片輸出共用的字幕優先順序：上層軌道優先 → 同軌較晚開始優先 → 同起點較後模型列優先。
bool subtitlePriorityBefore(int trackA, qint64 startA, int rowA,
                            int trackB, qint64 startB, int rowB);

// 字幕時間查找索引：提供單一最優先列查找（find）與多軌同時活動列增量掃描（findAll）。
class SubtitleLookup {
public:
    // 獨立的活動事件掃描游標：讓播放器時間線與實際已呈現影格 PTS 可各自增量前進而不互相干擾。
    class ActiveCursor {
        friend class SubtitleLookup;
        const SubtitleLookup *owner = nullptr;
        quint64 revision = 0;
        QSet<int> rows;
        int nextEvent = 0;
        qint64 lastTime = -1;
    };

    void rebuild(const QVector<SubtitleItem> &items, const QVector<SubtitleTrack> &tracks = {});
    QSet<int> findAll(qint64 time);
    QSet<int> findAll(qint64 time, ActiveCursor &position) const;
    int find(qint64 time);

private:
    struct Segment {
        qint64 start;
        int row;
    };
    struct ActiveEvent {
        qint64 time;
        int row;
        bool start;
    };

    QVector<Segment> segments;
    int cursor = -1;
    QVector<ActiveEvent> allEvents;
    ActiveCursor playhead;
    quint64 revision = 0;
};
