# 架構與資料流 — v1.4.0-beta

MainWindow 擁有唯一可編輯的 `QVector<SubtitleItem>` 與 `QVector<SubtitleTrack>`、穩定 ID 配置器、專案路徑與影片來源。表格、時間軸、預覽和查找索引皆由此模型更新；表格不開啟排序。`StudioProject` 是儲存／載入邊界的值物件，不是第二份持續同步的編輯模型。

| 元件 | 責任 |
| --- | --- |
| SubtitleItem | 顯示編號、獨立穩定 id、trackId、qint64 毫秒起訖及完整文字 |
| SubtitleTrack | 穩定 id、名稱；向量順序就是視覺／優先順序 |
| ProjectFile / StudioProject | 與 GUI 分離的 schema 1 JSON 驗證及 QSaveFile 原子讀寫 |
| SrtFileHandler | UTF-8/BOM/LF/CRLF 解析及原子輸出，完整驗證才替換結果 |
| SubtitleTimePolicy | SRT 時間範圍及現有超界字幕編輯政策 |
| QUndoStack / EditCommand | 最多 200 筆受影響資料命令，Clean State 與標題星號 |
| SubtitleLookup | 起訖事件掃描建立不重疊區段，查找 O(log n)、重建 O(n log n) |
| TimelineWidget | 只讀模型；可見範圍繪圖、暫時拖曳提案、放開後發出單次編輯請求 |
| SubtitlePreviewLabel | 主視窗擁有的透明工具窗，依影片內容 Fit 範圍定位、明確畫藍框 |

## 持久化與文件切換

`projectData()` 只在儲存／測試時收集資料；播放位置變更不序列化 JSON。ProjectFile 完整解碼至暫存物件，驗證格式版本、欄位型別、ID 唯一性、參照、配置器及時間，成功後 MainWindow 才替換文件。載入失敗不改模型、路徑、影片、歷史或 Dirty Flag。

影片路徑保存為相對於專案位置的路徑；另存重算，必要時保留絕對路徑。沒有複製影片。缺失影片仍保留文件，顯示重新連結提示；待影片成功載入、可定位且已知長度後才恢復合法位置。來源切換先取消互動、停止點擊計時器、清除暫時預覽並重建查找，避免媒體同步 callback 使用上一份文件的索引。原始建立版本與目前應用程式版本分開保存。

儲存先驗證再以 QSaveFile 寫入及 commit；成功才改目前專案路徑、名稱和 history Clean State。SRT 匯出排序為 `(startMs, trackOrder, stableId)`，保存全部 cue，不變更專案 Clean State。匯入使用新字幕 ID，指向目前編輯軌道；合併／替換為可復原命令。

## 命令與更新

`executeEdit()` 建立持有 redo／undo callback 的 EditCommand；callback 捕獲值與穩定 ID，不捕獲 QTableWidgetItem 指標。單筆修改只保留該字幕的前後值，批次平移只保存受影響字幕，刪除字幕保留原始位置以恢復順序。軌道刪除保存該軌道與受影響字幕 ID，以一筆命令完成刪除及歸屬變更；重新命名與排列只保存所需 metadata。

不為每次編輯複製整份專案，也不在滑鼠 move 時寫入歷史。SRT 替換確實影響全部字幕，故該命令保存被替換字幕；合併只保存新增字幕。ID 配置器單調遞增、Undo 不回收 ID，避免新分支重用識別碼。重開會恢復持久化的下一個 ID。整數 ID 使用 JSON 精確整數範圍，耗盡時拒絕配置。

命令直接套用已接受的模型值，Undo/Redo 不重新驗證影片長度，避免影片變更後破壞舊狀態。套用後刷新表格、時間軸、索引與預覽。表格文字首次提交只回填該儲存格，保留既有編輯器和游標；之後 history replay 可刷新整表。`changeCues()` 用 ID→列索引一次對照，避免批次套用逐筆全表搜尋。

QUndoStack 的 indexChanged／cleanChanged 驅動修改狀態。新建／開啟清空歷史；成功儲存 setClean；匯出與純播放／操作狀態不影響歷史。Undo 回到儲存位置會清除星號。Qt 編輯器透過原生 ShortcutOverride 處理自己的 Undo/Redo。堆疊銷毀前解除連接並刪除，再釋放 Ui，防止 clear 發出的訊號存取已釋放 UI。

## 時間及選取

共用政策是 `0 <= startMs < endMs < 3600000000000`。影片載入後不建立新的超界時間；既有超界字幕可保持時間以編輯文字／軌道，或縮減既有超界區段修正（不得新增其他超界區段）。平移先驗證整批，任何非法或超界結果均拒絕，不部分完成。SRT／專案載入與來源切換從不裁切既有字幕。

清單選取會同步目前編輯軌道；一般 refreshTable 只同步時間軸選取，不覆蓋使用者主動選的軌道。新增、改名、排列保留目前 ID；刪除目前軌道改選前一軌（首軌則下一軌），Undo 恢復選取。播放器高亮與使用者選取分離。

## 時間軸及播放器

時間軸固定 96 px 左欄，字幕與 V1 共用 `x = 96 + time/scale - scroll`。拖曳只保留 proposal；release 發出 cueEditRequested，MainWindow 驗證實際差異後建立一筆命令。Escape、失焦、setMedia(false)、dataChanged、setZoom 取消提案及邊緣計時器。移動／裁邊必須超過系統水平閾值才執行 snap 或 clamp；純垂直與微晃不改時間。cue press 不啟動 edgeTimer，真正拖曳後才啟動，edgeScroll 再檢查 moved；播放線維持定位與邊緣捲動。

Snapping 為 8 px 容差，候選含其他 cue 端點、播放線、次刻度、0 與影片結尾。30 ms timer 的 internalScroll 區分程式與手動捲動，維持 Auto Follow；播放線 seek 每 50 ms 節流，放開精確定位。Alt 強制移動，小於 6 px 區塊直接移動，其他邊緣寬 min(5,width/4)。

可見 cue 僅於資料、捲動、縮放、尺寸變更後重算。播放只重繪播放線前後細條，dirty region 過濾不相交矩形。同像素位置／相同選取不重繪。保留 v1.3.1 反向略過完全重複且被遮住的不透明矩形優化；不改字幕模型或順序。拖曳預覽／吸附 O(n)，提交才重建完整索引與表格。大量字幕的實測結果見 TEST_REPORT.md，沒有未經測量的 FPS 保證。

videoReady 與 updatePlaybackUiState 控制影片相依操作，入口仍有守衛。EndOfMedia 可重播與定位，載入／錯誤清除 F1 起點。QSignalBlocker 防止程式填表／背景高亮／回填滑桿形成修改循環。編輯器可見時暫緩高亮與自動捲動。ApplicationDeactivate 隱藏字幕工具窗，恢復時重新定位；預覽使用來源尺寸與 KeepAspectRatio 計算內容矩形。

QObject 子物件由 parent 擁有，延遲 callback 帶 this context。正式建置要求 Qt 6.5+，qmake 使用獨立 generated-ui，避免舊 uic 標頭遮蔽。沒有新增第三方依賴、工作執行緒或影片輸出路徑。
