# 開發者指南與架構 — v2.3.3-beta

## 從哪裡開始讀

正式原始碼、CMake／qmake 專案及 Qt Designer 表單在 `SubtitleStudio/`。回歸測試與測試資料在 `SubtitleStudio/tests/`，使用指南、專案格式、版本與驗證紀錄在 `doc/`。

1. 從 `main.cpp` 進入。`QApplication` 設定名稱與版本，顯示 `MainWindow` 後進入 Qt 事件迴圈。接著閱讀 `MainWindow` 建構子、`setupPlayer()` 與 `setupTimeline()`，了解表格、播放和時間軸的訊號接線。
2. 讀 `SubtitleItem`、`SubtitleTrack`、`SubtitleTimePolicy` 和 `SubtitleLookup`，再看 `MainWindow::changeCues()` 如何用穩定字幕 ID 套用修改與復原。字幕時間採毫秒及半開區間 `[startMs, endMs)`。清單列號屬於檢視，選取與歷史以 ID 對應資料。
3. 接著追 `MainWindow::syncPosition()`、`updatePreviews()` 和 `TimelineWidget::updateDrag()`。播放器位置驅動時間軸與表格高亮。影格 PTS 可驅動畫面字幕，播放位置與影格各有查找游標。時間軸以像素追蹤滑鼠，將拖曳提案換成毫秒後才交給主視窗。
4. 最後讀 `SubtitleRenderer::layout()`、`ProjectFile::decode()` 和 `VideoExporter::processFinished()`。預覽與輸出共用以左上角為原點、高度 1080 的參考空間，依顯示長寬比換成 Widget 或輸出像素。專案解碼完整驗證後才更新呼叫端資料。影片輸出以字幕、軌道和設定的快照準備透明字幕影像，編碼後驗證容器、串流、時間及解碼，再提交檔案。

## 主要模組

| 模組 | 涵蓋職責（含整併來源） |
| --- | --- |
| `subtitlemodel.h/.cpp` | 版本常數（`StudioVersion`）、軌道配色（`subtitleTrackColor`）、字幕樣式與覆寫解析（`SubtitleStyle`／`SubtitleStyles`）、字幕／軌道資料模型與時間政策（`SubtitleItem`／`SubtitleTrack`／`SubtitleTimePolicy`）、時間區間索引（`SubtitleLookup`）；僅依賴 `Qt6::Core`/`Qt6::Gui` |
| `projectfile.h/.cpp` | `.ssp` Schema 1/2 交易式編解碼與原子儲存（`ProjectFile`／`StudioProject`）及 `.srt` UTF-8 原子讀寫（`SrtFileHandler`） |
| `subtitlerenderer.h/.cpp` | 1080p 參考空間共用排版與繪製（`SubtitleRenderer`）及匯出用稀疏透明 PNG + `ffconcat` 清單生成（`SubtitleOverlay`） |
| `studiotheme.h/.cpp` | 黑灰無縫 FILL 主題調色盤與 QSS（`StudioTheme`）及多 DPI 向量圖示（`StudioIcons`，含 `paletteIcon`） |
| `videopreviewwidget.h/.cpp` | 16:9 比例容器（`AspectRatioWidget`）與影片影格轉換／疊加預覽元件（`VideoPreviewWidget`） |
| `timelinewidget.h/.cpp` | 多軌時間軸繪製、吸附、拖曳裁邊與播放線節流 |
| `subtitleeditor.h/.cpp` | 預覽互動手勢、滑出式快捷樣式列（`SlidePanel`）、樣式與定位對話框控制 |
| `videoexporter.h/.cpp` | 非同步 FFmpeg／ffprobe 探測、來源身分驗證、編碼與原子提交 |
| `mainwindow.h/.cpp` | 主視窗協調、文件／歷史堆疊（`QUndoStack`）、檢視層時間排序與跨區選取同步 |
| 6 個 `.ui` 檔 | `mainwindow.ui`、`subtitlestyledialog.ui`、`subtitleplacementdialog.ui`、`exportvideodialog.ui`、`ffmpegconfigdialog.ui`、`shifttimedialog.ui`（完整保留供 Qt Designer 編輯） |

## 重要訊號與資料流

| 訊號 | 接收端與作用 |
| --- | --- |
| `QMediaPlayer::positionChanged` | `MainWindow::syncPosition()` 同步時間軸播放線、滑桿、字幕預覽與目前活動列。 |
| `QVideoSink::videoFrameChanged`、`VideoPreviewWidget::framePresented` | 影格先進入 `VideoPreviewWidget` 的最新影格信箱。背景轉換的結果回到 GUI 執行緒時，會略過來源或世代已變的影格。Qt 6.5–6.7 的 RHI 影格仍在 GUI 執行緒轉換。主視窗收到已呈現影格通知後更新字幕。 |
| `TimelineWidget::seekRequested` | `MainWindow::seek()` 呼叫播放器定位。播放線拖曳沿用既有節流計時器。 |
| `TimelineWidget::cuePreviewRequested`、`cueEditRequested` | 前者更新暫時提案與預覽，後者只在放開有效拖曳時提交修改。表格選取及預覽手勢也透過穩定字幕 ID 協調。 |
| `QUndoStack::indexChanged`、`cleanChanged` | `MainWindow` 更新文件修改狀態與介面。 |
| `QProcess::finished`、`VideoExporter::finished` | `processFinished()` 推進外部工具階段。工作完成時，`MainWindow` 關閉進度對話框並回報結果。 |

## v2.3.1-beta 的重構決策

- `defaultCueEndMs()` 集中預設 2 秒與上限計算。清單、時間軸、播放查找及 SRT 共用 `subtitleTrackRanks()`，各自依用途決定排序與缺少軌道的處理方式。
- `captionRowsAt()` 明確接收播放線、編輯預覽或輸出預覽的用途。只有拖曳區間改變字幕是否活動時才修改集合，避免觸發 Qt 隱式共享容器的分離。`SubtitleEditor::State::commit()` 以目前模型資料存放復原值，只把提案的外觀欄位用於重做。
- `TimelineWidget::updateDrag()` 命名毫秒邊界與水平拖曳門檻。排列、吸附、裁邊與鎖軌仍各沿用原有條件。
- `ProjectFile::decode()` 使用具名的 Schema、ID 和時間變數。讀取支援 SSP Schema 1 與 2，寫入沿用 Schema 2。`SrtFileHandler::save()` 共用單次切行結果並維持驗證訊息的順序。
- `VideoExporter` 分出來源探測與輸出驗證，讓階段轉移、失敗和成功路徑容易對照。輸出驗證共用已解析的 ffprobe JSON，仍在提交前完成解碼與影格數檢查。

## v2.3.2-beta 的時間軸與預覽索引

時間軸從主視窗借用字幕與軌道向量，索引只保存列號與毫秒值。`TimelineWidget` 建構時建立索引，`setTracks()` 透過 `dataChanged()` 重建。新增、刪除、軌道重排或載入由 `MainWindow::refreshTable()` 通知，時間和軌道的局部編輯由 `changeCues()` 通知。這兩條路徑也負責 Undo／Redo。文字或樣式編輯沒有改變索引的欄位。`dataChanged()` 在取消手勢的通知前更新索引，縮放、捲動及選取則使用當下的介面狀態。空或缺少軌道時保留第一列的備用位置，空字幕模型回傳空候選。

- **吸附**。邊界以毫秒排序，同時間按模型列序、起點在終點之前。`snapDelta()` 對移動端點二分搜尋左右最近的邊界，跳過拖曳中的字幕。較近者勝出，等距時仍依影片起點、影片結尾、播放線、字幕邊界、刻度的順序。對同一目標邊界等距時，拖曳起點優先於終點。
- **命中**。`hitCue()` 以游標 Y 與垂直捲動量定位軌道，再用各軌起點和累計最晚終點界定候選窗。從字幕起點到最小繪製寬度的 2 像素也納入候選，最後仍以 `QRect::contains()` 確認。選取的字幕優先，其次比起點較晚者，再比模型列號較大者。搜尋可在首次 `paintEvent()` 前使用。
- **預覽**。`updatePreviews()` 需要重排時才用 `subtitleTrackRanks()` 建立目前順位表，排序與組裝字幕共用。播放高亮需要比較拖曳提案時也取一份當下順位。查表只在該次更新存活，軌道新增、刪除、重排及載入後自動使用新的順序。編輯預覽採用暫時軌道與起訖，輸出預覽採用正式資料，且各自保留可見與輸出旗標。

以下複雜度是理論分析。`n` 是字幕總數，`t` 是軌道數，`m` 是游標所在軌道的字幕數，`k` 是候選窗的字幕數，`a` 是活動字幕數。Hash 查找以平均情況計算。

| 操作 | v2.3.1-beta | v2.3.2-beta |
| --- | --- | --- |
| 時間軸資料更新 | `O(n + t)` | `O(n log n + t)`，索引空間 `O(n + t)` |
| 單次吸附 | `O(n)` | `O(log n)`，每個端點查兩側，最多只略過拖曳字幕的兩筆邊界 |
| 單次命中 | `O(n)` | `O(log m + k)`，長字幕大量重疊時 `k` 可能等於 `m` |
| 單次預覽重排與軌道查找 | `O(t × (a log a + a))` | 平均 `O(t + a log a + a)` |

### 註解規範

識別名稱沿用英文，註解用臺灣繁體中文說明單位、座標、等距裁決、資料所有權、索引更新、Qt 訊號及執行緒的設計原因。遇到 `PTS`、`Undo/Redo`、`Schema` 等慣用術語可保留原文。直觀的欄位指派和 API 呼叫可直接閱讀程式。

## v2.3.3-beta 的效能瓶頸修復與全專案可讀性重構

本版在維持全部 19 個正式 `.h/.cpp` 模組邊界、6 個 `.ui` 表單與 SSP Schema 1/2 完全相容的前提下，完成實機效能剖析優化、5 項執行期錯誤修復、建置圖收斂與全專案易讀排版重構：

- **預覽與樣式熱路徑去瓶頸（10,000 筆重疊字幕拖曳重繪 `3,334 ms` → `114 ms`）**：
  - `MainWindow::updatePreviews()` 與 `syncPosition()` 新增「活動草稿狀態快取」（`previewCachedDraftRow`／`Start`／`Track`）：當時間軸拖曳中的字幕並未落入目前播放指標所在的畫面活動集合且集合未變時，直接略過排序與版面重算。
  - `SubtitleStyles::resolve()` 對無覆寫欄位（`overrides.isEmpty()`）直接回傳基底樣式，並新增 `SubtitleStyles::resolveLayered()` 統一專案 → 軌道 → 字幕三層解析；`SubtitleStyle::operator==` 改為直接比對 26 個結構成員、匯出端 `SubtitleOverlay` 的 `buildAppearanceKey()` 改為直接串流 26 個欄位並搭配 `subtitleTrackRanks()` `O(1)` 查表，徹底消除熱迴圈中的 `QMap` 查找與 `QVariant` 裝箱配置。
- **時間軸局部可見窗與檢視映射查找**：
  - `TimelineWidget::paintEvent()` 重建 `visibleRows` 時，改以各軌已建立的 `cuesByLane`（按起點排序並維護前綴最大終點 `maxEndMs`）二分搜尋可見時間窗 `[visibleStartMs, visibleEndMs]`，取代原本 `O(n)` 全模型掃描；遮擋矩形去重改用預留容量的 `QSet<CoveredCueSpan>` 取代每幀 `std::set` 節點配置。
  - `MainWindow::cueRow(quint64 id)` 優先利用 `cueToTableRow` 與 `tableRowsToModel` 進行 `O(1)` ID 核對查找，僅在整表刷新前的交易過渡期安全退回線性搜尋。
- **CMake 靜態函式庫共用編譯單元**：`CMakeLists.txt` 抽出 `studio_core`（無 Widgets 依賴之模型與檔案編解碼）與 `studio_window`（GUI、預覽、時間軸、編輯器與匯出器）兩個 `STATIC` 目標供 `SubtitleStudio` 與 10 組測試共用，消除每個 `.cpp` 重複編譯 9 次的建置成本（總目標數由 ~195 降至 59）。
- **全專案可讀性與生命週期安全**：全部正式模組與測試統一為分段標題、早退守衛與繁體中文設計註解；`~MainWindow()` 於等待背景探測執行緒結束前主動呼叫 `mediaProbe->cancel()`，避免關閉視窗時受外部 `ffprobe` 逾時阻塞。

### 待處理的技術債

- 大量跨全片長度的極長字幕完全重疊時，單軌候選窗 `k` 仍可能接近該軌字幕數 `m`（一般分段字幕專案已由 `cuesByLane` 二分搜尋與前綴最大終點收斂至局部區間）。縮放範圍更新仍於資料變動時線性計算最晚終點。
- 主視窗同時協調媒體、文件、選取與復原狀態。後續可評估拆分責任，並持續以媒體切換、取消輸出與全螢幕回歸測試守護訊號及物件生命週期。
- 影片搬移後的自動搜尋與重新連結仍留待後續。極端 VFR、HDR 色彩映射與無 Qt 環境部署仍需人工驗收。

## 歷史設計紀錄

## v2.2.0-beta GUI 重構與檢視層映射

- **主題與向量圖示**：`studiotheme.h/.cpp` 集中定義黑灰無縫 FILL 主題（深灰背景、0px 邊距分隔線、高對比按鈕與滑桿樣式，保留 Fusion 原生 `QCheckBox` 勾選指示器）；`studioicons.h/.cpp` 以 `QPainterPath` 即時繪製多 DPI 向量圖示（含播放、全螢幕、三狀態軌道旗標、調色盤與工具按鈕），不新增 `Qt6::Svg` 外部模組依賴。
- **獨立 `.ui` 對話框**：`subtitlestyledialog.ui`、`subtitleplacementdialog.ui`、`exportvideodialog.ui`、`ffmpegconfigdialog.ui`、`shifttimedialog.ui` 由 `uic` 生成並掛載於既有對話框類別，保留原有公開 API、草稿預覽（draft preview）與正式提交（`QUndoStack`）界線。
- **滑出式快捷樣式列**：`SubtitleEditor` 提供 `SlidePanel` 與符號式快捷列（調色盤、字型、`A-`/`A+`、`B`/`I`/`U`/`S`），僅在 `selectedCueIds` 非空時展開；任何變更直接寫入字幕覆寫欄位並透過 `MainWindow` 提交單筆 `QUndoCommand`，不破壞三層樣式繼承語意。
- **檢視層時間排序與視覺欄序**：`MainWindow` 保留 `QVector<SubtitleItem>` 既有儲存語意，於表格更新時以 `tableRowsToModel`／`cueToTableRow` 建立 `(startMs ↑, endMs ↑, trackOrder ↑, cueId ↑)` 檢視排序；透過 `QHeaderView::moveSection(4, 1)` 讓視覺欄序呈現為 `編號 | 軌道 | 開始時間 ▲ | 結束時間 | 字幕內容（Stretch）`，同時維持既有程式與測試對邏輯欄索引 `0..4` 的相容性。
- **預覽繪製與測試相容**：`VideoPreviewWidget` 拖曳外框沿用軌道配色，吸附導線與安全區輔助線採用 `#FF3B6B`；`MainWindow` 於空字幕切換「編輯外框」時不覆寫合成測試字幕，確保 `gui_layout_tests` 與實際編輯流程一致。

## 視覺化字幕編輯

- `subtitlemodel.h` 管理穩定 ID、軌道狀態及正規化定位。 `subtitlestyle.h/.cpp` 提供完整樣式、稀疏覆寫和共用欄位定義。 `SubtitleStyles::resolve` 依序套用軌道及字幕覆寫，合法的零、false 與透明色都有獨立鍵。
- `ProjectFile` 先驗證暫存模型，再交由 `MainWindow::applyProject` 套用。Schema 1 保留舊專案樣式與重名軌道，舊字幕以 Auto 載入。Schema 2 共用欄位定義與字幕剪貼簿的外觀驗證。SRT 走原本的字幕資料路徑。
- `SubtitleEditor` 管理圖面事件、樣式與定位對話框，以及暫存修改。 `MainWindow` 負責播放器、文件、選取與歷史協調。清單列號由 ID 轉換，時間軸使用 cue ID 發送事件和顯示選取。確認手勢／屬性後依 ID 提交前後值至既有 QUndoStack。純樣式與定位變更只更新受影響的渲染資料。
- `SubtitleRenderer` 是預覽、屬性示例與輸出的共用排版。影片顯示參考空間以左上為原點，高 1080、寬為 1080 × DAR。Fit 矩形和參考空間有雙向轉換。DPI 用於光柵取樣密度。手動位置使用九宮格錨點，外框維持在影片內。Auto 依順位堆疊，手動字幕可在任意圖層相交。渲染由底至頂，命中由頂至底並略過鎖定軌道。
- 預覽依模式選用 `visible` 或 `exportEnabled`。純輸出預覽保留已呈現影格時間策略，使用正式資料及輸出集合。控制點和吸附線屬於 Widget 事件與繪製層。圖面變更重用條件相同的有效 QTextLayout；實際寬度、文字或樣式改變才重排對應字框。
- `SubtitleOverlay` 在背景工作中以不可變輸出快照解析候選。依序列化文字、完整有效樣式、定位與尺寸取得值相等的識別值，再以有序向量查找透明 PNG。雜湊命中後仍比較鍵。相鄰相同 PNG 合併為同一段。沿用事件掃描、磁碟配額、圖像工作預算、取消和原子輸出。
- 主視窗在 `setSource` 前記錄本機檔案身分，背景探測在開啟工具前後比對。Qt 播放器可用、來源探測、來源變更及輸出工作各有狀態。待確認多個實際影片流映射時，停止輸出。輸出前後再次確認來源、已選流、時間基準及目標身分。

現有 Qt 6.5+ 版本分支仍處理 Qt 提供的 viewport、鏡像、旋轉與影格時間。探測能提供 DAR 時用來修正顯示比例。各 Qt 後端與 FFmpeg 在特殊媒體下的幾何、時間與色彩一致性列入實機驗收。

下方保留各版本的架構紀錄。

MainWindow 擁有唯一可編輯的 `QVector<SubtitleItem>` 與 `QVector<SubtitleTrack>`、穩定 ID 配置器、專案路徑與影片來源。表格、時間軸、預覽和查找索引皆由此模型更新；表格不開啟排序。`StudioProject` 是儲存／載入邊界的值物件，不是第二份持續同步的編輯模型。

| 元件 | 責任 |
| --- | --- |
| SubtitleItem | 顯示編號、獨立穩定 id、trackId、qint64 毫秒起訖及完整文字 |
| SubtitleTrack | 穩定 id、名稱；向量順序就是視覺／優先順序 |
| ProjectFile / StudioProject | 與 GUI 分離的 schema 1 JSON 驗證及 QSaveFile 原子讀寫 |
| SrtFileHandler | UTF-8/BOM/LF/CRLF 解析及原子輸出，完整驗證才替換結果 |
| SubtitleTimePolicy | SRT 時間範圍及現有超界字幕編輯政策 |
| QUndoStack / EditCommand | 最多 200 筆受影響資料命令，Clean State 與標題星號 |
| SubtitleLookup | 保留單筆查找；findAll 使用排序事件與活動集合，連續播放增量更新，向後跳轉重新掃描事件 |
| TimelineWidget | 只讀模型；可見範圍繪圖、暫時拖曳提案、放開後發出單次編輯請求 |
| VideoPreviewWidget | 接收 QVideoSink 影格，快取影片與字幕影像，使用 Fit 矩形顯示影片、共用字幕影像及編輯輔助線 |
| SubtitleRenderer | 在正方像素顯示空間以 QTextLayout 和 QPainter 排版、繪製並裁切字幕 |
| SubtitleOverlay | 在輸出工作執行緒掃描毫秒事件，將共用渲染結果寫為稀疏透明 PNG 與 ffconcat 清單 |

## 持久化與文件切換

`projectData()` 只在儲存／測試時收集資料；播放位置變更不序列化 JSON。ProjectFile 完整解碼至暫存物件，驗證格式版本、欄位型別、ID 唯一性、參照、配置器及時間，成功後 MainWindow 才替換文件。載入失敗不改模型、路徑、影片、歷史或 Dirty Flag。

影片路徑保存為相對於專案位置的路徑；另存重算，必要時保留絕對路徑。沒有複製影片。缺失影片仍保留文件，顯示重新連結提示；待影片成功載入、可定位且已知長度後才恢復合法位置。來源切換先取消互動、停止點擊計時器、清除暫時預覽並重建查找，避免媒體同步 callback 使用上一份文件的索引。原始建立版本與目前應用程式版本分開保存。

儲存先驗證再以 QSaveFile 寫入及 commit；成功才改目前專案路徑、名稱和 history Clean State。SRT 匯出排序為 `(startMs, trackOrder, stableId)`，保存全部 cue，不變更專案 Clean State。匯入使用新字幕 ID，指向目前編輯軌道；合併／替換為可復原命令。

## 命令與更新

`executeEdit()` 建立持有 redo／undo callback 的 EditCommand；callback 捕獲值與穩定 ID，不捕獲 QTableWidgetItem 指標。單筆修改只保留該字幕的前後值，批次平移只保存受影響字幕，刪除字幕保留原始位置以恢復順序。軌道刪除保存該軌道與受影響字幕 ID，以一筆命令完成刪除及歸屬變更；重新命名與排列只保存所需 metadata。

不為每次編輯複製整份專案，也不在滑鼠 move 時寫入歷史。SRT 替換確實影響全部字幕，故該命令保存被替換字幕；合併只保存新增字幕。ID 配置器單調遞增、Undo 不回收 ID，避免新分支重用識別碼。重開會恢復持久化的下一個 ID。整數 ID 使用 JSON 精確整數範圍，耗盡時拒絕配置。

命令直接套用已接受的模型值，Undo/Redo 沿用既有時間與 ID。單筆 `changeCues()` 以 ID 定位後更新原列、預覽及時間軸，保留選取。時間或軌道變更才重建查找索引。批次套用以 ID→列索引一次對照，結構變更共用整表刷新。

QUndoStack 的 indexChanged／cleanChanged 驅動修改狀態。新建／開啟清空歷史；成功儲存 setClean；匯出與純播放／操作狀態不影響歷史。Undo 回到儲存位置會清除星號。Qt 編輯器透過原生 ShortcutOverride 處理自己的 Undo/Redo。堆疊銷毀前解除連接並刪除，再釋放 Ui，防止 clear 發出的訊號存取已釋放 UI。

## 時間及選取

共用政策是 `0 <= startMs < endMs < 3600000000000`。影片載入後不建立新的超界時間；既有超界字幕可保持時間以編輯文字／軌道，或縮減既有超界區段修正（不得新增其他超界區段）。平移先驗證整批，任何非法或超界結果均拒絕，不部分完成。SRT／專案載入與來源切換從不裁切既有字幕。

清單選取會同步目前編輯軌道；一般 refreshTable 只同步時間軸選取，不覆蓋使用者主動選的軌道。新增、改名、排列保留目前 ID；刪除目前軌道改選前一軌（首軌則下一軌），Undo 恢復選取。播放器高亮與使用者選取分離。

## 時間軸及播放器

時間軸固定 96 px 左欄，字幕與 V1 共用 `x = 96 + time/scale - scroll`。拖曳只保留 proposal；release 發出 cueEditRequested，MainWindow 驗證實際差異後建立一筆命令。Escape、失焦、setMedia(false)、dataChanged、setZoom 取消提案及邊緣計時器。移動／裁邊必須超過系統水平閾值才執行 snap 或 clamp；純垂直與微晃不改時間。cue press 不啟動 edgeTimer，真正拖曳後才啟動，edgeScroll 再檢查 moved；播放線維持定位與邊緣捲動。

Snapping 為 8 px 容差，候選含其他 cue 端點、播放線、次刻度、0 與影片結尾。30 ms timer 的 internalScroll 區分程式與手動捲動，維持 Auto Follow。播放線 seek 以 50 ms 節流，單次計時器補送最後等待目標，放開即送出不同的最終位置。取消、失焦、來源切換與元件釋放清理計時器。Alt 強制移動，小於 6 px 區塊直接移動，其他邊緣寬 min(5,width/4)。

可見 cue 僅於資料、捲動、縮放、尺寸變更後重算。播放只重繪播放線前後細條，dirty region 過濾不相交矩形。同像素位置與相同選取略過重繪。保留 v1.3.1 跳過完全重複且被遮住的不透明矩形的繪圖邏輯。v2.3.1-beta 的吸附逐筆掃描，v2.3.2-beta 改用上方說明的邊界索引。活動列與優先順序穩定時，播放位置更新沿用字幕排序與版面。

videoReady 與 updatePlaybackUiState 控制影片相依操作，入口仍有守衛。EndOfMedia 可重播與定位，載入／錯誤清除 F1 起點。QSignalBlocker 防止程式填表／背景高亮／回填滑桿形成修改循環。編輯器可見時暫緩高亮與自動捲動。影片與字幕共用子元件裁切和視窗堆疊。

QObject 子物件由 parent 擁有，延遲 callback 帶 this context。正式建置要求 Qt 6.5+，qmake 使用獨立 generated-ui，避免舊 uic 標頭遮蔽。影片影格轉換與字幕輸出準備各有獨立工作執行緒。

## v2.0.3-beta 預覽架構

findAll 回傳全部活動列，同時起訖事件先結束再開始，遵守半開區間。MainWindow 按軌道與同軌優先順序排列，拖曳時以提案覆寫單筆時間與軌道，將有序文字及 trackcolor.h 的配色交給 VideoPreviewWidget。QPainter 使用同一個區域邏輯座標繪製影格、文字和外框，並裁切至保持顯示長寬比的 Fit 矩形。在 10 邏輯像素下找出可完整顯示的字幕，有餘裕時一併放大，略過剩餘字幕並顯示提示。有畫面時，已暫停的影片可因文字變更單獨重排字幕。

全螢幕將原 previewAspectContainer 移到目前螢幕的全螢幕容器；沿用同一個影片子元件、QVideoSink、QMediaPlayer 與音訊輸出。返回時插回 previewPanelLayout，關閉事件與 Esc 共用還原入口。預覽跟隨 QWidget 的裁切與視窗堆疊，跨螢幕不需換算字幕桌面位置或手動乘 DPI 比例。

QVideoSink 的信箱保留最新待轉影格。轉換執行緒每次處理一張，GUI 保留最近完成的 QImage，轉換成功後由更新事件觸發重繪。Qt 6.5–6.7 的 RHI 紋理須在 GUI 執行緒轉換。依 Qt 版本處理已套用的旋轉、鏡像及掃描方向，再以 viewport 裁去儲存邊界。顯示比例依後端回報的影格幾何；Qt FFmpeg 後端會先換算像素長寬比。停止播放清除快取及待轉影格；換片重建 sink 並排除舊轉換結果。

時間軸只發出 selectionRequested、editRequested、contextRequested 與原 cueEditRequested；MainWindow 統一執行文件命令。選取依穩定 ID 在表格刷新後恢復。剪貼簿使用帶版本的 JSON MIME，另附純文字供外部複製；驗證格式、時間與文字後才允許貼上。剪貼簿更新時計算最晚結束時間與軌道跨度，目的軌道不足時整批拒絕。保存相對起訖與相對軌道次序，貼上配置新 ID，以單次 append／按 ID 移除實作一筆命令；分割保存一筆原字幕與兩筆新字幕，不複製整份專案。原生文字元件透過 ShortcutOverride 保有 Delete、Ctrl+C/X/V/Z/Y。

ProjectFile 與 GUI 共用 subtitleTrackNameValid；schema 1 解碼／保存明確允許保留舊重複名稱，禁止空白，GUI 新增／改名額外拒絕 canonical trimmed 同名。載入提示使用者但不修改名稱或字幕歸屬；TrackDelegate 的 UserRole 與選項資料均綁定 Track ID。

TimelineWidget 滾輪以 rawTimeAt 記住錨點，再調整比例及水平位置；整數毫秒倍率採等比變動並保證小倍率至少變動 1。updateRanges 保留整數捲軸安全下限並發出 zoomChanged，控制項以 SignalBlocker 回填。選單、專案還原及滾輪共用 setZoom；舊 schema 的大倍率繼續接受。水平手動捲動仍停用 Auto Follow，縮放本身不變更此選項。

本版僅靜態檢查宣告／定義、訊號連線、來源清單與生命週期；沒有執行建置或測試。

## v2.0.0-beta

字幕外框依文字與內距獨立量測，最大為 Fit 影片寬度 90%，最低字型 10 logical pixels。略過無法容納的字幕後繼續排列，保留溢出提示。無有效影片時禁止剪下，保留複製及文字編輯器原生操作。一般及全螢幕共用排列邏輯；schema 1 與 SRT 不變。

未來版本待處理：影片搬移後自動搜尋及立即重新連結；不同路徑重新連結時保留播放位置。

本版僅靜態檢查，未建置或執行測試。

## v2.0.0-beta export architecture

VideoExporter owns an asynchronous QProcess and per-job QTemporaryDir in the target
folder. Encoder and filter discovery have a 15-second watchdog. Independent argv
values avoid shell quoting; the ASS filter uses a fixed relative ASCII filename
in its working directory, avoiding filter-path escaping entirely.
MainWindow supplies immutable cue/track/settings copies and a modal progress UI.
ASS segments use half-open event intervals and stable track/start order, with
explicit top-center coordinates. Text is white with black outline; editor overlays
are never included. QSaveFile copies the validated MP4 in event-loop chunks and
commits atomically; direct-write fallback is disabled. Failure/cancellation retains
existing targets. Success requires normal process exit, MP4 header and commit.
No runtime verification was performed for this release.

## v2.0.1-beta architecture

The exporter state enum separates source probe, encoders, filters, subtitle worker,
encoding, output probe, decode and commit. All subprocesses use argv and asynchronous
QProcess; discovery/probes have watchdogs, encoding and decode remain cancellable.
A per-job QThread captures immutable model/settings snapshots, constructs QTextLayout
without QWidget access and writes ASS. Shared atomic cancellation is checked during
text and event traversal. The owner waits for worker teardown only during destruction;
normal close cancels first and asks the user to close again after cleanup.

Sweep events cost O(n log n) to sort, then O(log a) per active-set update and O(a)
per visible arrangement; no full n-cue scan occurs at each interval. Work proportional
to actual simultaneous text remains necessary. Adjacent identical positions are merged.
SubtitlePriorityBefore defines top-track/latest-start/later-row ordering for preview
and output. ASS quantization and Qt/libass typography differences remain documented.

Header map: subtitleitem.hpp + subtitletrack.hpp + subtitletimepolicy.hpp → subtitlemodel.h;
subtitleitem.cpp → subtitlemodel.cpp; subtitlelookup.hpp → subtitlelookup.h/.cpp;
projectfile.hpp → projectfile.h/.cpp; srtfilehandler.hpp → srtfilehandler.h;
trackcolor.hpp → trackcolor.h; version.hpp → version.h; editcommand.hpp → anonymous
namespace in mainwindow.cpp. Existing four .h modules stay separate. Total: 13 → 10.
CMake shares STUDIO_CORE_SOURCES and STUDIO_WINDOW_SOURCES across app/tests; qmake
lists the equivalent translation units. No additional Qt modules are required.

New output paths use Windows no-replace MoveFileExW or POSIX link/unlink on the same
filesystem. Confirmed replacement uses QSaveFile with direct-write fallback disabled.
Parent canonical path, file size/mtime, symlinks and protected file identities are checked.
These checks are not a general defense against an adversary concurrently replacing an
entire writable directory tree; callers should use a trusted output directory.
Verification is implemented as ffprobe packet/container metadata checks plus an FFmpeg
error-fatal decode pass, not a header-only claim; none were run during development.

## v2.0.2-beta lifecycle and verification corrections

Export dialogs inspect audio asynchronously through the exporter and ffprobe; the same
absolute stream index is revalidated and mapped for encoding. Qt audioTracks ordering
is no longer involved. copyts/start_at_zero establishes a common container-origin shift;
VFR passthrough avoids implicit CFR duplication. Known stream starts and durations are
compared with explicit tolerance, independently of the full decode result. Neither
metadata nor decode can establish perceptual synchronization.

Commit marks a one-shot entry and captures the job serial, then rechecks active/cancelled,
path and target identity after status/progress notification. published is latched before
100% notification, so a late cancel cannot misreport a committed output as cancelled.
Worker/copy callbacks retain the job serial; launch and preparation guard cancellation.
Target and parent native identities supplement size/mtime checks. Local NTFS/ReFS
same-volume MoveFileExW replacement and POSIX rename avoid an extra full copy; other
Windows filesystems retain QSaveFile without direct-write fallback.

Output metadata probing no longer uses count_packets. One full error-fatal decode pass
remains and provides machine-readable progress. Metadata has a 30-second bound;
encoding/decode restart a finite 120–900-second inactivity budget only when timestamps
advance. Selection, inspection, generation, process and submission still require runtime
acceptance; no tests, probes or decodes were executed during this change.

## v2.0.3-beta 輸出時間與來源檢查

輸出設定保存探測前後一致的來源快照。快照包含有效路徑、檔案身分、大小與修改時間。輸出起始時比對使用者確認的快照，並在探測後、啟動編碼、編碼完成、解碼完成和發布前再次檢查。QSaveFile 路徑在分批複製結束後檢查來源與目標。單一音訊選擇解析為 FFmpeg 絕對串流索引，靜音使用 -an。

QMediaPlayer 位置和整份專案的字幕時間使用來源相對毫秒。FFmpeg 透過 copyts/start_at_zero 對輸入一次套用容器起點平移，ASS 直接沿用編輯器時間。已知的影片流起點及時長才用來設定字幕輸出上界；容器時長只估算進度。當 duration 缺失，可讀取 duration_ts 與有效 time_base，否則明確將影片流時長標為未知。音訊時長獨立驗證。VFR 以 passthrough 保留時間戳，完整錯誤即停的解碼階段比對編碼影格數。

新增 videopreviewwidget.h/.cpp。Qt Designer 保留原主要版面，移除舊 currentSubtitle 標籤。CMake 的 STUDIO_WINDOW_SOURCES 讓所有視窗測試共用新元件，qmake 同列新標頭及實作。預覽使用 Qt Widgets 與 Multimedia。

## v2.0.4-beta 共用渲染與毫秒合成

SubtitleStyle 統一字型、字重、字級、前景、文字描邊、字幕錨點、水平對齊、內距、行距、軌道間距與安全邊界。SubtitleRenderer 在高 1080、寬為 DAR × 1080 的顯示空間排版，使用 QTextLayout 字型替代與可用字詞邊界換行。文字外圍納入字框安全檢查。活動集合超界時，預覽顯示警告，輸出準備以事件時間提示並中止。編輯輔助線獨立繪製，不參與字框、間距或輸出影像。

影片 Fit 矩形只縮放顯示空間。Qt 後端先提供影格 viewport 及方向，ffprobe 探測後以對應預覽的串流 DAR 校準；缺少明確 DAR 時由來源尺寸乘 SAR，直角旋轉時交換長寬。輸出光柵沿用來源解析度及既有的偶數補邊，再以顯示座標到真實像素的轉換補償非方形像素。DPI 決定預覽光柵密度，不參與參考字級或排列。光柵以預覽尺寸及當前排版快取，影格佇列仍只保留最新待轉影格。MainWindow 的兩個活動事件游標分別推進播放指標與已呈現影格時間。Qt 6.5–6.7 的桌面 FFmpeg 後端在來源探測後將影格 PTS 減去來源容器微秒起點，Qt 6.8 起的媒體相對 PTS 直接使用。時基未知時依播放指標更新字幕。

輸出 Snapshot 以半開毫秒區間掃描時間邊界，排序採上軌、較晚開始、較後列。PNG 寫入前由 Qt 預乘 Alpha 轉為非預乘 RGBA。ffconcat 以每張圖 1/1000 時間基準寫入事件區間，空白區間重用透明圖，最後一筆清除字幕。FFmpeg 只開啟原媒體與一份 PNG 清單，overlay 採前一有效影格，主影片提供輸出影格時間戳；passthrough 保留 VFR，編碼器沿用來源可用的影片時間基準。原有來源身分檢查、影音選流、完整解碼、取消、暫存清理及原子提交保留。

CMake 與 qmake 使用 Qt Widgets／Multimedia 的既有模組，影音工具需支援 PNG、concat 與 overlay。字級存為本機偏好。完整 SubtitleStyle 編輯、跨機器字型設定及專案儲存策略留待 v2.1.0-beta。

## v2.0.5-beta 媒體資訊與專案樣式

主視窗在影片可用及影片流變更時排程背景探測。獨立 QThread 管理探測用 QProcess、來源文件身分快照及 ffprobe。結果帶有來源版本，套用前重新比對本機 URL 與播放器影片流。相同來源版本重用結果；換片、重新開啟專案、重新連結或主動重新讀取會建立新版本。預覽消費已辨識影片流的 DAR 及時間基準，由 Qt 影格提供旋轉與鏡像轉換。探測不足時使用 Qt viewport、影格方向及播放指標回退。輸出前再次比對來源身分、串流、尺寸、矩陣、DAR、時間基準及音軌選項，FFmpeg 依來源顯示矩陣執行旋轉。

SubtitleStyle 是獨立的值型別。StudioProject 持久化專案樣式，ProjectFile 負責欄位驗證，SubtitleRenderer 負責量測和繪製。Undo/Redo 套用樣式前後快照並清除預覽排版與光柵快取。QSettings 的舊字級鍵只用於新專案。輸出對話框使用當下的樣式、字幕、軌道、來源與音軌資料快照。

稀疏合成以有序字幕文字作為工作內快取鍵；樣式、DAR 和光柵大小在一次工作內固定。相鄰相同影像只出現一次，合成時間保留毫秒精度。寫入前檢查 32 位元雙光柵的 256 MiB 工作預算，每張 PNG 受剩餘磁碟與暫存配額約束。暫存檔限於本次輸出工作目錄。
