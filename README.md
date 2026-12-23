# Subtitle Studio — v2.1.0-beta

Subtitle Studio 是使用 Qt 6.5+／C++17 的多軌字幕編輯器。在影片預覽中可選取、拖曳定位、調整字級與換行範圍，也可從清單或時間軸複選後批次調整樣式、位置與對齊。

`.ssp` Schema 2 保存專案、軌道及字幕的樣式、定位、軌道狀態與既有編輯資料。開啟 Schema 1 會在記憶體遷移，可用「另存專案」保留舊檔。SRT 用於交換文字與時間。

- [建置與使用方法](doc/guide/README.md)
- [專案格式規格](doc/technical/PROJECT_FORMAT.md)
- [靜態檢查與待驗收清單](doc/verification/TEST_REPORT.md)
- [架構與資料流](doc/technical/ARCHITECTURE.md)
- [更新紀錄](doc/history/CHANGELOG.md)
- [v2.1.0-beta 功能規格](doc/design/V2_1_0_FUNCTIONAL_SPEC.md)
- [v2.1.0-beta 開發日誌](doc/verification/V2_1_0_DEVELOPMENT.md)
- [給星極的 GUI 交接](doc/design/V2_1_0_GUI_HANDOFF.md)

預覽與 MP4 輸出共用字幕排版和繪製。關閉「編輯外框」可依軌道的影片輸出設定預覽。字幕及軌道可各自覆寫字型、字色、描邊、間距、對齊、背景與陰影等樣式。預設字級為 36，以 1080p 顯示高度為基準。

FFmpeg 將帶有毫秒時間戳的透明字幕影像合成到影片，保留可變影格率及影音相對時間。請使用包含 libx264、AAC、PNG、concat 和 overlay 的 FFmpeg 套件（含 ffprobe）。

本版僅做靜態檢查。建置、單元測試、GUI、FFmpeg、ffprobe 與實際影片輸出皆未執行。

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
