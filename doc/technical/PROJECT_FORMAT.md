# SSP 專案格式 — v2.1.0-beta

`.ssp` 是 UTF-8 JSON。這版可讀取 Schema 1 和 2，儲存一律寫入整數 `schemaVersion: 2`，並更新 `appVersion`。載入 Schema 1 會遷移到記憶體，原檔可用「另存專案」保留。舊版應用程式可能無法開啟 Schema 2。

### Schema 2 根物件

| 欄位 | 型別及規則 |
| --- | --- |
| `format`、`schemaVersion` | 字串 `SubtitleStudioProject`、整數 2 |
| `appVersion`、`name` | 字串 |
| `videoPath` | 字串，可空。相對路徑以專案目錄為基準。儲存／另存重新計算相對路徑，跨磁碟機可保留絕對路徑 |
| `tracks` | 由頂至底排序、至少一筆的軌道陣列 |
| `cues` | 文件順序的字幕陣列 |
| `subtitleStyle` | 完整樣式物件，每一個樣式欄位必填 |
| `position`、`zoom` | 播放位置毫秒，整數 0–3599999999999。時間軸毫秒／像素，整數 1–1000000 |
| `snapping`、`autoFollow` | 時間軸吸附及跟隨，布林值 |
| `selectedTrack` | 既有軌道 ID |
| `nextCueId`、`nextTrackId` | 各自必須大於目前全部對應 ID |

軌道保存 `id`（唯一 ID）、`name`（非空字串）、可省略的 `styleOverride`、`visible`、`locked`、`exportEnabled`。旗標為布林，依序預設 `true/false/true`。保留舊檔的重名軌道與原 ID 關聯。

字幕保存 `id`、`trackId`、`startMs`、`endMs`、`text`、可省略的 `styleOverride` 與 `placement`。ID 為 1–9007199254740991 的整數，軌道與字幕在各自陣列內唯一。時間滿足 `0 ≤ startMs < endMs < 3600000000000`。文字是純文字，可含 Unicode 與換行。顯示編號由文件順序重建。

| `placement` 欄位 | 型別、範圍與預設 |
| --- | --- |
| `mode` | 定位物件存在時必填，字串 `auto`／`manual`。省略整個物件時為 Auto |
| `x`、`y` | 0–1，以影片左上為原點，預設 0.5、0.95。Manual 使用這個錨點位置 |
| `anchor` | `topLeft`、`top`、`topRight`、`left`、`center`、`right`、`bottomLeft`、`bottom`、`bottomRight`，預設 `bottom` |
| `width` | 0 表示依文字和安全邊界量測，其餘為影片寬度的 0.02–1，預設 0 |
| `height` | 0 表示依文字量測，其餘為影片高度的 0–1，預設 0 |
| `wrap` | 布林，預設 `true`。關閉時仍處理明確換行 |

同一個 `SubtitleStyles::properties()` 欄位定義用於驗證、屬性介面與樣式解析。 `styleOverride` 物件可為空，省略個別鍵即繼承上層。數值欄位只接受有限 JSON 數字。色碼採 `#AARRGGBB`，文字與描邊等透明度各自存在該色碼。

| 樣式欄位 | 範圍 | 內建預設 |
| --- | --- | --- |
| `family` | 非空字串，最多 128 字元，排除控制字元 | Sans Serif |
| `size`、`weight` | 整數 12–96、1–1000，字重沿用 Qt | 36、600 |
| `italic`、`underline`、`strikeOut` | 布林 | false |
| `textColor`、`outlineColor` | 色碼 | `#FFFFFFFF`、`#FF000000` |
| `outlineWidth`、`letterSpacing` | 0–24、−6–48 | 3、0 |
| `horizontalAlignment` | 整數 1 靠左、2 靠右、4 置中 | 4 |
| `verticalAlignment` | 整數 32 靠上、64 靠下、128 置中（固定高度時使用） | 128 |
| `position` | Auto 的水平中心 0–1 | 0.5 |
| `lineSpacing`、`trackSpacing` | 各 0–108 | 4、12 |
| `horizontalPadding`、`verticalPadding` | 各 0–108 | 12、6 |
| `safeHorizontal`、`safeVertical` | 單側影片比例，各 0–0.45 | 0.05、0.05 |
| `backgroundColor`、`shadowColor` | 色碼 | `#00000000` |
| `backgroundPadding`、`backgroundRadius` | 各 0–48 | 0 |
| `shadowX`、`shadowY` | 各 −48–48 | 0 |
| `shadowBlur` | 0–12 | 0 |

字級、描邊、間距、內距、圓角和陰影使用高 1080 的顯示參考單位。色碼透明時對應背景或陰影的內距／模糊沒有渲染效果。Qt 選取實際字型，預覽提供字型替代訊息。

解碼限 128 MiB，接受未知附加欄位並檢查已知欄位型別、枚舉、範圍、ID、時間及軌道參照。通過驗證後才套用專案。儲存先驗證序列化資料，再以 QSaveFile 提交。超長文字可保留在專案中，渲染達到文字量或範圍上限時回報。普通字幕剪貼簿格式 v2 攜帶覆寫與定位，v1 貼上以繼承和 Auto 為預設。樣式剪貼簿的有效樣式僅在本次程式執行期間保留。畫面吸附、選取、全螢幕、歷史與探測狀態屬於執行時狀態。

SRT 保留文字與毫秒時間，照開始時間、軌道順序及 ID 匯出所有字幕。Schema 的樣式、位置、軌道旗標及 ID 只由 SSP 保存。

### Schema 1 歷史格式

`.ssp` contains UTF-8 JSON. `format` is `SubtitleStudioProject`; `schemaVersion`
was the integer 1, independent of application version. Unsupported schemas are
rejected before changing the output object. Future migrations must explicitly
validate and convert into a temporary document before applying it.

| Field | Type / constraint |
| --- | --- |
| format | string, exactly SubtitleStudioProject |
| schemaVersion | integer, exactly 1 |
| appVersion | string identifying creator |
| name | string |
| videoPath | string, relative to project directory preferred; empty allowed |
| tracks | nonempty ordered array of {id: integer, name: nonempty string} |
| cues | array of {id: integer, trackId: integer, startMs: integer, endMs: integer, text: string} |
| position | integer milliseconds, 0 through 3599999999999 |
| zoom | integer milliseconds per pixel, 1 through 1000000 |
| snapping, autoFollow | booleans |
| selectedTrack | integer referencing an existing track |
| nextCueId, nextTrackId | positive integers greater than all corresponding IDs |

IDs must be unique within their respective collection and between 1 and
9007199254740991 inclusive, to retain exact JSON numeric interoperability.
Display numbers are regenerated from document order and are not identities.
Cue times satisfy 0 <= startMs < endMs < 3600000000000. The codec does not clamp
cues to video duration. Unicode and multiline strings are preserved.
Unknown additional fields are accepted; missing or incorrectly typed required
fields, duplicate IDs, dangling track references and invalid UTF-8/JSON fail.

Loading resolves relative video paths against the project directory without
requiring that the media exists. Saving recalculates a relative path for the
new project location (including Save As); QDir retains absolute paths when a
relative path cannot be represented. Video bytes are never copied or embedded.
The GUI displays missing-media guidance and supports relinking without rebuilding the document. Playback restoration waits for successful loading, duration and seekability.

Saving validates first, then uses QSaveFile for atomic replacement. Only a
successful commit counts as a successful save. The caller remains responsible
for updating its path and history clean state after success.

SRT can exchange cue text and times, but cannot represent track identity,
ordering, project settings or cue identity. The GUI separates SRT exchange from project save; export never changes the project path or clean state.

```json
{
  "format": "SubtitleStudioProject",
  "schemaVersion": 1,
  "appVersion": "v1.4.0-beta",
  "name": "Example",
  "videoPath": "media/video.mp4",
  "tracks": [{"id": 1, "name": "S1"}],
  "cues": [{"id": 1, "trackId": 1, "startMs": 100, "endMs": 2100, "text": "Hello\nWorld"}],
  "position": 0,
  "zoom": 50,
  "snapping": true,
  "autoFollow": true,
  "selectedTrack": 1,
  "nextCueId": 2,
  "nextTrackId": 2
}
```

Schema 1 is unchanged in v1.5.2-beta. Track names must be nonblank. Legacy duplicate
names remain accepted and are preserved with their IDs and cue references; the GUI
warns and labels selectors with #ID. New/renamed tracks reject duplicate trimmed
names. Colors are derived from IDs and are not serialized. Existing zoom values
1..1000000 remain readable; normal wheel zoom is 1..1000 subject to the safe integer
scroll range. Fullscreen and clipboard state are not stored in projects.

## v2.0.0-beta

字幕外框依文字與內距獨立量測，最大為 Fit 影片寬度 90%，最低字型 10 logical pixels。略過無法容納的字幕後繼續排列，保留溢出提示。無有效影片時禁止剪下，保留複製及文字編輯器原生操作。一般及全螢幕共用排列邏輯；schema 1 與 SRT 不變。

未來版本待處理：影片搬移後自動搜尋及立即重新連結；不同路徑重新連結時保留播放位置。

本版僅靜態檢查，未建置或執行測試。

Video export in v2.0.0-beta does not change schema 1. Export settings are local
QSettings preferences, not project fields. Cue IDs, track IDs, millisecond times,
undo history and dirty state are never rewritten by export. Duration clipping
and ASS time rounding affect only the temporary export copy.

v2.0.1-beta keeps schema 1 unchanged. Refactoring the codec into projectfile.cpp
changes translation-unit boundaries only. Export-specific metadata, selected audio
and job snapshots remain outside SSP; source cue IDs, times and order stay intact.

The v2.0.4-beta 1080p reference subtitle size is a local application preference in QSettings. It requires no SSP or SRT field, and the schema remains 1.

## v2.0.5-beta 專案字幕樣式

Schema 仍為 1。新增可選的頂層 subtitleStyle 物件。舊檔若無此物件，會採內建樣式與 1080p 基準字級 36。若出現此物件，欄位須完整，非法資料會使載入失敗並保留目前文件。新版儲存時寫入樣式。在舊版應用程式重新儲存，新欄位可能被捨棄。

| 欄位 | 格式 |
| --- | --- |
| family、size、weight | 非空字型名稱（最多 128 字元）、整數 12–96、Qt 字重整數 1–1000 |
| textColor、outlineColor、outlineWidth | #AARRGGBB 顏色與 0–24 參考像素的描邊 |
| horizontalAlignment | Qt 左／右／水平置中值 1、2、4 |
| position | 水平錨點 0–1 |
| lineSpacing、trackSpacing、horizontalPadding、verticalPadding | 0–108 參考像素 |
| safeHorizontal、safeVertical | 單側安全邊界比例 0–0.45 |

所有數字須為有限值。樣式屬於整個專案。SRT 不包含這些欄位。
