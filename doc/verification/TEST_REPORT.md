# v1.4.0-beta 測試報告

日期：2026-12-21。基準：GitHub main / v1.3.1-beta d13a497。
環境：Windows NT 10.0.26320、Intel Core i5-12500H（16 邏輯處理器）、Qt 6.11.2、MinGW 13.1、C++17、Qt Multimedia FFmpeg 7.1.5 後端。沒有新增外部套件。

## 最終建置與測試

最終程式碼使用另外兩個全新目錄，沒有沿用舊版編譯產物：

| 驗證 | 結果 | 耗時 |
| --- | --- | ---: |
| build-v140-verified-debug：CMake / Ninja Debug configure + 全部建置，-j4 | 成功，exit 0 | 115.87 秒 |
| 該目錄完整 CTest，offscreen GUI | 9/9 通過，0 失敗 | 9.00 秒 |
| build-v140-verified-qmake：qmake Release + mingw32-make -j2 release | 成功，exit 0，無編譯 warning | 35.82 秒 |
| Windows 原生 track_tests | 通過，exit 0 | 2.73 秒 |
| Windows 原生 undo_tests | 通過，exit 0 | 8.12 秒 |
| Windows 原生 week4_tests | 通過，exit 0 | 2.06 秒 |

首次全新建置後 CTest 9/9、15.77 秒；其後僅補強實際左右裁邊與垂直拖曳的逐次 Undo/Redo 測試，增量建置後最終完整 CTest 9/9、9.00 秒。最終各組：week1 0.16、week2 2.43、week3 0.27、week4 0.72、gui_layout 0.16、player 0.60、track 1.30、project 0.19、undo 3.15 秒。CMake 找不到 optional Vulkan headers 的提示未阻止建置；本程式沒有新增 Vulkan 需求。

上述是自動化及程式產生的 GUI 事件測試，不是完整人工驗收。原生 QWidget 截圖已檢視深色介面、16:9 預覽容器、清單、固定軌道區、多軌時間軸、工具列及不可用按鈕狀態；原生影音表面／頂層字幕不保證包含於 QWidget::grab 截圖，因此不以截圖證明影片影格或字幕實際疊加已人工驗收。

開發中曾出現 history 銷毀時存取已釋放 Ui、文件切換使用舊查找索引等執行期失敗，均已修復並在全新目錄重跑。新增快捷鍵測試也曾找到隱藏的舊 editor，已改為實際可見 editor 並驗證 Escape 關閉；未刪除斷言以取得通過。最終沒有未解決的自動化失敗。

## 覆蓋與規格核對

| 目標 | 實際證據 |
| --- | --- |
| 原有七組測試 | week1～4、gui_layout、player、track 全保留；SRT 儲存改到新匯出入口，仍測提示取消／確認及全部 cue 輸出；新增軌道的舊斷言依本版要求改為保留目前軌道 |
| 空／多軌原生專案 | project_tests 往返空文件及有序 tracks、IDs、歸屬、Unicode、多行、毫秒、位置與視圖設定 |
| 路徑與影片 | 另存相對路徑、跨 Windows 磁碟保留絕對路徑、缺失影片仍保存字幕；undo_tests 重新連結及 Undo/Redo、成功載入後定位、已停止的同來源重開 |
| 完整驗證 | 每個必要根欄位缺失／錯誤型別、track/cue 子欄位缺失、重複 track/cue ID、未知 trackId、非法／小數時間、損壞 JSON、非法 UTF-8、過新或非整數 schema、最大精確 ID 與 SRT 時間 |
| 交易安全 | decode 失敗保留輸出、無效 save 保留原始位元組、I/O 失敗；GUI 開啟失敗保留文件／路徑／dirty／歷史，儲存失敗不改路徑或 clean；底層 QSaveFile commit |
| 專案與 SRT 區分 | GUI project shortcuts、SRT 合併／替換 Undo、全部軌輸出、明確排序及多軌警告；匯出在 dirty 與 clean 狀態均不改專案路徑／歷史／clean；自訂專案名稱不被另存檔名覆蓋 |
| 編輯歷史 | 增刪、文字／時間／軌道、整次拖曳、F1/F2、批次平移／刪除、增刪軌道／重新分配／改名／排列、SRT 合併／替換、影片重新連結均驗證 Undo/Redo |
| 歷史不變量 | 穩定 ID、原順序恢復、一次大量 move 只提交一筆、Escape／無效／無變更不新增、Redo 分支清除、200 筆容量及淘汰後還原、重開／新建清空、選取／播放／縮放不入歷史 |
| Clean State 與快捷鍵 | 儲存後 Undo 清除星號／Redo 恢復星號，清空歷史自動停用；QLineEdit 原生 Ctrl+Z 及 Ctrl+Shift+Z 隔離文件可用 Redo 分支，檢查 Ctrl+Y／Ctrl+Shift+Z 配置 |
| 互動修正 | 兩端裁邊在 Snapping 下 0/+2/-2 px 水平晃動仍保留時間、120 ms 邊緣長按不捲動、真正拖曳正常捲動、失焦／媒體／縮放取消並停 timer、編輯軌道重排／改名／新增保留 |
| 共用時間政策 | 表格與拖曳拒絕新的影片超界時間，平移整批拒絕；文字與純跨軌保留既有超界資料、允許縮減超界區段修正、Undo 不因影片長度而裁切 |
| 既有功能 | 播放狀態守衛、Fit、字幕優先順序／下層恢復、短字幕／Alt 強制移動、Snapping／Auto Follow、SRT UTF-8/BOM/LF/CRLF、多行與 24 小時以上時間仍有回歸 |
| 架構及版本 | MainWindow 單一模型、ProjectFile 與 GUI 分離、命令不持有表格指標、不儲存整份專案快照；CMake/qmake 1.4.0、應用程式 v1.4.0-beta、獨立 schema 1 |

## 效能觀測

單次 Debug 實測，不是嚴格 benchmark，數據有排程／視窗繪製波動；不宣稱相對前版提升、固定 FPS 或硬性延遲保證。專案 I/O 使用 100/1000/10000 筆有序短字幕；儲存時間包含驗證與 QSaveFile。Undo/Redo 修改一筆文字，時間包含整張表格、查找與預覽同步。拖曳為完全重疊字幕、Snapping 開啟，100 次 move 含預覽與強制重繪，期間不提交命令或重建整表。

最終 CTest / offscreen：

| 字幕數 | 儲存 ms | 讀取 ms | 單筆編輯提交 ms | Undo ms | Redo ms | 100 次拖曳重繪 ms |
| ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 100 | 3.369 | 9.391 | 2.698 | 3.117 | 2.690 | 25 |
| 1000 | 10.111 | 9.371 | 26.045 | 25.583 | 26.030 | 60 |
| 10000 | 78.045 | 31.372 | 258.676 | 255.024 | 252.481 | 410 |

同一程式碼 Windows 原生事件測試：

| 字幕數 | Undo ms | Redo ms | 100 次拖曳重繪 ms | 整表刷新 ms |
| ---: | ---: | ---: | ---: | ---: |
| 100 | 5.066 | 5.055 | 50 | 6 |
| 1000 | 41.820 | 42.005 | 85 | 41 |
| 10000 | 416.206 | 423.196 | 438 | 390 |

10000 筆字幕的命令提交及回放仍有可見的整表刷新成本；歷史只保存受影響值並不代表 GUI 更新為常數時間。保留重複矩形繪製優化；沒有在每次播放或 move 時建立 JSON 副本。

本機證據位於 build-v140-verified-debug/Testing/Temporary/LastTest.log、build-time.txt、undo-performance-offscreen.csv、native-results.csv、*-native.log、native-window.png，以及 build-v140-verified-qmake/qmake-build.log。這些建置／測試產物由 .gitignore 排除，不提交。

## 已知限制與人工驗收清單

- 尚需人工驗收完整長時間工作流程：跨資料夾移動專案／重新連結不同影片、不同 DPI 與視窗尺寸、極短字幕 Alt 手勢、影片切換中拖曳，以及原生影音與頂層字幕實際視覺疊加。
- 文字編輯器快捷鍵已有自動化；不同輸入法、多行輸入對話框與實體鍵盤的完整操作體驗仍待人工確認。
- 本版只讀 schema 1，過新版本明確拒絕，尚無其他 schema 的遷移需求或轉換器。
- SRT 無法保存軌道／ID／專案設定；不合法的 SRT 內容會明確拒絕輸出。原生專案仍保留完整文字與超界字幕。
- 歷史最多 200 筆，無自動儲存；大量文件的整表更新成本見上表。
- 無 Qt 電腦的部署尚待驗證。影片輸出、剪輯及 FFmpeg 輸出整合保留至 v2.0.0-beta。

## 儲存庫與發佈檢查

基準追蹤 48 個檔案，本版新增 7 個必要來源／測試／規格檔，發佈應為 55 個追蹤檔。使用者原有影片刪除與 tests/sample.srt 修改保留且排除提交；沒有刪除使用者素材或既有測試影片。建置、日誌及暫存專案不提交，測試專案於 QTemporaryDir 執行，不包含私人絕對路徑測資。

發佈前已確認遠端 main=d13a497，v1.0.0-beta 至 v1.3.1-beta 的五個 annotated tag 與本機一致，v1.4.0-beta 不存在。最終 Commit SHA、Tag、Push 與遠端對應驗證由發佈後回報提供；不得覆寫既有 tag 或 force push。
