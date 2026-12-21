# 架構與資料流

MainWindow 擁有唯一可編輯的 QVector<SubtitleItem>、QVector<SubtitleTrack>、目前路徑及 modified。UI 表格只是資料的顯示與輸入介面；不開啟表格排序，避免資料列索引失配。

| 類別 | 職責與生命週期 |
| --- | --- |
| SubtitleItem | 編號、qint64 毫秒起訖、QString 文字；時間解析及輸出 |
| SrtFileHandler | 先完整解析暫存陣列，成功才取代輸出；驗證後以 QSaveFile commit 原子儲存 |
| SubtitleLookup | 起訖事件掃描建立不重疊區段；快取目前區段，跳轉用二分搜尋；重建 O(n log n)、查找 O(log n)、空間 O(n) |
| MainWindow | 文件操作、Dirty Flag、播放器、表格與時間軸協調 |
| TimelineWidget | 只讀 MainWindow 字幕，繪製、命中測試與暫時拖曳狀態；放開發出編輯請求，不直接修改文件 |
| SubtitlePreviewLabel | 主視窗擁有的透明工具窗，明確繪製藍框，避開原生影音表面的遮擋 |

QObject 由 parent 管理：播放器、計時器、音訊輸出、動態控制項與時間軸皆屬視窗；video 屬預覽容器。Ui 包裝於解構時刪除，子 widget 由 Qt 刪除。對話框區域物件依建構反序解構。延遲 callback 帶 this context，視窗銷毀後不再呼叫。

## Signals / Slots

| 來源 | 接收端／結果 |
| --- | --- |
| QAction／按鈕 | newFile、importFile、saveFile、增刪、打軸、平移 |
| subtitleTable.cellChanged | editCell 驗證；更新單格／單列，重建查找與時間軸 |
| player.positionChanged | syncPosition → 滑桿、時間、字幕預覽、表格高亮、timeline.setPosition |
| player.durationChanged | 更新滑桿範圍與時間軸 |
| 滑桿 sliderMoved／valueChanged | seek → player.setPosition |
| table.cellClicked | 單次計時器延後定位；雙擊停止計時器，保留編輯 |
| table.itemSelectionChanged | syncSelection → timeline.setSelection |
| timeline.subtitleClicked | 選取表格列 |
| timeline.seekRequested | seek |
| delegate.closeEditor | 延遲恢復播放高亮 |

程式填表、回填時間、播放更新滑桿及背景高亮使用 QSignalBlocker，避免形成修改／定位循環。播放高亮與使用者選取分離；編輯器開啟時暫緩高亮與捲動以保護游標。單格編輯及播放不重建整表；新增、刪除、匯入及整批平移才刷新表格。

時間軸只在資料、捲動、縮放或尺寸變化後重新找出可見區塊；播放時只要求重繪新舊播放線細條，可見區塊的繪圖也依 dirty region 過濾。同像素位置與相同選取不重繪。v1.3 以明確軌道 ID 對應固定列，不再用重疊貪心分層；配置為 O(n + tracks)，避免大量同時重疊造成二次成本。不增加額外執行緒。

## 文件安全

修改成功才設定 modified；相同文字／時間及零平移不新增修改狀態。confirmChanges 共用於新增、匯入與 closeEvent；Save 失敗或 Cancel 均中止操作。load 失敗不換資料；save 驗證及 commit 失敗不改 currentPath 或 modified。另存補上 .srt 後若目標已存在，另行要求確認覆寫。

## v1.2 播放器與互動時間軸

videoReady 與 updatePlaybackUiState 統一控制影片相依操作；媒體狀態、錯誤與 seekable 變更驅動更新，操作入口另有守衛。EndOfMedia 仍允許重新播放及定位，切換來源和載入錯誤停用操作並清除打軸起點。

TimelineWidget 共用毫秒／像素、水平偏移繪製字幕與 V1，拖曳發出立即預覽與每 50 ms 至多一次 seek，release 無條件提交最後位置。自動捲動標記 internalScroll，其他水平捲動關閉 Auto Follow；捲動量不改變絕對影片時間。Fit 幾何以 QVideoSink 的來源尺寸及 KeepAspectRatio 計算，字幕定位使用同一內容矩形。

## v1.3 軌道與編輯資料流

SubtitleTrack 的 id 為穩定的 quint64，name 為顯示名稱，QVector 的索引就是由上至下的排列順序。SubtitleItem.trackId 指向軌道，新增 ID 在視窗生命週期內不重用；重排不變更 ID。此模型將內容與軌道 metadata 分開，未來專案格式可序列化兩個陣列及其關聯，本版沒有專案檔案讀寫。

SubtitleLookup 的活動集合以 (-trackOrder, startMs, documentRow) 排序，取最大者；起訖事件建立區段，維持 [start,end) 與下層恢復。未知 ID 保守排至最後，正常 UI 僅允許既有軌道。SRT 不序列化 metadata，讀取預設 S1；UI 儲存多軌或改名時先確認資訊損失，全部 cue 仍交由 QSaveFile 安全保存。

時間軸固定 96 px 左欄；內容 x = 96 + time/scale - scroll。字幕與 V1 共用座標。滑鼠命中決定 MoveCue、TrimStart、TrimEnd 或 Playhead；move 期間只保留 proposal，並以紅色無效提示／時間文字繪製；release 發出 cueEditRequested。MainWindow::commitCueEdit 驗證軌道、時間、影片範圍及實際差異後才修改資料、Dirty Flag、表格、索引與預覽。Escape 丟棄 proposal。拖曳預覽以 O(n) 掃描暫時起訖與軌道優先順序，不重建文件或 O(n log n) 索引；提交後才重建。

Snapping 比較端點與候選在時間座標的差，容差為 8 * msPerPixel；候選包含其他 cue 端點、播放線、次刻度、0 與影片 duration。移動比較兩端，裁邊只比較所拖端點。套用後仍經合法範圍 clamp。30 ms 邊緣計時器可在游標不動時持續捲動，internalScroll 區分程式捲動，避免關閉 Auto Follow。播放線 seek 維持 50 ms 節流，release 精確定位。

播放器狀態仍由 videoReady/updatePlaybackUiState 管理；載入、失敗及無媒體清除打軸起點、取消互動，定位入口另驗證 seekable。ApplicationDeactivate 隱藏字幕工具窗、ApplicationActivate 恢復；隱藏時仍更新幾何，維持縮放後 bounds，切換媒體期間隱藏，成功載入後再同步。Fit 與 Designer 的 16:9 預覽容器保留。正式建置要求 Qt 6.5+；qmake 使用獨立 generated-ui 路徑，避免本機舊 uic 標頭遮蔽。

## v1.3.1 互動修正

MoveCue 以螢幕水平位移達 QApplication::startDragDistance() 才啟用時間變動；垂直操作不執行 snap 或時間 clamp，也不啟動水平邊緣捲動。啟用水平移動後，時間差使用含水平捲軸的絕對座標；軌道命中包含垂直捲軸偏移。commitCueEdit 僅允許時間完全未變的超界字幕跨軌，其他時間修改仍驗證影片邊界。

cueMode 共用於游標與按下判定，邊緣為 min(5, width/4) px，小於 6 px 或 Alt 強制 MoveCue。hitCue 與繪圖均依選取優先、起點及文件列決定堆疊；刻度 y<30 只操作播放線，內容裁切於 y>=30。失焦取消 proposal，setMedia(false)、dataChanged、setZoom 保留取消行為。

繪圖在原有排序後以反向遍歷略過完全相同且被遮住的不透明畫面矩形，保留部分重疊與選取優先；不修改字幕資料或時間。mouseMove 仍以 O(n) 搜尋 snapping 及預覽，只有提交才重建字幕表格及完整時間索引。新增字幕使用 player.position()，成功才設定 modified 並刷新、選取新列。
