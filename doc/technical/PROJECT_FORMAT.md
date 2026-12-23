# Project format — v2.0.5-beta

`.ssp` contains UTF-8 JSON. `format` is `SubtitleStudioProject`; `schemaVersion`
is the integer 1, independent of application version. Unsupported schemas are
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
