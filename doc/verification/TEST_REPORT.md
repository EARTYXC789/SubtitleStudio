# Subtitle Studio 驗證紀錄

本文件依版本由新到舊記錄歷次實機建置、自動化測試與靜態審查結果。

## v3.0.0-beta 自動產生字幕與實機回歸驗證

基準為 `81b29c4`（承接 `v2.3.3-beta`）。本版新增離線語音辨識自動上字幕模組（`autosubtitle.h/.cpp`）、整併 FFmpeg 與 Whisper 外部工具安裝指南（[EXTERNAL_TOOLS.md](../guide/EXTERNAL_TOOLS.md)），並於 **Windows 11 + Qt 6.11.2（MinGW GCC 13.1.0）+ CMake + Ninja** 完成實機編譯與全套自動化測試回歸。

| 範圍 | 實際執行與結果 |
| --- | --- |
| CMake + Ninja 建置 | 全新納入 `autosubtitle.h/.cpp` 與版本 `3.0.0` 後完整建置成功（0 錯誤、0 警告） |
| `qmake` 專案檢查 | 獨立暫存目錄執行 `qmake SubtitleStudio.pro CONFIG+=release` 退出碼 `0` |
| 自動化單元測試 | CTest **10/10 通過**（`week1_tests`～`week4_tests`、`gui_layout_tests`、`player_tests`、`track_tests`、`project_tests`、`undo_tests`、`export_tests`，總耗時 `11.32 s`） |
| 說明文件與連結檢查 | 檢查全儲存庫 21 份 `.md` 文件相對連結與殘留文字，皆為 0 錯誤 |

- **備註**：本版已驗證編譯、qmake 與全套既有回歸測試；跨語系長片 Whisper 實際辨識準確度、CUDA／CPU 預編譯版本相容性與無 Qt 環境 `windeployqt` 部署維持人工實機驗收範疇。

## v2.3.3-beta 錯誤修復、效能優化與實機回歸驗證

基準為 `v2.3.2-beta`（`ca67e74`）。本版於 **Windows 11 + Qt 6.11.2（MinGW GCC 13.1.0）+ CMake + Ninja + FFmpeg 8.1 / ffprobe 8.1** 實機完成完整重新編譯、靜態分析、10 組自動化測試、效能基準前後對照，以及 Windows 原生 QPA 與真實 MP4 編碼／解碼端對端驗證（終結 `v2.3.1-beta`～`v2.3.2-beta` 僅做靜態檢查之待驗收狀態）。

### 1. 實機挖掘並修復之錯誤與邊界防護

| 編號 | 模組／位置 | 問題根因 | 修復方式與回歸測試 |
| --- | --- | --- | --- |
| Bug 1 | `SubtitleEditor::State`（`subtitleeditor.cpp`） | `syncQuickBar()` 於 `QSignalBlocker` 下呼叫 `quickFont->setCurrentIndex()`，抑制了 `QFontComboBox` 內部更新 `currentFont()`；使用者點選字型觸發 `activated` 時讀到舊字型，且呼叫 `setCurrentFont()` 在無字型環境會觸發模型重刷 | `QComboBox::activated(int index)` 直接讀取 `quickFont->itemText(index)`，移除 `setCurrentFont()` 副作用；增補 `player_tests.cpp` 與原生 Windows QPA（262 種字型）驗證 |
| Bug 2 | `MainWindow::toggleFullscreen()`（`mainwindow.cpp`） | 退出全螢幕時先將 `previewOverflow` 插入索引 2、再將 `previewAspectContainer` 插入索引 1，導致 `previewOverflow` 被推至索引 3（落到 `mediaAlertBar` 下方） | 改為先插入 `previewAspectContainer`（索引 1）再插入 `previewOverflow`（索引 2）；增補 `gui_layout_tests.cpp` 版面順序斷言 |
| Bug 3 | `TimelineWidget::contextMenuEvent()`（`timelinewidget.cpp`） | 於 `y = 30..31`（刻度列底端與首軌頂端 2px 間隙）按右鍵時，`(-2) / 34 == 0` 因 C++ 負整數向零截斷誤判為第 0 軌並彈出右鍵選單 | 計算 `laneY` 後先檢查 `laneY < 0` 即早退忽略；增補 `track_tests.cpp` 間隙右鍵回歸測試 |
| Bug 4 | `MainWindow` 字幕清單右鍵（`mainwindow.cpp`） | `subtitleTable` 的 `customContextMenuRequested` 在選取被點擊列前先讀取 `trackSelector->currentData()`；當目前選中鎖定軌 S1 而右鍵點擊解鎖軌 S2 列時，誤將「新增字幕／貼上字幕」停用 | `row >= 0` 時直接傳入 `subtitles.at(row).trackId`；增補 `track_tests.cpp` 跨鎖定軌右鍵選單驗證 |
| Bug 5 | `VideoExporter::start()`（`videoexporter.cpp`） | `start()` 先以 `normalizedTarget()` 補齊 `.mp4` 存入 `settings.target`，卻對未補副檔名的原始 `s.target` 檢查 `QFileInfo::exists(s.target) && !s.overwrite`，當同路徑存在同名資料夾時誤報目標已存在 | 統一檢查正規化後的 `settings.target` 與 `settings.source`；增補 `export_tests.cpp` 與真實 FFmpeg 8.1 同名資料夾輸出測試 |
| 邊界／警告 | 全專案 19 個正式檔 + 10 個測試檔 | Qt 6.11 `QImage::mirrored` 棄用警告、70+ 處聚合初始化 `-Wmissing-field-initializers`、`TimelineWidget` 拖曳草稿軌道缺席回退 `-1`、`~MainWindow()` 未先取消執行中 `mediaProbe`、`editSubtitleById()` CRLF 正規化、`ProjectFile::save()` 四組色碼完整驗證、`clang-tidy` `QJsonArray` 迴圈隱式參考轉換 | 全面修正至 `-Wall -Wextra` **0 錯誤、0 警告**，`clang-tidy`（`bugprone-*`）使用者程式碼 **0 警告** |

### 2. 效能基準實測對照（`RelWithDebInfo`，同一測試機環境）

| 量測項目 | 優化前（`v2.3.2-beta` 基準） | 優化後（`v2.3.3-beta`） | 改善幅度 |
| --- | --- | --- | --- |
| `DRAG_PERF 10000`（10,000 筆重疊字幕 × 100 次拖曳預覽重繪） | `3,334 ms` | **`114 ms`** | **29.2× 加速（耗時減少 96.6%）** |
| `PERF 10000` 索引建置（`build ns`） | `1,367,900 ns` | **`1,044,800 ns`** | 減少 23.6% |
| `PERF 10000` 表格刷新 / 1,000 次同步（`table ms` / `sync ms`） | `324 ms` / `27 ms` | **`277 ms` / `18 ms`** | 減少 14.5% / 33.3% |
| `TRACK_PERF 10000` 時間軸索引 / 表格刷新 | `2,323,600 ns` / `426 ms` | **`2,084,000 ns` / `354 ms`** | 減少 10.3% / 16.9% |
| `PROJECT_PERF 10000` `.ssp` 儲存 / 載入（`save_ns` / `load_ns`） | `155.84 ms` / `69.60 ms` | **`126.95 ms` / `50.81 ms`** | 減少 18.5% / 27.0% |
| `UNDO_PERF 10000` 單筆編輯 / Undo / Redo | `1.22 ms` / `1.12 ms` / `1.12 ms` | **`1.17 ms` / `1.05 ms` / `1.10 ms`** | 穩定維持 ~1.1 ms |
| CMake 完整建置編譯單元數 / CTest 10 組總執行時間 | ~195 步驟 / `16.58 s` | **59 步驟 / `10.78 s`** | 建置目標減少 70%、測試時間縮短 35% |

### 3. 建置與自動化／實機測試結果

- **CMake + Ninja 建置**：`-DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_CXX_FLAGS="-Wall -Wextra"` `--clean-first` 全新編譯 59/59 目標成功，**0 錯誤、0 警告**。
- **qmake + MinGW Make 建置**：獨立目錄執行 `qmake ../SubtitleStudio.pro CONFIG+=release` 與 `mingw32-make -j4 release` 產出 `SubtitleStudio.exe`，**0 錯誤、0 警告**。
- **CTest 自動化測試套件**：**10/10 全數通過**（`week1_tests`、`week2_tests`、`week3_tests`、`week4_tests`、`gui_layout_tests`、`player_tests`、`track_tests`、`project_tests`、`undo_tests`、`export_tests`，含所有新增回歸測試）。
- **Windows 原生 QPA + 真實 FFmpeg 8.1 端對端驗證**：實機視窗模式下執行 `player_tests.exe` 與端對端探針通過，涵蓋真實系統字型選單觸發、視訊解碼預覽、全螢幕切換還原、時間軸與清單右鍵互動、ffprobe 8.1 串流探測、透明 PNG + `ffconcat` 合成、H.264/AAC 編碼、完整錯誤即停解碼驗證與原子檔案提交。
- **介面繁體中文化與人性化文案覆核**：確認 `main.cpp` 載入 Qt 內建 `qtbase_zh_TW.qm` 與全部 6 個 `.ui` 表單、對話框、選單及錯誤提示文案調整後，重新執行 CMake/Ninja（`-Wall -Wextra` 0 警告）、`qmake` Release 與 CTest **10/10（10.82 秒）**皆全數通過。
- **待人工補充驗收範疇**：VFR 極端時間戳、HDR 色彩映射與無 Qt 環境 `windeployqt` 部署仍維持既有人工驗收範疇。

## v2.3.2-beta 靜態檢查

基準為 `v2.3.1-beta`（`f0336d3`）。本版執行原始碼、clangd 語意及 Git 差異檢查。未執行建置配置、編譯、連結、應用程式、單元／整合／GUI 測試、效能基準或其他動態分析。

- 透過靜態符號與引用檢查追蹤 `refreshTable()`、`changeCues()`、`setTracks()` 的時間軸更新鏈，並以全文搜尋核對 Qt 訊號接線、事件入口和既有測試呼叫端。
- 靜態核對吸附的 8 像素邊界、各類候選的等距優先順序、共同時間邊界與排除拖曳列。核對命中篩選對長字幕、2 像素下限、捲動、縮放及空資料的處理。
- clangd 使用現有的編譯資料庫及 `uic` 標頭檢查核心模組與兩個測試檔，無語意錯誤。主視窗與既有測試資料仍有部分聚合初始化警告。`track_tests.cpp` 補上測試入口回傳值。影片預覽保留非作用中條件分支仍使用的 `<limits>` 標頭。
- `track_tests.cpp` 新增空模型／空軌道、吸附容許範圍與等距優先、共用邊界、自身排除、選取與重疊命中、雙向捲動及縮放、增刪修與 Undo／Redo、載入專案重建、軌道重排與兩種預覽的拖曳提案案例。
- `export_tests.cpp` 新增輸出探測轉入解碼、取消及無效編碼拒絕的案例，測試路徑可在啟動外部工具前完成。這些案例均未執行，效能結果僅有理論複雜度。 [開發者指南](../technical/ARCHITECTURE.md#v232-beta-的時間軸與預覽索引)

## v2.3.1-beta 靜態檢查

基準為 `v2.3.0-beta`（`9938140`）。本版只做靜態檢查，未執行編譯、建置、建置配置、應用程式、單元／整合／GUI 測試、效能基準或其他動態分析。

- 透過符號搜尋、引用分析與全文檢索核對主要模組的直接呼叫、Qt 訊號接線及測試原始碼。
- 核對拖曳與播放的毫秒邊界、預覽影格世代、字幕 ID 與復原資料、SSP Schema 驗證、SRT 錯誤優先順序及輸出各階段的取消與提交順序。
- 以既有編譯資料庫供 clangd 做語意檢查。主程式進入點、字幕模型、專案存取、渲染器、時間軸及影片輸出無錯誤或警告。影片預覽有一項 `<limits>` 未使用提示，程式確有以 `std::numeric_limits` 防止微秒運算溢位，因此保留標頭。主視窗及字幕編輯器缺少 `uic` 標頭，已人工檢視變更區域及引用，完整語意診斷仍受限。
- 檢查 Git 差異、`git diff --check`、版本欄位及 Qt Designer XML。表單僅更新視窗標題版本字串。
- 靜態檢閱 `project_tests.cpp`、`week1_tests.cpp`、`week2_tests.cpp`、`week3_tests.cpp`、`track_tests.cpp`、`undo_tests.cpp` 及 `export_tests.cpp` 的相關案例。執行時行為、真實 FFmpeg 輸出與效能幅度均待實測。

## v2.3.0-beta 模組整併與回歸驗證

| 範圍 | 實際執行與結果 |
| --- | --- |
| 模組整併 | 正式原始碼由 32 個 `.h/.cpp` 整併為 19 個（移除 13 個微型檔，保留全部 6 個 `.ui` 檔與 10 組測試）；清除 `SubtitleStudio/` 內舊版 in-source `qmake` 編譯殘留物 |
| 建置系統 | Windows 11 + Qt 6.11.2（MinGW 13.1）／CMake + Ninja 編譯 0 錯誤；獨立建置目錄 `qmake` 驗證退出碼 `0` |
| 自動化單元測試 | CTest **10/10 通過**（`week1_tests`、`week2_tests`、`week3_tests`、`week4_tests`、`gui_layout_tests`、`player_tests`、`track_tests`、`project_tests`、`undo_tests`、`export_tests`） |

本版未變更 GUI 視覺設計、互動邏輯、渲染路徑與 SSP Schema 2 格式；100%／150% DPI GUI 與真實 FFmpeg MP4 輸出實機驗收沿用 v2.2.0-beta 紀錄。

## v2.2.0-beta 實機建置、測試與 GUI／FFmpeg 驗收

| 範圍 | 實際執行與結果 |
| --- | --- |
| 建置系統 | Windows 11 + Qt 6.11.2（MinGW 13.1）／CMake + Ninja 編譯 0 錯誤；`qmake ../SubtitleStudio.pro` 退出碼 0 |
| 自動化單元測試 | CTest **10/10 通過**（`week1_tests`、`week2_tests`、`week3_tests`、`week4_tests`、`gui_layout_tests`、`player_tests`、`track_tests`、`project_tests`、`undo_tests`、`export_tests`） |
| 實機 GUI 與 DPI | Windows 原生 QPA 啟動驗證 100% 與 150% DPI：黑灰無縫 FILL 版面、傳統選單列、5 個 `.ui` 對話框、滑出式符號快捷樣式列（含復原／重做）、時間排序與 `編號\|軌道\|開始時間\|結束時間\|字幕內容` 欄序、軌道色拖曳框＋桃亮紅 `#FF3B6B` 吸附線、Esc 取消、鎖定保護、全螢幕 HUD |
| 真實 FFmpeg MP4 輸出 | 實機執行 FFmpeg 8.1／ffprobe 輸出 MP4 並抽幀比對純輸出預覽（`t=2.6s`）；實測 90° 旋轉 MP4、奇數像素 `321×241`＋SAR 4:3＋非零 PTS 3.5s MP4、多影片流保守拒絕，以及 Schema 1 → Schema 2 遷移 |

剩餘未於實體環境測得之邊界項目（VFR 可變幀率影片、鏡像矩陣影片、BT.601／BT.709／HDR 色彩目視比對、實體低磁碟空間磁區與無 Qt 電腦 `windeployqt` 部署）已明確記錄於完整報告。

[v2.2.0-beta GUI 與實機驗收報告](V2_2_0_GUI_VERIFICATION.md)

## v2.1.0-beta 靜態檢查

- 檢視模型與專案往返路徑、舊 Schema 遷移、樣式欄位型別與範圍、鎖定修改入口、選取 ID、暫存與正式命令的界線，以及雙向座標轉換。
- 檢視預覽及輸出共用排版、PNG 快取等值比對、資源與來源安全、探測生命週期，以及 CMake／qmake 的來源與 Qt 模組設定。
- 更新 Schema 1／2、覆寫、定位、穩定選取與影片流拒絕的回歸測試原始碼。實機驗收清單見開發日誌。

本版未執行編譯、CMake configure/build、qmake、CTest、單元測試、GUI、FFmpeg、ffprobe 或實際影片輸出。

[v2.1.0-beta 開發日誌](V2_1_0_DEVELOPMENT.md)

## v2.0.5-beta 靜態檢查報告

| 範圍 | 檢查與測試原始碼 |
| --- | --- |
| 媒體初始化 | 審閱背景探測、來源版本、已切換影片、影片流比對、預覽回退及輸出前再次驗證 |
| 樣式 | 增補完整欄位往返、舊檔預設、非法顏色與數值、原子拒絕、復原／重做與專案重開案例 |
| 合成 | 增補相同字幕重用、毫秒區間合併、磁碟配額及記憶體上限的案例，保留 Alpha、時間戳及安全提交測試 |
| 建置 | 核對 Designer 版本、CMake／qmake 標頭與 Qt 模組依賴，檢查 Git 差異 |

未執行編譯、單元測試、GUI 測試或實際輸出，也未啟動 FFmpeg、ffprobe 或測試程式。待人工驗收跨來源快速切換、FFmpeg 缺失、不同後端的旋轉／鏡像與 DAR、VFR 及非零起點、高 DPI 與全螢幕、磁碟空間不足、取消和輸出影音同步。

## v2.0.4-beta 靜態檢查報告

| 範圍 | 靜態審查及新增／更新的回歸測試原始碼 |
| --- | --- |
| 共用排版 | 檢查參考字級、字重、描邊、行距、軌道間距、Unicode、多行文字和安全邊界。三條重疊字幕依軌道及同軌優先序排列 |
| 空間與模式 | 720p、1080p、1440p、4K、直向、4:3、21:9、非方形像素、旋轉 viewport、DPI 與編輯外框切換；同一排版可渲染至預覽及輸出像素大小 |
| 字幕時間 | 檢查半開毫秒區間、1 ms 事件、變更時點、空白影像重用、尾端清除，以及播放指標與已呈現影格各自的增量游標 |
| 圖層輸出 | 比對共用 Qt 光柵與 PNG 解碼資料，檢查透明／半透明像素、FFmpeg 非預乘 Alpha 與 VFR 參數 |
| 資源與提交 | 背景取消、清理、字幕事件／影像／暫存容量限制。保留來源身分、原子替換及 QSaveFile 的既有驗證原始碼 |
| 版本與建置 | 靜態比對 Qt 6.5+ API、C++17 標頭、Designer XML、CMake／qmake 來源清單及版本欄位 |

本版未執行建置、測試、GUI、FFmpeg、ffprobe、實際輸出或效能量測。相同 Qt 排版與繪製路徑只證明架構對齊，像素差異與感知同步需實際核對。

## v2.0.3-beta 靜態檢查報告

| 項目 | 靜態審查及回歸測試原始碼 |
| --- | --- |
| 預覽層級與裁切 | 子元件共同繪製影片與字幕；測試檢查子元件隸屬、播放器重用、局部 Fit 座標與對話框開啟時的視窗關係 |
| 字幕排列 | 多軌優先順序及彩框、Unicode、換行、過長字幕、空間不足與暫停編輯 |
| 畫面及尺寸 | 16:9 容器、直向與 4:3 排版、旋轉與 viewport 的合成影格、100/125/150/200% 渲染目標、全螢幕及負座標移動 |
| 生命週期 | 接收最新影格、有限的轉換待辦、清空與重建 sink；測試載入、播放停止、跳轉與清除來源 |
| 輸出與來源 | 來源 ID、有效路徑、大小與修改時間；同大小與日期的檔案替換、duration_ts、未知影片時長、音訊早於畫面、影音相對時間 |
| 提交 | 原子替換與 QSaveFile 分開驗證，預期提交前取消保留原檔、後備複製寫入一個區塊後取消、成功提交後取消無效、重入只完成一次 |
| 建置與版本 | 靜態比對 CMake、qmake、Designer XML、Qt 6.5/6.7/6.8+ 的轉換 API 分支與 v2.0.3-beta 版本欄位 |

未執行編譯、建置、CMake configure、qmake、CTest、測試程式、GUI、FFmpeg、ffprobe、輸出或效能量測。

## v2.0.2-beta 靜態檢查報告

本版僅審閱原始碼與建置設定；未編譯、建置、configure、qmake、CTest、執行任何測試、GUI、FFmpeg、ffprobe 或 benchmark。

| 問題／要求 | 修改與審查結果 |
| --- | --- |
| 重構後間接依賴 | project_tests 直接引入 QDir／QFile／QJsonDocument／QJsonObject／QJsonArray，undo_tests 加 JSON、export_tests 加 QDir；其他使用處同步補直接依賴 |
| 標頭獨立引入 | subtitlemodel include 去重並置頂；geometry、QByteArray 等值型別直接 include；仍為 10 個 .h，無 .hpp、無失效本地 include 路徑 |
| 宣告／定義與建置 | 逐一核對新增 inspect／resolveProbe／timingError／inactivityTimeout／fileIdentity 與 signal；來源／Qt 模組未新增 |
| 提交前／後取消競態 | commitStarted 防重入、原子操作成功即鎖定 published 再發 100%／finished；晚到取消不回報為取消成功 |
| callback／清理 | worker、copy callback 帶序號；結束後清理暫存，析構取消並回收程序／執行緒 |
| 音訊來源一致 | 設定視窗非同步 ffprobe inspect，使用絕對 stream index、語言、標題、自動第一有效音訊及靜音 |
| 時間基準與驗證 | copyts／start_at_zero 共用容器起點、fps_mode passthrough；移除 count_packets 重複全片讀取，保留完整 error-fatal 解碼與逾時偵測 |
| 目標身分及空間 | 比對父目錄／目標原生 file ID；本機 NTFS／ReFS 及 POSIX 支援原子替換，其他檔案系統維持 QSaveFile |

## v2.0.1-beta 靜態審查與驗收範圍

本版只進行原始碼與設定檔靜態檢查；未執行編譯、建置、測試、GUI、FFmpeg 或 ffprobe。

| 要求 | 原始碼與靜態審查證據 |
| --- | --- |
| MP4 路徑安全 | normalizedTarget、targetError、sameFile：副檔名、相對路徑、canonical parent、符號連結、Windows 檔案 ID／POSIX inode、來源與受保護專案／SRT |
| 覆寫與提交 | 既有檔確認；targetUnchanged 比對父目錄、存在狀態、大小與修改時間；新目標 no-replace 發布，既有檔 QSaveFile 禁止 direct fallback |
| 背景字幕與效能 | QThread 捕獲不可變設定與資料、atomic 取消；Sweep Line 排序事件並合併相鄰相同位置 |
| 媒體與相容性 | ffprobe JSON 排除 attached_pic；H.264/AAC、yuv420p、奇數解析度補邊、DAR、旋轉清理與解碼驗證 |
| 標頭與建置 | 13 → 10 個自訂 .h，無殘留 .hpp include；CMake/qmake 及測試來源同步 |

## v2.0.0-beta 靜態檢查紀錄

本版僅檢閱原始碼，未執行編譯、建置、連結、CMake configure、qmake、CTest、FFmpeg 或應用程式。

- 已檢閱標頭與定義、Qt typed signal/slot、QObject 所有權、QProcess 非同步狀態、編碼器／濾鏡檢查、獨立 argv、來源保護、QSaveFile 原子提交及暫存清理。
- 新增 `tests/export_tests.cpp`（未執行），涵蓋特殊路徑 argv、ASS 控制字元與換行、多軌事件、進度值與來源保護。

## v1.5.3-beta 靜態檢查紀錄

基準為 `v1.5.2-beta`（`4e3c040`）。本版未編譯、建置、執行測試或啟動應用程式。

- 獨立量測文字寬度、換行高度及內距；Fit 寬度 90% 上限向下取整，字型下限 10 logical pixels。
- 最小字型逐段選取可容納字幕再嘗試放大；剪下共用 QAction 狀態受 `videoReady` 限制，回讀剪貼簿驗證通過才刪除。
- `track_tests.cpp` 與 `player_tests.cpp` 補強多行量測、Fit 邊界與離線剪下回歸測試原始碼（未執行）。

## v1.5.2-beta 靜態檢查紀錄

基準為 `v1.5.1-beta`（`fbe8088`）。本版只做靜態檢查，未進行編譯、測試執行或應用程式啟動。

- 修復拖曳節流尾端定位遺失、預覽預留行高與實際換行高度不一致、無影片狀態下貼上入口未同步，以及單筆編輯 Undo/Redo 重建整張表格等問題。
- 更新 `player_tests.cpp`、`track_tests.cpp`、`week4_tests.cpp` 與 `undo_tests.cpp` 回歸案例（未執行）。

## v1.5.1-beta 靜態檢查紀錄

基準為 `v1.5.0-beta`（`0a30596`）。本版未執行編譯、測試或啟動應用程式。[v1.5.0-beta 歷史紀錄](../archive/TEST_REPORT-v1.5.0-beta.md)僅供歷史查閱。

- 修復預覽高度不足重疊、無影片進入全螢幕、重複安裝事件過濾器、多軌貼上跨度檢查、超長時間軸截斷與跨文件選取殘留等問題。
