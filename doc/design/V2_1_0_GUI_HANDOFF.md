# Subtitle Studio v2.1.0-beta GUI 交接

本文件為 v2.1.0-beta 的 GUI 設計交接說明，涵蓋已接通的操作、資料與介面。功能分級見開發日誌，實機驗收清單尚未執行。 [開發日誌](../verification/V2_1_0_DEVELOPMENT.md)

## 功能入口與流程

| 操作 | 入口與流程 |
| --- | --- |
| 開啟、新增、儲存專案 | 「檔案」選單。Schema 1 可開啟並在儲存時升級，可另存保留舊檔。標題星號隨 QUndoStack 清潔狀態變動 |
| 連結影片 | 「開啟或重新連結影片」。成功載入後等待影格可視化編輯，等待背景探測確認後開啟影片輸出。失聯專案仍可管理原有字幕 |
| 預覽選取 | 啟用「編輯外框」，點影片內的可編輯文字框。先測上層字幕，其次測較低層可編輯字幕。空白清除選取，Ctrl+點切換字幕 ID。清單與時間軸同步 |
| 預覽拖曳 | 字框中央移動，角點依單一比例調整選取字級，左右控制點只改該字幕的文字區域寬度。Auto 字幕以原畫面字框初始化位置。按下取快照，放開提交，取消丟棄草稿 |
| 多筆移動 | 從任何已選可編輯字幕拖曳，整組使用同一平移向量，邊界取所有成員的交集。不同時段的手動字幕可由個別排版取得範圍。無法量測的 Auto 字幕使位置操作整批停止 |
| 文字與右鍵 | 預覽字框雙擊進入多行文字編輯。右鍵可編輯文字、樣式、定位、重設定位、複製／貼上樣式及刪除。空白與鎖定框沒有該字幕的命中選單 |
| 定位屬性 | 「字幕定位與文字區域」單筆設定 Auto／Manual、錨點、X/Y、寬／高與換行。手動位置保存可見結果。「重設字幕定位」清空定位欄位並回 Auto。「重設字幕樣式與定位」同時移除字幕的樣式覆寫 |
| 樣式屬性 | 「專案字幕樣式」「軌道樣式」「選取字幕樣式」。示例採用共用排版，當前影格視情況顯示草稿。確定後才寫入專案。單欄可維持原設定、指定覆寫或恢復繼承，亦可清除所有覆寫 |
| 樣式複製 | 單選「複製字幕樣式」，再選一筆以上可編輯字幕貼上。保存完整有效樣式為各欄覆寫。「將字幕樣式設為所屬軌道預設」把一筆字幕的有效樣式寫到其所屬軌道 |
| 對齊與分布 | 兩筆以上可左、中、右或上、中、下對齊。三筆以上可水平／垂直等距分布。分布以組內最外邊界為準，空間不足時整批停止 |
| 吸附 | 「畫面吸附（Alt 暫停）」預設開啟。平移吸附群組邊或中心，側邊控制點吸附拖曳的一側。來源是影片框、安全區、中心與其他可見字幕框。等距時優先採較小座標 |
| 軌道 | 軌道選單支援新增、刪除、改名、上下移、樣式、可見、鎖定、影片輸出。刪除可用時將字幕移至前一軌，首軌改移至下一軌。保留已有的 cue 覆寫及相異的原有效樣式 |
| 清單、時間軸與 SRT | 清單支援文字與時間欄直接編輯。時間軸支援編修起訖與跨軌、播放指標定位、縮放、時間吸附與自動跟隨。普通字幕剪貼攜帶相對時間、軌道間距、定位、覆寫。分割的兩段保留外觀並各配新 ID。SRT 支援純文字與時間的交換 |
| 純輸出預覽 | 關閉「編輯外框」。字幕集合切換至 `exportEnabled`，時間優先使用畫面 PTS。外框、控制點與吸附線離開畫面 |
| MP4 輸出 | 「檔案 → 輸出影片」，指定目標檔、畫質和音訊。工作顯示進度與取消操作，最後回報結果。探測失敗時從「設定 FFmpeg／重新讀取影片資訊」重試，來源已變更時重新連結 |

滑鼠四角等比例調整的是參考字級。左右側改的是分行寬度。多選移動保持相對距離，批次字級共用係數，單筆結果四捨五入為整數。編輯手勢及屬性編輯期間暫停播放，結束後維持暫停。取消、選取、視窗尺寸與播放狀態均無歷史指令。

## 屬性與繼承

專案保存完整樣式。軌道層與字幕層可逐欄繼承，解析順序為專案 → 軌道 → 字幕。混合值涵蓋有效值相異及繼承／覆寫狀態相異。預設選項「保留」可維持混合值。空物件代表全部繼承。以下數值以 1080p 參考高度計算，比例欄位例外。

| 屬性 | 範圍與預設 |
| --- | --- |
| 字型、字級、字重 | 字型名稱 1–128 字元，預設 Sans Serif。字級整數 12–96，預設 36。字重整數 1–1000，預設 600，700 可呈現粗體意圖 |
| 斜體、底線、刪除線 | 獨立布林，預設關閉 |
| 文字色、描邊色、描邊寬度 | 色值含 alpha，預設白／黑且不透明。描邊 0–24，預設 3 |
| 字距、行距、堆疊間距 | −6–48（預設 0），0–108（4），0–108（12） |
| 水平／垂直對齊 | 兩者預設置中。水平影響各行在框內的位置，垂直對齊作用於指定文字區域高度的字框 |
| 水平、垂直內距 | 各 0–108，預設 12、6 |
| Auto 水平中心、水平與垂直安全邊界 | 中心 0–1，預設 0.5。邊界各 0–0.45，預設 0.05 |
| 背景色、背景內距、圓角 | 預設透明，內距及圓角各 0–48，預設 0 |
| 陰影色、水平／垂直偏移、模糊 | 預設透明，偏移各 −48–48，模糊 0–12，數值預設 0 |
| 字幕定位 | Auto／Manual 預設 Auto。X/Y 各 0–1，預設 0.5、0.95。九宮格錨點預設下中。寬 0 或 0.02–1，高 0–1，兩者預設 0。自動換行預設開啟 |
| 軌道狀態 | `visible` 預設開啟，`locked` 預設關閉，`exportEnabled` 預設開啟 |

合法零值、false、透明色都可以是覆寫。色碼格式 `#AARRGGBB`，色彩選擇器可操作 alpha。使用實際替代字型時提供原家族與替代家族訊息。編輯層顯示邊界限制、內容溢出和吸附位置。 [Schema 2 欄位規格](../technical/PROJECT_FORMAT.md)

## 快捷鍵與控制

| 範圍 | 按鍵與操作 |
| --- | --- |
| 預覽焦點 | 左鍵選取／拖曳，Ctrl+左鍵切換選取，雙擊文字，右鍵開操作，Delete 刪除，Esc 取消手勢，方向鍵微調 1 px，Shift+方向鍵微調 10 px，Alt 暫停畫面吸附 |
| 清單及時間軸焦點 | Delete 刪除，Ctrl+C／X／V 字幕剪貼，Ctrl+點切換選取，清單支援 Shift 範圍選取。時間軸 Alt+拖曳強制移動，Esc 取消時間軸拖曳 |
| 時間軸縮放與捲動 | 滾輪或 Ctrl+滾輪縮放，Shift+滾輪水平捲動，Alt+滾輪或在軌道標籤區滾動進行垂直捲動 |
| 專案 | Ctrl+N 新增，Ctrl+O 開啟，Ctrl+S 儲存，Ctrl+Shift+S 另存，Ctrl+Z 復原，Ctrl+Y／Ctrl+Shift+Z 重做 |
| 播放與全螢幕 | F1 記錄開始，F2 在播放位置建立字幕。用預覽控制切換全螢幕；Esc 在無手勢時回復 |
| 文字輸入 | 編輯欄位與對話框保留原生游標、選取、Undo／Redo、剪貼及刪除 |

## 啟用、停用與回饋

| 狀態 | 控制行為 |
| --- | --- |
| 無影片／空專案 | 專案及軌道樣式可用，有字幕時可編輯清單與運用 SRT。影片播放、全螢幕、圖面定位、建立／貼上新字幕與影片輸出依媒體需求停用 |
| 影片載入中／探測中 | `mediaState` 顯示播放器狀態，`mediaInspectionState` 顯示輸出探測狀態。具有實際影格才可執行圖面操作 |
| 探測失敗／來源變更 | 已有 Qt 影格仍可播放編輯。影片輸出停用，探測狀態的工具提示有原因。支援 FFmpeg 路徑調整／重試，來源變更需重新連結 |
| 鎖定 | 清單欄唯讀，時間軸可選取但不能裁切或拖入鎖定軌，預覽略過鎖定字幕的命中。剪下、刪除、移動、批次編輯和替換涵蓋鎖定項目時整批停止。仍可複製、解鎖、切換可見／輸出及復原歷史 |
| 隱藏／輸出停用 | 編輯預覽按可見旗標篩選，純輸出預覽按輸出旗標篩選。清單和時間軸保留所有軌道，SRT 保留所有字幕 |
| 單選／多選 | 樣式複製、設定軌道預設、定位對話框各有單筆限制。兩筆以上可對齊，三筆以上可分布。無法取得合法位置時顯示原因 |
| 草稿、錯誤與取消 | 需要明確提交；手勢失焦、Resize、換片、失去滑鼠擷取、選取變更或 Esc 回復正式資料。非法屬性停用確定。文字溢出有預覽提示，輸出準備會回報發生時間並中止 |
| 輸出中 | 進度對話框供取消，提交前檢查來源與目標。完成顯示結果，可開啟影片或所在資料夾 |

## API、事件與物件名稱

| 層級 | 連接方式 |
| --- | --- |
| `MainWindow` | `selectedCueIds()`、`selectCueId(id,toggle,keepSelection)`、`updatePreviews(position)` 維持選取和預覽。 `changeCues(label,before,after)`、`changeTrack(label,track)`、`changeSubtitleStyle(style)` 接收已確認的資料。保持 `trackEditable(id)` 及鎖定檢查於命令入口 |
| `SubtitleEditor` | 預覽的事件過濾器管理滑鼠及鍵盤手勢與草稿。 `caption(cue,track)` 提供編輯模式的有效輸入，`previewTime()` 回傳暫存時間，`cancelGesture()` 回復展示，`selectionChanged()` 核對 ID，`updateActions()` 更新控制可用性 |
| `VideoPreviewWidget` | `videoRect()`、`captionLayout()`、`captionRect(box)`、`hitCaption(position)` 提供圖面幾何與命中。 `setCaptions`、`setSelectedCaptions`、`setEditingGuides`、`setSnapGuides` 接收顯示狀態。signal 包含 `framePresented()`、`geometryChanged()`、`guidesChanged()`、`renderStatusChanged()`、`overflowChanged(bool)` |
| `TimelineWidget` | `setSelection(QSet<quint64>)` 使用 ID。 `selectionRequested(id,toggle)`、`editRequested(id)`、`contextRequested(global,id,time,trackId)` 觸發主視窗。 `cuePreviewRequested`、`cueEditRequested` 提供 ID、開始、結束與軌道。 `editCancelled()` 清除草稿 |
| `SubtitleRenderer` | `resolve`、`layout`、`paint`、`rasterize` 與參考座標、錨點轉換。可調整控制項和操作導引，由共用模組維持排版與實際輸出一致 |
| `VideoExporter` | `inspectionFinished(revision,info,error)`、`statusChanged(text)`、`progress(percent)`、`finished(success,message)`。輸出接受正式 cues、tracks 及設定值的工作快照 |

下列名稱供現有查找、可及性與驗收重用。

- 主區域與狀態包含 `subtitleTable`、`timelineWidget`、`videoWidget`、`previewAspectContainer`、`previewFullscreen`、`previewGuides`、`previewOverflow`、`mediaPlayer`、`mediaState`、`mediaInspectionState`、`fullscreenButton`。
- 時間軸與軌道包含 `trackSelector`、`timelineZoom`、`snapping`、`autoFollow`；軌道動作包含 `actionTrackStyle`、`actionTrackVisible`、`actionTrackLocked`、`actionTrackExportEnabled`。
- 字幕動作包含 `actionEditCue`、`actionRemoveCue`、`actionCopyCues`、`actionCutCues`、`actionPasteCues`、`actionSplitCue`、`actionMarkStart`、`actionMarkEnd`、`actionProjectSubtitleStyle`、`actionCueStyle`、`actionCuePlacement`、`actionResetCuePlacement`、`actionResetCueAppearance`、`actionCopyCueStyle`、`actionPasteCueStyle`、`actionCueStyleToTrack`、`actionScaleCueFonts`、`actionVisualSnapping`。
- `cueArrangementMenu` 包含 `actionAlignCueLeft`、`actionAlignCueCenterX`、`actionAlignCueRight`、`actionAlignCueTop`、`actionAlignCueCenterY`、`actionAlignCueBottom`、`actionDistributeCueX`、`actionDistributeCueY`。
- `subtitleStyleDialog` 使用 `styleMode_<欄位>`、`styleValue_<欄位>`、`styleInheritAll`、`subtitleStyleStatus`。 `subtitlePlacementDialog` 使用 `placementMode`、`placementX`、`placementY`、`placementAnchor`、`placementWidth`、`placementHeight`、`placementWrap`。
- 檔案與歷史包含 `actionOpenProject`、`actionSaveAs`、`actionExportSrt`、`actionExportVideo`、`actionUndo`、`actionRedo`。

## 驗收與已知限制

- 驗證全螢幕與不同 DPI 的命中、焦點、Esc 優先順序，以及快速連續手勢。測試重疊時命中上層可編輯字幕，普通播放仍保留選取 ID。
- 驗證混合值、透明色、字型替代、換行與長文。用鎖定軌道跨預覽、清單、時間軸、剪貼、SRT 替換及批次編輯操作，逐一核對整批停止。
- 驗證換影片、大幅不同長寬比與手動字框邊界，並實際比較純輸出預覽和 MP4。多影片流採保守拒絕，需單一可辨識影片流。Qt 與 FFmpeg 各自解碼特殊媒體的實機一致性尚待驗收。
- 多選樣式示例使用第一筆選取項目的有效樣式。畫面吸附切換屬於本次執行狀態。現有多行文字與 SRT 編輯沿用空白行限制。

已實作項目與靜態審查範圍見 [V2_1_0_DEVELOPMENT.md](../verification/V2_1_0_DEVELOPMENT.md)。
