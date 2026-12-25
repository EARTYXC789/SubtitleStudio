# SubtitleStudio 驗證紀錄

## v2.3.3-beta 錯誤修復、效能優化與實機回歸驗證

基準為 `v2.3.2-beta`（`ca67e74`），工作分支為 `TEST-OP`。本版於 **Windows 11 + Qt 6.11.2（MinGW GCC 13.1.0）+ CMake + Ninja + FFmpeg 8.1 / ffprobe 8.1** 實機完成完整重新編譯、靜態分析、10 組自動化測試、效能基準前後對照，以及 Windows 原生 QPA 與真實 MP4 編碼／解碼端對端驗證（終結 `v2.3.1-beta`～`v2.3.2-beta` 僅做靜態檢查之待驗收狀態）。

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
- **保留事項**：使用者工作區既有的本機 `SubtitleStudio/tests/sample.srt` 修改依約保留且不納入提交；VFR 極端時間戳、HDR 色彩映射與無 Qt 環境 `windeployqt` 部署仍維持既有人工驗收範疇。

## v2.3.2-beta 靜態檢查

基準為 `v2.3.1-beta`（`f0336d3`）。本版執行原始碼、clangd 語意及 Git 差異檢查。未執行建置配置、編譯、連結、應用程式、單元／整合／GUI 測試、效能基準或其他動態分析。

- 使用 Serena MCP 確認作用中的專案及主要符號。由 `refreshTable()`、`changeCues()`、`setTracks()` 追蹤時間軸更新。Serena 未回傳全部 C++ 引用時，以 `rg` 核對 Qt 訊號接線、事件入口和既有測試呼叫端。
- 靜態核對吸附的 8 像素邊界、各類候選的等距優先順序、共同時間邊界與排除拖曳列。核對命中篩選對長字幕、2 像素下限、捲動、縮放及空資料的處理。
- clangd 使用現有的 Qt Creator 語意設定及 `uic` 標頭檢查核心模組與兩個測試檔，無語意錯誤。主視窗與既有測試資料仍有部分聚合初始化警告。`track_tests.cpp` 補上測試入口回傳值。影片預覽保留非作用中條件分支仍使用的 `<limits>` 標頭。
- `track_tests.cpp` 新增空模型／空軌道、吸附容許範圍與等距優先、共用邊界、自身排除、選取與重疊命中、雙向捲動及縮放、增刪修與 Undo／Redo、載入專案重建、軌道重排與兩種預覽的拖曳提案案例。
- `export_tests.cpp` 新增輸出探測轉入解碼、取消及無效編碼拒絕的案例，測試路徑可在啟動外部工具前完成。這些案例均未執行，效能結果僅有理論複雜度。 [開發者指南](../technical/ARCHITECTURE.md#v232-beta-的時間軸與預覽索引)

## v2.3.1-beta 靜態檢查

基準為 `v2.3.0-beta`（`9938140`）。本版只做靜態檢查，未執行編譯、建置、建置配置、應用程式、單元／整合／GUI 測試、效能基準或其他動態分析。

- Serena MCP 啟用 SubtitleStudio 專案，利用符號搜尋與引用檢視主要模組。部分 C++ 引用查詢未回傳呼叫端，另以 `rg` 核對直接呼叫、Qt 訊號接線及測試原始碼。
- 核對拖曳與播放的毫秒邊界、預覽影格世代、字幕 ID 與復原資料、SSP Schema 驗證、SRT 錯誤優先順序及輸出各階段的取消與提交順序。
- 以既有 Qt Creator 編譯資料庫供 clangd 做語意檢查。主程式進入點、字幕模型、專案存取、渲染器、時間軸及影片輸出無錯誤或警告。影片預覽有一項 `<limits>` 未使用提示，程式確有以 `std::numeric_limits` 防止微秒運算溢位，因此保留標頭。主視窗及字幕編輯器缺少 `uic` 標頭，已人工檢視變更區域及引用，完整語意診斷仍受限。
- 檢查 Git 差異、`git diff --check`、版本欄位及 Qt Designer XML。表單僅更新視窗標題版本字串。
- 靜態檢閱 `project_tests.cpp`、`week1_tests.cpp`、`week2_tests.cpp`、`week3_tests.cpp`、`track_tests.cpp`、`undo_tests.cpp` 及 `export_tests.cpp` 的相關案例。執行時行為、真實 FFmpeg 輸出與效能幅度均待實測。

# v1.5.3-beta 靜態檢查紀錄

基準 v1.5.2-beta（4e3c040）。本版未編譯、建置、連結、執行 CMake configure、qmake、CTest、單元／GUI／效能測試或啟動應用程式，未安裝依賴。

## 修復與靜態檢查

- 獨立量測文字寬度、換行高度及內距，量測與自訂 paintEvent 共用 flags 及內框尺寸；Fit 寬度 90% 上限向下取整，字型下限 10 logical pixels。
- 最小字型逐段選取可容納字幕，再嘗試放大所選字幕；尺寸攜帶穩定 ID，略過上方超長字幕不會套錯下方文字或配色。共用一般／全螢幕路徑，保留重用、隱藏及釋放流程。
- 剪下共用 QAction 的選單、右鍵與快捷鍵狀態受 videoReady 限制；函式入口亦防護。既有剪貼簿 payload 回讀驗證通過才刪除；文字編輯器 ShortcutOverride 保留。
- 靜態追蹤 previewDirty／活動字幕集合，普通播放位置更新不重算相同字幕。未修改時間軸 50 ms 定位與尾端定位、拖曳、裁邊、跨軌、吸附、縮放、Auto Follow、批次剪貼、分割、Undo 更新及持久化程式。
- 檢閱標頭、區域型別、索引、空指標、QObject 所有權及全螢幕還原。CMake／qmake 僅更新版本，UI XML 結構與來源清單靜態核對。Git diff --check 與版本一致性另以命令確認。

## 回歸原始碼（未執行）

- track_tests.cpp：不同長度／混合語言多行、個別寬度及水平置中、90% 上限、一般／縮放／全螢幕 Fit 邊界，上方過長仍顯示下方字幕，保留重用與釋放案例。
- player_tests.cpp：離線複製與剪下入口拒絕，穩定 ID／配置器／歷史／Dirty 不變，文字輸入原生 Ctrl+X，有效影片恢復剪下及剪下 Undo/Redo。

## 限制與待實測

- 所有新增及既有測試均未執行；Qt 6.5+ 編譯、moc/uic、連結與影音後端相容性待驗證，沒有測試通過宣稱。
- 待實測：不同 DPI／字型、超長無空白文字、混合語言繪製、極窄 Fit、全螢幕轉移、鍵盤焦點、系統剪貼簿寫入失敗與媒體狀態切換。
- 最小字型仍無法完整容納會略過並提示；密集字幕效能待測。
- 未解決且留待未來版本：影片搬移後自動搜尋及立即重新連結；不同路徑重新連結時播放位置保留。本版未改影片路徑儲存、復原、輸出或剪輯。
- 使用者原有 tests/sample.srt 修改保留且不提交；歷史文件、專題 PDF 與素材保留。

# v1.5.2-beta 靜態檢查紀錄

基準為 `v1.5.1-beta`（`fbe8088`）。本版只做靜態檢查。編譯、連結、建置設定、測試執行與應用程式啟動均未進行。

## 已完成的靜態檢查

- 檢視修改範圍及直接呼叫鏈的型別、標頭、宣告、定義、Qt 訊號與 callback 捕獲，以及計時器、延後事件和 QObject 所有權。
- 追蹤播放位置、拖曳取消、媒體狀態與功能入口。檢視 Fit 座標、字型量測、空間分配、重用與全螢幕的父物件轉移。
- 追蹤字幕資料、穩定 ID、選取、查找索引與 Dirty Flag，檢視批次貼上的軌道索引、時間界限與配置順序。核對 schema 1、遺失影片、SRT 匯入及匯出仍沿用既有持久化路徑。
- 核對 CMake、qmake、UI XML、測試目標與版本資訊，並檢查 Git 差異及變更檔案清單。

## 發現並修復的問題

- 拖曳停住時，節流期內最後一筆定位可能留到放開才送出。現以單次計時器補送，取消時清除，放開時核對最終目標。
- 預覽預留行高和實際換行高度不一致，可能切掉文字或擠出 Fit 區域。現量測完整字幕並依優先順序分配，空間不足時顯示提示。
- 貼上原本允許無影片時通過，媒體狀態改變後部分操作未同步。現統一入口驗證與動作狀態，維持 SRT 操作和既有字幕編輯。
- 單筆編輯的 Undo/Redo 原本重建整張表格。現更新原列並保留選取，純文字編輯沿用時間索引。

## 新增或修改的測試原始碼

- `player_tests.cpp` 與 `track_tests.cpp` 補上拖曳尾端定位、放開去重及取消清理。播放器案例也檢查無影片時新增與貼上受限，以及目的軌道或時間不足時整批拒絕且保留 ID 和歷史。
- `track_tests.cpp` 與 `week4_tests.cpp` 檢查多行字幕、Fit 邊界、軌道順序、空間不足提示、全螢幕、視窗縮放及工具窗重用與釋放。
- `undo_tests.cpp` 檢查單筆更新、Undo/Redo、既有表格項目及選取同步。無影片的歷史測試使用允許離線的 SRT 匯入。

## 剩餘風險與待驗收

- Qt 6.5+ 的 CMake、qmake、moc、uic、編譯及連結待驗證。上述回歸測試與既有測試均待執行。
- 實際驗收影音後端定位、同路徑重載、缺檔重連、剪貼簿、鍵盤焦點與各媒體狀態的即時控制更新。
- 實際驗收原生工具窗最小尺寸、跨螢幕 DPI、極窄 Fit 矩形、混合語言換行及全螢幕轉移。整段字幕若在最低字級仍放不下，預覽會省略該段並提示。
- 密集重疊仍需處理所有活動字幕。效能與原生視窗呈現均待實測。

## v1.5.1-beta 靜態檢查紀錄

基準為 v1.5.0-beta，工作起點為清理後的 main（0a30596）。本版未執行 CMake configure、build、qmake、編譯、連結、CTest、單元、GUI 或效能測試，亦未啟動應用程式。[上一版紀錄](../archive/TEST_REPORT-v1.5.0-beta.md)僅供歷史查閱。

### 已完成的靜態檢查

- 對照 Qt 6.5+、C++17 的兩份來源清單、UI 元件、標頭、宣告與定義，檢視訊號參數、Lambda 捕獲、QObject 父子關係及延後釋放流程。
- 追蹤半開時間區間查找、拖曳預覽、白字與軌道色框、Fit 定位，以及同一播放器在 Esc、還原、系統關閉和主視窗銷毀時的處理。
- 追蹤右鍵、快捷鍵、多選、雙擊、分割、跨軌裁邊、吸附、邊緣捲動、取消、播放線及 Auto Follow。一般滾輪範圍 1～1000 ms/px，預設 50，保留長時間軸安全下限與舊倍率。
- 檢視 schema 1 暫存解碼、舊重名軌道的 ID 對應、新名稱檢查、失聯影片、SRT 合併／替換／排序匯出、QSaveFile 提交、整批平移、歷史命令與 clean 狀態。

### 已確認及修復的問題

- 預覽高度不足時原本會把多個視窗壓到同一底線。現在依序預留行高，隱藏放不下的字幕。閒置視窗最多保留八個，活動列與資料不變時略過預覽重排。
- 無影片仍可進入全螢幕，重複安裝事件過濾器也會多次處理版面事件。改用單一應用程式過濾器並檢查媒體狀態。
- 貼上曾將超出範圍的字幕合併到末軌。現先檢查完整跨度與最晚結束時間，失敗時不配置 ID、不建立命令。剪下核對寫入內容後才刪除，文字編輯期間保護 F1、F2。
- 修正超長時間軸矩形過早截斷、播放線放開時重複跳轉、跨文件沿用相同 ID 的選取，以及同一路徑無法強制重新讀取影片。

### 尚未確認的潛在風險

原生工具窗的最小尺寸、不同 DPI 下的換行、極長文字裁切、平台剪貼簿格式與影音後端非同步事件仍可能影響結果。密集重疊時仍需處理所有活動字幕，未量測效能。

### 尚待實際編譯及人工驗收

1. 用 Qt 6.5 與較新版本分別驗證 CMake、qmake、moc、uic、編譯及連結，再執行既有測試。
2. 以小視窗、多螢幕及長多行字幕檢查邊界與軌序。播放及暫停時逐一驗收全螢幕出口、主視窗關閉、Fit、位置與音量。
3. 檢查輸入焦點、Ctrl 多選、右鍵編輯、跨軌貼上失敗、拖曳取消、縮放錨點及控制項同步。核對 Undo/Redo、選取與修改標記。
4. 驗收舊專案、缺檔重連、同路徑重載、超界字幕、錯誤檔案、取消與寫入失敗，核對 SRT 交換及原資料完整性。

## v2.0.0-beta 靜態檢查紀錄

本版僅檢閱原始碼，未執行編譯、建置、連結、CMake configure、qmake、CTest、
FFmpeg 或應用程式。歷史測試結果不代表本版執行結果。

已檢閱：標頭與定義、Qt typed signal/slot、QObject 所有權、QProcess 非同步狀態、
失敗啟動／異常結束、取消、關閉攔截、編碼器／濾鏡檢查、獨立 argv、進度界限、
來源保護、既有目標確認、暫存字幕／影片、QSaveFile 原子提交及清理。
CMake/qmake 新增模組清單，所有連結 MainWindow 的測試目標同步加入模組。

新增 tests/export_tests.cpp（未執行）：特殊路徑 argv、路徑辨識、ASS 控制字元與換行、
多軌事件、時間裁切、原資料不變、進度值、錯誤狀態與來源檔保護。
尚待補足並實測：啟動後取消、程序崩潰、空間不足、暫存清理與既有目標競態、
無影片 QAction、GUI 互動、無音訊、中文路徑、真實長影片及解碼完整性。
MP4 驗證目前僅檢查檔頭及最小大小，並非完整解碼驗證。
ASS 精度與字型差異、短區間及空間不足限制見使用指南。

靜態差異檢查：git diff --check 通過（僅 Git 行尾轉換提示）；已核對
版本常數、CMake、qmake、UI 標題及新來源清單。使用者既有 sample.srt 修改不納入本版。
新增靜態測試案例：player_tests 的無影片輸出動作與直接呼叫防護；export_tests
以受控內部狀態覆蓋失敗／取消後暫存清理，不啟動外部程序。實際程序生命週期仍待實測。

## v2.0.1-beta 靜態審查與驗收範圍

本版只進行原始碼與設定檔靜態檢查。未執行編譯、建置、連結、CMake configure、
qmake、CTest、GUI、自動化測試、FFmpeg、ffprobe 或 benchmark；以下不是執行測試通過報告。

| 要求 | 原始碼與靜態審查證據 |
| --- | --- |
| MP4 路徑安全 | normalizedTarget、targetError、sameFile：副檔名、相對路徑、canonical parent、符號連結、Windows 檔案 ID／POSIX inode、來源與受保護專案／SRT |
| 覆寫與提交 | 既有檔確認；targetUnchanged 比對父目錄、存在狀態、大小與修改時間；新目標 no-replace 發布，既有檔 QSaveFile 禁止 direct fallback |
| 背景字幕 | QThread 捕獲不可變設定／字幕／軌道，atomic 取消；worker 不存取 QWidget，結束後才移除暫存目錄 |
| 效能 | Sweep Line 排序事件並更新 active set，僅遍歷同時顯示字幕；相鄰相同位置合併，無每事件全量掃描 |
| 排序與文字 | subtitlePriorityBefore 共用預覽排序；QTextLayout 換行；保守邊界；危險 ASS 字元明確拒絕而非替換／略過 |
| 媒體資訊 | ffprobe JSON 排除 attached_pic；有效影音流、時長、SAR、直角旋轉；音訊預設第一有效流，可選來源音訊序號 |
| 相容性 | H.264/AAC、yuv420p、奇數解析度補邊、DAR、旋轉清理；無 shortest、裁切或時間拉伸選項 |
| 驗證 | 輸出 ffprobe 容器、封包、尺寸、時長、編碼與像素格式／DAR檢查，再進行 error-fatal 解碼；實際驗證程序本次未執行 |
| 生命週期 | 明確 Stage；busy 防重入；complete 防重複訊號；啟動失敗、異常退出、逾時、取消、copy timer 與 worker 析構路徑 |
| 操作 | statusChanged 分階段，progress 單調 0–100；關閉先取消；完成提供開啟影片與所在資料夾 |
| 標頭與建置 | 13 → 10 個自訂 .h，無殘留 .hpp include；抽出 projectfile.cpp／subtitlelookup.cpp；CMake/qmake 及測試來源同步，Qt 模組不變 |
| 相容性與保留 | SSP schema 1／SRT 編解碼內容保留；輸出不寫入 model、Undo/Redo 或 Dirty Flag；歷史文件、PDF、素材保留 |

新增／更新但未執行的測試原始碼：export_tests 覆蓋特殊 argv、路徑別名、MP4 名稱、
受保護路徑、ASS 控制字元／換行／裁切、共用排序、空間不足、atomic 取消、進度不倒退、
探測 JSON（封面、旋轉、奇數尺寸、多音訊）、重複完成、失敗／取消清理、新目標提交、
既有目標取消與中途目標變更保護；player_tests 保留無影片動作與直接呼叫防護。
其他回歸來源僅更新標頭引用及連結清單，未執行。

靜態結果：本地自訂 include 路徑核對無遺失；標頭清單為 10 個 .h、0 個 .hpp；
宣告／定義與 typed connect、MOC/UIC 來源、Qt 6.5 / C++17 設定已核對。
git diff --check 在各修改階段通過；發佈前另檢查 staged diff。

剩餘限制及待實測：Qt/libass 字型替代、Unicode／雙向文字與行距可能不同；ASS 10ms 精度；
目前拒絕大括號、特定反斜線序列與控制字元，沒有完整樣式編輯器；非直角旋轉不支援。
HDR 色彩、異常時間戳、可變幀率、Qt/ffprobe 音訊順序、無音訊／多音訊、長片取消、
程序異常、磁碟滿、權限及網路檔案系統、實際解碼驗證與所有 GUI 回歸都尚待執行。
檔案檢查可偵測一般輸出衝突，並非對惡意並行替換整個可寫目錄的完整防護；
既有目標替換需要額外暫存影片空間。全片解碼驗證會增加輸出時間，進度可能停留 96%。
這些限制不以未執行的測試或基本檔頭檢查宣稱已驗證。

## v2.0.2-beta 靜態檢查報告

本版僅審閱原始碼與建置設定；未編譯、建置、configure、qmake、CTest、執行任何測試、
GUI、FFmpeg、ffprobe 或 benchmark。以下是靜態證據，不能視為動態測試通過。

| 問題／要求 | 修改與審查結果 |
| --- | --- |
| 重構後間接依賴 | project_tests 直接引入 QDir／QFile／QJsonDocument／QJsonObject／QJsonArray，undo_tests 加 JSON、export_tests 加 QDir；其他使用處同步補直接依賴 |
| 標頭獨立引入 | subtitlemodel include 去重並置頂；geometry、QByteArray 等值型別直接 include；仍為 10 個 .h，無 .hpp、無失效本地 include 路徑 |
| 宣告／定義與建置 | 逐一核對新增 inspect／resolveProbe／timingError／inactivityTimeout／fileIdentity 與 signal；來源／Qt 模組未新增，所有測試目標保持啟用，CMake／qmake 清單不變更功能依賴 |
| 提交前取消重入 | commitStarted 防重入；通知進度後重新確認 active、jobSerial、cancelled、published 與 targetUnchanged；複製後提交前再確認 |
| 提交後取消 | 原子操作成功即鎖定 published，再發 100%／finished；晚到取消不回報為取消成功 |
| callback／清理 | worker、copy callback 帶序號；launch／prepare 檢查取消；process 與 worker 結束後清理暫存，copy timer 停止、檔案關閉，再完成；析構取消並回收程序／執行緒 |
| 音訊來源一致 | 設定視窗非同步 ffprobe inspect，使用絕對 stream index、語言、標題、自動第一有效音訊及靜音；已移除 Qt audioTracks／audioOrdinal 映射 |
| 時間基準 | copyts／start_at_zero 共用容器起點；fps_mode passthrough；不使用 shortest、裁切、拉伸。來源有資料時比對影音起點、音訊時長與相對偏移；影片流時長與容器時長分開識別，避免以較長音訊誤判影像 |
| 驗證與 I/O | 移除 count_packets 重複全片讀取；metadata 檢查後保留一次完整 error-fatal 解碼，空輸出串流視為失敗 |
| 逾時及進度 | metadata 30 秒界限；編碼／解碼 120–900 秒無時間戳進展偵測，依大小／時長調整，時間前進才重置。里程碑加階段提示，編碼 10–75、解碼 80–97、提交 98、成功才 100 |
| 目標身分及空間 | 比對父目錄／目標原生 file ID、大小、時間與安全規則。新目標 no-replace；本機 NTFS／ReFS 及 POSIX 已存在目標可原子替換避免全份複製；其他 Windows 檔案系統維持 QSaveFile，禁止 direct-write fallback |
| 字幕限制 | 保留可安全呈現的 Unicode、一般反斜線及換行；不採用未證明可靠的 ASS 跳脫法。既有大括號、反斜線 N/n/h、換行邊界反斜線與控制字元錯誤保留。排序、事件邊界、10ms 精度與溢出處理已複查 |
| 文件與版本 | 現行版本 2.0.2-beta；歷史 v2.0.1 checkpoint 標示歷史並補實際發布 commit，不改寫當時測試結果；SSP schema 1／SRT 及 GUI 基本配置保留 |

新增／更新但未執行：直接 include 修復；commit 進度 98 取消／重入與 100 後取消案例；
同大小、同修改時間但不同 file ID 的替換偵測；原子替換或安全複製兩條提交路徑；
非零起點、音訊延遲與時長不符、VFR／copyts 參數與 inactivity 界限。
原有 GUI、Undo/Redo、專案與字幕測試來源仍保留且未執行。

已完成的機械靜態檢查：自訂 include 路徑掃描無遺失；標頭仍為 10；無殘留 audioOrdinal
或 Qt audioTracks 選單來源；git diff --check 通過，發佈前另核對 staged diff 與版本。

已知限制／待實測：metadata 缺少起點或流時長時無法證明相應時間關係；250ms 起點／偏移容差
及長時長小比例容差僅為工程檢查，解碼成功不代表完整感知同步。極慢／極低幀率來源仍可能
觸發 inactivity；不同 FFmpeg 版本須支援所用 fps_mode／abort_on 選項，否則明確失敗。
ASS 特殊文字、Qt/libass 換行／量測／字型及 HDR 顯示限制仍存在。特殊／網路檔案系統原子性、
目標並行修改、檔案鎖定、磁碟滿、所有階段取消／關閉、音訊不同長短／延遲／非零起點、
VFR、音軌選單與實際影音輸出均尚待實測。請使用可信任目錄；file ID／metadata 檢查
不是對惡意並行替換整個可寫目錄樹的完整防護。QSaveFile 後備仍需額外影片空間。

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

未執行編譯、建置、CMake configure、qmake、CTest、測試程式、GUI、FFmpeg、ffprobe、輸出或效能量測。Windows 混合 DPI、多螢幕、最小化還原、原生對話框層級、硬體解碼影格映射與色彩、非零起點的 Qt 後端行為、VFR、AAC 時間偏移及原子提交仍需實機驗收。缺少可靠影片流時長時無法以中繼資料證明時間完整性，輸出以編碼結果及完整解碼影格數驗證。來源身分檢查在階段點取樣，同時修改來源或目標的操作仍需避免。

## v2.0.4-beta 靜態檢查報告

| 範圍 | 靜態審查及新增／更新的回歸測試原始碼 |
| --- | --- |
| 共用排版 | 檢查參考字級、字重、描邊、行距、軌道間距、Unicode、多行文字和安全邊界。三條重疊字幕依軌道及同軌優先序排列 |
| 空間與模式 | 720p、1080p、1440p、4K、直向、4:3、21:9、非方形像素、旋轉 viewport、DPI 與編輯外框切換；同一排版可渲染至預覽及輸出像素大小 |
| 字幕時間 | 檢查半開毫秒區間、1 ms 事件、變更時點、空白影像重用、尾端清除，以及播放指標與已呈現影格各自的增量游標 |
| 圖層輸出 | 比對共用 Qt 光柵與 PNG 解碼資料，檢查透明／半透明像素、FFmpeg 非預乘 Alpha 與 VFR 參數 |
| 資源與提交 | 背景取消、清理、字幕事件／影像／暫存容量限制。保留來源身分、原子替換及 QSaveFile 的既有驗證原始碼 |
| 版本與建置 | 靜態比對 Qt 6.5+ API、C++17 標頭、Designer XML、CMake／qmake 來源清單及版本欄位 |

本版未執行建置、測試、GUI、FFmpeg、ffprobe、實際輸出或效能量測。實機驗收須覆蓋 Windows 混合 DPI、不同 Qt 後端、非方形像素與旋轉、同一來源比較預覽／輸出、1 ms 邊界與 VFR、音訊早於影片、長片取消、色彩差異及輸出完整解碼。相同 Qt 排版與繪製路徑只證明架構對齊，像素差異與感知同步需實際核對。

## v2.0.5-beta 靜態檢查報告

| 範圍 | 檢查與測試原始碼 |
| --- | --- |
| 媒體初始化 | 審閱背景探測、來源版本、已切換影片、影片流比對、預覽回退及輸出前再次驗證 |
| 樣式 | 增補完整欄位往返、舊檔預設、非法顏色與數值、原子拒絕、復原／重做與專案重開案例 |
| 合成 | 增補相同字幕重用、毫秒區間合併、磁碟配額及記憶體上限的案例，保留 Alpha、時間戳及安全提交測試 |
| 建置 | 核對 Designer 版本、CMake／qmake 標頭與 Qt 模組依賴，檢查 Git 差異 |

未執行編譯、單元測試、GUI 測試或實際輸出，也未啟動 FFmpeg、ffprobe 或測試程式。待人工驗收跨來源快速切換、FFmpeg 缺失、不同後端的旋轉／鏡像與 DAR、VFR 及非零起點、高 DPI 與全螢幕、磁碟空間不足、取消和輸出影音同步。
## v2.1.0-beta 靜態檢查

- 檢視模型與專案往返路徑、舊 Schema 遷移、樣式欄位型別與範圍、鎖定修改入口、選取 ID、暫存與正式命令的界線，以及雙向座標轉換。
- 檢視預覽及輸出共用排版、PNG 快取等值比對、資源與來源安全、探測生命週期，以及 CMake／qmake 的來源與 Qt 模組設定。
- 更新 Schema 1／2、覆寫、定位、穩定選取與影片流拒絕的回歸測試原始碼。實機驗收清單見下方開發日誌。

本版未執行編譯、CMake configure/build、qmake、CTest、單元測試、GUI、FFmpeg、ffprobe 或實際影片輸出。以下歷史測試紀錄僅適用於各自版本。

[v2.1.0-beta 開發日誌](V2_1_0_DEVELOPMENT.md)

## v2.2.0-beta 實機建置、測試與 GUI／FFmpeg 驗收

| 範圍 | 實際執行與結果 |
| --- | --- |
| 建置系統 | Windows 11 + Qt 6.11.2（MinGW 13.1）／CMake + Ninja 編譯 0 錯誤；`qmake ../SubtitleStudio.pro` 退出碼 0 |
| 自動化單元測試 | CTest **10/10 通過**（`week1_tests`、`week2_tests`、`week3_tests`、`week4_tests`、`gui_layout_tests`、`player_tests`、`track_tests`、`project_tests`、`undo_tests`、`export_tests`） |
| 實機 GUI 與 DPI | Windows 原生 QPA 啟動驗證 100% 與 150% DPI：黑灰無縫 FILL 版面、傳統選單列、5 個 `.ui` 對話框、滑出式符號快捷樣式列（含復原／重做）、時間排序與 `編號\|軌道\|開始時間\|結束時間\|字幕內容` 欄序、軌道色拖曳框＋桃亮紅 `#FF3B6B` 吸附線、Esc 取消、鎖定保護、全螢幕 HUD |
| 真實 FFmpeg MP4 輸出 | 實機執行 FFmpeg 8.1／ffprobe 輸出 MP4 並抽幀比對純輸出預覽（`t=2.6s`）；實測 90° 旋轉 MP4、奇數像素 `321×241`＋SAR 4:3＋非零 PTS 3.5s MP4、多影片流保守拒絕，以及 Schema 1 → Schema 2 遷移 |

剩餘未於實體環境測得之邊界項目（VFR 可變幀率影片、鏡像矩陣影片、BT.601／BT.709／HDR 色彩目視比對、實體低磁碟空間磁區與無 Qt 電腦 `windeployqt` 部署）已明確記錄於下方完整報告。

[v2.2.0-beta GUI 與實機驗收報告](V2_2_0_GUI_VERIFICATION.md)

## v2.3.0-beta 模組整併與回歸驗證

| 範圍 | 實際執行與結果 |
| --- | --- |
| 模組整併 | 正式原始碼由 32 個 `.h/.cpp` 整併為 19 個（移除 13 個微型檔，保留全部 6 個 `.ui` 檔與 10 組測試）；清除 `SubtitleStudio/` 內舊版 in-source `qmake` 編譯殘留物 |
| 建置系統 | Windows 11 + Qt 6.11.2（MinGW 13.1）／CMake + Ninja 編譯 0 錯誤；獨立建置目錄 `qmake` 驗證退出碼 `0` |
| 自動化單元測試 | CTest **10/10 通過**（`week1_tests`、`week2_tests`、`week3_tests`、`week4_tests`、`gui_layout_tests`、`player_tests`、`track_tests`、`project_tests`、`undo_tests`、`export_tests`） |

本版未變更 GUI 視覺設計、互動邏輯、渲染路徑與 SSP Schema 2 格式；100%／150% DPI GUI 與真實 FFmpeg MP4 輸出實機驗收沿用 v2.2.0-beta 紀錄，其餘特殊媒體邊界項同上。
