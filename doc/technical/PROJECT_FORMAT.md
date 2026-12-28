# SSP 專案格式（Schema 2）

`.ssp` 是 UTF-8 JSON 專案檔（適用於 v2.1.0-beta 至目前版本）。現行版本可讀取 Schema 1 與 Schema 2，儲存時一律寫入整數 `schemaVersion: 2` 並更新 `appVersion`。載入 Schema 1 會於記憶體自動遷移，原檔可透過「另存專案」保留；舊版應用程式可能無法開啟 Schema 2。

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

### Schema 1 歷史格式（v1.4.0-beta ～ v2.0.5-beta）

`.ssp` Schema 1 為 UTF-8 JSON，`format` 固定為 `SubtitleStudioProject`，`schemaVersion` 為整數 `1`（獨立於應用程式版本號）。不支援的 Schema 版本會直接拒絕載入並保留目前文件。

| 欄位 | 型別與規則 |
| --- | --- |
| `format` | 字串，必須為 `SubtitleStudioProject` |
| `schemaVersion` | 整數，必須為 `1` |
| `appVersion`、`name` | 字串（建立版本與專案名稱） |
| `videoPath` | 字串，優先儲存相對專案目錄的路徑（可為空，跨磁碟機時保留絕對路徑） |
| `tracks` | 非空有序陣列，每項為 `{id: integer, name: nonempty string}` |
| `cues` | 字幕陣列，每項為 `{id, trackId, startMs, endMs, text}` |
| `position` | 播放位置（整數毫秒，`0`～`3599999999999`） |
| `zoom` | 時間軸縮放比例（整數 `1`～`1000000` ms/px） |
| `snapping`、`autoFollow` | 時間吸附與自動跟隨，布林值 |
| `selectedTrack` | 參照既有軌道 ID 的整數 |
| `nextCueId`、`nextTrackId` | 正整數，各自必須大於目前全部對應 ID |

- **相容性與驗證**：ID 須於各自集合內唯一且落在 JSON 精確整數範圍（`1`～`9007199254740991`）；接受未知附加欄位，缺少必填欄位、型別錯誤、重複 ID、懸空軌道參照或無效 UTF-8／JSON 皆拒絕載入。舊檔中的重複軌道名稱保留原 ID 與字幕關聯，於介面提示並以 `#ID` 區分。
- **儲存與媒體**：載入時不強制媒體檔案存在，亦不複製或嵌入影片；儲存前先完整驗證，再透過 `QSaveFile` 原子寫入。SRT 匯出不改變專案路徑與未儲存狀態。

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

#### v2.0.5-beta 專案字幕樣式擴充（Schema 1 相容）

v2.0.5-beta 維持 `schemaVersion: 1`，新增可選頂層物件 `subtitleStyle`。舊檔若缺少此欄位，載入時採內建樣式（1080p 基準字級 `36`）；若存在此物件則須包含所有必填樣式欄位且數值合法，否則拒絕載入並保留原專案：

| 欄位 | 格式 |
| --- | --- |
| `family`、`size`、`weight` | 非空字型名稱（最多 128 字元）、整數 12–96、Qt 字重整數 1–1000 |
| `textColor`、`outlineColor`、`outlineWidth` | `#AARRGGBB` 顏色與 0–24 參考像素描邊 |
| `horizontalAlignment` | Qt 水平對齊值：`1`（靠左）、`2`（靠右）、`4`（置中） |
| `position` | 水平錨點 `0`–`1` |
| `lineSpacing`、`trackSpacing`、`horizontalPadding`、`verticalPadding` | 各 `0`–`108` 參考像素 |
| `safeHorizontal`、`safeVertical` | 單側安全邊界比例 `0`–`0.45` |

所有數值須為有限值；SRT 格式不包含上述樣式欄位。
