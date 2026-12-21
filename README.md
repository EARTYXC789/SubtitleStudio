# Subtitle Studio — v1.4.0-beta

Qt 6.5+ / C++17 字幕編輯器：原生 `.ssp` 專案、Undo/Redo、多軌時間軸、影片播放、SRT 交換及同步字幕預覽。

`.ssp` 保存影片路徑、全部軌道與字幕的穩定 ID、排列、文字、毫秒時間及操作設定；`.srt` 用於與其他字幕工具交換文字及時間，不含專案或軌道資訊。Ctrl+S 儲存 `.ssp`；SRT 請使用檔案選單的匯入／匯出。

- [建置與使用方法](doc/guide/README.md)
- [專案格式規格](doc/technical/PROJECT_FORMAT.md)
- [測試結果、效能及人工驗收清單](doc/verification/TEST_REPORT.md)
- [架構與資料流](doc/technical/ARCHITECTURE.md)
- [更新紀錄](doc/history/CHANGELOG.md)

Beta 版；自動化結果與人工驗收分開記錄。影片輸出、剪輯及 FFmpeg 輸出整合預留至 v2.0.0-beta，本版不包含自動儲存。
