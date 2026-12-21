# Subtitle Studio — Week 1

環境：Qt 6.11.2 / MinGW 13.1 / C++17。保留原有 Qt Designer 介面與 CMake、qmake 設定。

- MainWindow：選單、工具列、表格編輯、增刪、檔案對話框、未儲存提示與資料同步。
- SubtitleItem：字幕編號、毫秒時間與文字，提供 SRT 時間轉換（支援超過 24 小時）。
- SrtFileHandler：UTF-8 SRT 讀寫、LF/CRLF、多行字幕、格式檢查與匯出重新編號。使用 QSaveFile 避免寫入中斷破壞舊檔。

操作：新增字幕檔 → 新增一筆 → 雙擊時間或內容修改 → 儲存／另存新檔。多行字幕可由「字幕 → 修改多行字幕」編輯。編號自動維護。時間接受 HH:mm:ss,zzz 或 HH:mm:ss.zzz；輸出統一使用逗號。結束時間必須晚於開始時間，字幕不能為空或含空白分隔行。匯入會取代整份文件，失敗時保留目前資料。空檔案可作為空字幕文件。

測試檔：tests/sample.srt（中英文、多行及毫秒）。

CMake 建置後執行 ctest --test-dir <建置目錄> --output-on-failure。week1_tests 使用 offscreen 平台建立視窗，檢查新增、修改、刪除與重新編號，並檢查 UTF-8 多行往返、兩種換行、超過 24 小時、無效時間及失敗時資料保留。

本階段未實作：影片播放、視覺化時間軸、F1/F2 打軸、整批時間平移。相關介面維持預留或停用。
