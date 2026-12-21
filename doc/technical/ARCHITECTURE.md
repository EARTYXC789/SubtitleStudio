# 架構與資料流

MainWindow 擁有唯一可編輯的 QVector<SubtitleItem>、目前路徑及 modified。UI 表格只是資料的顯示與輸入介面；不開啟表格排序，避免資料列索引失配。

| 類別 | 職責與生命週期 |
| --- | --- |
| SubtitleItem | 編號、qint64 毫秒起訖、QString 文字；時間解析及輸出 |
| SrtFileHandler | 先完整解析暫存陣列，成功才取代輸出；驗證後以 QSaveFile commit 原子儲存 |
| SubtitleLookup | 起訖事件掃描建立不重疊區段；快取目前區段，跳轉用二分搜尋；重建 O(n log n)、查找 O(log n)、空間 O(n) |
| MainWindow | 文件操作、Dirty Flag、播放器、表格與時間軸協調 |
| TimelineWidget | 只讀 MainWindow 字幕，繪製及命中測試；不持有字幕副本 |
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

時間軸只在資料、捲動、縮放或尺寸變化後重新找出可見區塊；播放時只要求重繪新舊播放線細條，可見區塊的繪圖也依 dirty region 過濾。同像素位置與相同選取不重繪。分層仍採簡單貪心配置，極端大量同時重疊會增加建立時間；不增加額外執行緒。

## 文件安全

修改成功才設定 modified；相同文字／時間及零平移不新增修改狀態。confirmChanges 共用於新增、匯入與 closeEvent；Save 失敗或 Cancel 均中止操作。load 失敗不換資料；save 驗證及 commit 失敗不改 currentPath 或 modified。另存補上 .srt 後若目標已存在，另行要求確認覆寫。

## v1.2 播放器與互動時間軸

videoReady 與 updatePlaybackUiState 統一控制影片相依操作；媒體狀態、錯誤與 seekable 變更驅動更新，操作入口另有守衛。EndOfMedia 仍允許重新播放及定位，切換來源和載入錯誤停用操作並清除打軸起點。

TimelineWidget 共用毫秒／像素、水平偏移繪製字幕與 V1，拖曳發出立即預覽與每 50 ms 至多一次 seek，release 無條件提交最後位置。自動捲動標記 internalScroll，其他水平捲動關閉 Auto Follow；捲動量不改變絕對影片時間。Fit 幾何以 QVideoSink 的來源尺寸及 KeepAspectRatio 計算，字幕定位使用同一內容矩形。
