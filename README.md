# Subtitle Studio — v1.5.2-beta

Qt 6.5+ / C++17 字幕編輯器：原生 `.ssp` 專案、Undo/Redo、可直接編輯的多軌時間軸、影片播放、SRT 交換、多字幕同步及全螢幕預覽。

`.ssp` 保存影片路徑、全部軌道與字幕的穩定 ID、排列、文字、毫秒時間及操作設定；`.srt` 用於與其他字幕工具交換文字及時間，不含專案或軌道資訊。Ctrl+S 儲存 `.ssp`；SRT 請使用檔案選單的匯入／匯出。

- [建置與使用方法](doc/guide/README.md)
- [專案格式規格](doc/technical/PROJECT_FORMAT.md)
- [靜態檢查與待驗收清單](doc/verification/TEST_REPORT.md)
- [架構與資料流](doc/technical/ARCHITECTURE.md)
- [更新紀錄](doc/history/CHANGELOG.md)

多軌貼上須載入有效影片，並保留軌道間距。預覽按 Fit 影片區域調整字幕字級，優先完整顯示上方軌道。空間不足時會提示，可放大預覽或切換全螢幕。

本版依開發限制未執行建置、測試或啟動應用程式，僅做靜態檢查。影片輸出、剪輯及 FFmpeg 輸出整合預留至 v2.0.0-beta，本版不包含自動儲存。

## 專題文件與歷史紀錄

- [專題企畫書](doc/project/12組專題企畫書.pdf)
- [期末專題](doc/project/12組期末專題.pdf)
- [GUI 截圖](doc/images/gui-remake.png)
- [歷史開發文件](doc/archive)
- [本次清理紀錄](doc/history/CLEANUP.md)
