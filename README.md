# Subtitle Studio — v2.0.5-beta

Qt 6.5+ / C++17 字幕編輯器：原生 `.ssp` 專案、Undo/Redo、可直接編輯的多軌時間軸、影片播放、SRT 交換、多字幕同步及全螢幕預覽。

`.ssp` 保存影片路徑、全部軌道與字幕的穩定 ID、排列、文字、毫秒時間及操作設定；`.srt` 用於與其他字幕工具交換文字及時間，不含專案或軌道資訊。Ctrl+S 儲存 `.ssp`；SRT 請使用檔案選單的匯入／匯出。

- [建置與使用方法](doc/guide/README.md)
- [專案格式規格](doc/technical/PROJECT_FORMAT.md)
- [靜態檢查與待驗收清單](doc/verification/TEST_REPORT.md)
- [架構與資料流](doc/technical/ARCHITECTURE.md)
- [更新紀錄](doc/history/CHANGELOG.md)
- [v2.0.5-beta 開發日誌](doc/verification/V2_0_5_DEVELOPMENT.md)

預覽與 MP4 輸出使用同一套 Qt 字幕排版與繪製。字級預設 36，以 1080p 顯示高度為基準。切換「編輯外框」可查看輸出樣式，請從「字幕 → 專案字幕字級」調整，修改可復原並儲存到各自的 SSP。影片載入後會在背景讀取顯示比例與時間基準。

FFmpeg 將帶有毫秒時間戳的透明字幕影像合成到影片，保留可變影格率及影音相對時間。請使用包含 libx264、AAC、PNG、concat 和 overlay 的 FFmpeg 套件（含 ffprobe）。

本版依開發限制未執行建置、測試或啟動應用程式，僅做靜態檢查。本版包含 FFmpeg 影片輸出；不包含剪輯或自動儲存。

## 專題文件與歷史紀錄

- [專題企畫書](doc/project/12組專題企畫書.pdf)
- [期末專題](doc/project/12組期末專題.pdf)
- [GUI 截圖](doc/images/gui-remake.png)
- [歷史開發文件](doc/archive)
- [本次清理紀錄](doc/history/CLEANUP.md)

## v2.0.0-beta

字幕外框依文字與內距獨立量測，最大為 Fit 影片寬度 90%，最低字型 10 logical pixels。略過無法容納的字幕後繼續排列，保留溢出提示。無有效影片時禁止剪下，保留複製及文字編輯器原生操作。一般及全螢幕共用排列邏輯；schema 1 與 SRT 不變。

未來版本待處理：影片搬移後自動搜尋及立即重新連結；不同路徑重新連結時保留播放位置。

本版僅靜態檢查，未建置或執行測試。

## v2.0.0-beta 影片輸出

檔案選單的「輸出影片」支援 MP4 / libx264 H.264 / AAC，將多軌字幕永久合成。
需要自行安裝 FFmpeg（含 libx264、AAC、libass）；不隨專案散布二進位檔。
詳見 [安裝及輸出說明](doc/guide/README.md)。本版僅靜態檢查，尚未建置或實際輸出驗證。

## v2.0.1-beta

影片輸出增加 ffprobe 探測、音訊流選擇、yuv420p、奇數尺寸補邊、容器／封包／解碼驗證、
背景 Sweep Line 字幕生成與安全路徑檢查。自訂標頭 13 → 10 個，統一為 .h。
本版只進行靜態原始碼審閱，未執行編譯、測試或任何影片工具。

## v2.0.2-beta

修正重構後的直接 include、提交進度重入取消競態與音軌排序不一致。
音訊選單和編碼共用 ffprobe stream index；驗證加入起點與相對時間檢查，
移除重複封包掃描並顯示解碼進度。支援的本機檔案系統可原子替換而不複製整份影片。
本版只做靜態檢查，未編譯、執行測試、FFmpeg、ffprobe 或實際輸出。
