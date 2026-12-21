# Subtitle Studio — Week 2

沿用 Week 1 的 MainWindow、SubtitleItem、SrtFileHandler、Designer 介面及 SRT 讀寫，不含 Week 3 時間軸、F1/F2 或整批平移。

## 功能與操作

- 「開啟影片」載入本機影片；「匯入 SRT」可獨立載入字幕，兩者可同時使用。
- 播放／暫停、停止、音量（0–100）、進度滑桿及目前／總時間。停止回到零；影片能否跳轉由播放器的 seekable 狀態決定。
- positionChanged 即時更新字幕文字、背景高亮與必要的表格捲動；不重建表格、不改變使用者選取。
- 單擊資料列於系統雙擊等待時間後跳到開始；雙擊取消待執行跳轉，保留原有編輯。原有修改多行字幕、增刪、儲存／另存功能保留。
- 預覽使用獨立 QLabel，白字、透明背景、藍色 1px 邊框，疊加在影片畫面上，於底部置中。依內容調整，長文字於預覽寬度 90% 內換行，不撐滿影片寬度；空白區間隱藏。

## 同步方式

SubtitleLookup 於匯入、新增、刪除或修改後，依起訖事件建立有序、不重疊區段，O(n log n) 建立、O(n) 空間。連續播放優先檢查目前及相鄰區段，跳轉採 O(log n) 二分搜尋。時間採 [開始, 結束)，重疊字幕顯示最晚開始者，同起點以原表格較後列優先；短字幕結束後可恢復仍有效的長字幕。不改變 SRT 原列順序。

## 建置

實測環境：Windows、Qt 6.11.2、MinGW 13.1、C++17。Qt 6 使用 setSource 與 QAudioOutput；Qt 5 分支使用 setMedia 與播放器音量 API，但本機未驗證 Qt 5。
CMake 與 qmake 均加入 widgets、multimedia、multimediawidgets。

PowerShell（在專案外層目錄執行）：

```powershell
$env:PATH = "C:\Qt\6.11.2\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;" + $env:PATH
& C:/Qt/Tools/CMake_64/bin/cmake.exe -S SubtitleStudio -B SubtitleStudio/build-week2 -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.11.2/mingw_64
& C:/Qt/Tools/CMake_64/bin/cmake.exe --build SubtitleStudio/build-week2
& C:/Qt/Tools/CMake_64/bin/ctest.exe --test-dir SubtitleStudio/build-week2 --output-on-failure
& ./SubtitleStudio/build-week2/SubtitleStudio.exe
```

## 修改檔案

- mainwindow.h / mainwindow.cpp：播放器、控制項、同步、高亮與單／雙擊協調。
- subtitlelookup.hpp：字幕時間區段索引。
- CMakeLists.txt / SubtitleStudio.pro：Multimedia 建置依賴、測試目標。
- tests/week2_tests.cpp：同步與實際影片解碼整合測試。
- tests/week2_fixture.mp4：FFmpeg 產生的 8 秒測試色條及正弦音（MPEG-4 / AAC）。
- README_Week2.md：操作、建置、驗證及限制。

## 實測結果與限制

CMake 配置、程式及測試編譯成功。CTest 的 week1_tests、week2_tests 均通過。
Week 1 回歸涵蓋 UTF-8 多行 SRT、LF/CRLF、毫秒、格式拒絕、GUI 增刪編輯。
Week 2 以 offscreen 視窗實際載入測試影片、播放並收到有效解碼影格，檢查字幕邊界、重疊恢復、空白清除、前後定位、修改後索引、暫停跳轉、滑桿跳轉、音量屬性、單擊跳轉、雙擊取消與停止。

未人工驗證實際喇叭聲音、桌面顯示效果、滑鼠拖曳手感及所有影音格式；音量測試僅確認 QAudioOutput 屬性。影音支援取決於 Qt 後端與編解碼器，不保證所有副檔名皆可播放。Qt 5 與 qmake 未實際編譯。CMake 提示缺少 Vulkan headers，但本機建置與解碼測試成功。

## 本次回報：待修正問題

狀態：已記錄，尚未修正與驗證。以下為使用者實際操作後回報，先前自動化測試通過不代表這些介面問題已排除。

1. **開啟影片時大小未適配**：影片應依預覽區可用空間適配顯示，維持原始比例；需確認載入影片與調整視窗大小後的效果。
2. **字幕預覽位置與藍色外框**：字幕應顯示在影片畫面上方（疊於影片畫面），並用藍色框圍住字幕文字。現行放在影片下方的方式需調整；外框仍應依文字長度與行數調整，避免延伸至整個影片寬度。此項為最新需求，優先於上方現況描述。
3. **修改字幕時的游標修正**：需修正字幕編輯時的游標行為，確認輸入期間與修改完成後的游標／焦點位置，以及播放同步或表格更新是否造成干擾。具體異常操作步驟與預期游標位置尚待確認。

## 本次修正紀錄

保留上次 Week 2 新增的播放器、即時字幕同步、有序查找、表格高亮及點擊跳轉；本次依回報修正：

1. 影片大小適配：QVideoWidget 忽略來源解析度的 sizeHint，由版面分配大小，保持長寬比，避免開啟大影片撐大預覽。
2. 字幕位置：由影片下方獨立占位改為疊加於影片畫面上（底部置中）。獨立 QLabel 保留白字、透明背景、藍色細框，依文字量測尺寸，最大寬度 90%，視窗縮放時重新定位。
3. 編輯游標：字幕提交不再重建表格或強制重設目前格。播放高亮更新會觸發 Qt delegate 更新編輯器，因此編輯期間暫緩高亮與捲動，字幕預覽持續同步，關閉編輯器後恢復高亮。

修改檔：mainwindow.h、mainwindow.cpp、tests/week2_tests.cpp、README_Week2.md。
新增回歸檢查：影片縮放設定、字幕疊加範圍、視窗縮放重新定位、編輯後表格物件保留，以及播放時間更新時游標位置與焦點保留。
Qt 6.11.2 重新編譯成功，CTest 2/2 通過（含實際影片解碼）。以上 GUI 幾何與編輯檢查使用 offscreen，尚未人工目視驗證 Windows 原生影音表面的疊加效果及不同解析度影片。

## v0.2.1 — 原生影片字幕與對比修正

### 使用者人工實測紀錄（修正前）

- Week 1：匯入 tests/sample.srt 顯示兩筆，新增、編輯、刪除有效；結束早於開始會警告並還原；未儲存提示有效。未做寫檔與重讀驗證。
- Week 2：week2_fixture.mp4 播放、暫停、停止、拖曳有效；點第 2 列跳到 3.500 秒，資料列及空白區間高亮切換正常。
- 回報問題：第一列 1.000–3.250 秒有高亮卻無預覽字幕，sample.srt 搭配測試影片及 Em Beihold MP4 皆可重現；深色系編輯框與對話框對比不足；停止後點列時間改變但影片仍黑，暫停時跳列則正常。
- 該次人工測試未修改或儲存專案檔；聲音及其他影音格式未驗證。

### 修正內容

1. 保留 QMediaPlayer / QVideoWidget。字幕改為由主視窗擁有的透明工具窗 QLabel，避免一般 QWidget 被原生影音表面遮住；不接收輸入、不搶焦點、不設全域置頂。同步跟隨視窗移動、縮放，最小化或隱藏時一起隱藏。藍框由 QLabel 子類明確繪製，避免透明頂層標籤漏畫樣式表邊框。
2. 沿用既有淺色 GUI，明確設定輸入框、對話框及選取文字的前景／背景配對，避免與系統深色色盤混用。這是深色系統下的可讀性修正，尚未新增完整深色主題。
3. 停止後跳轉先切至暫停再定位，讓播放器解碼目標影格，避免只有時間更新。繼續播放仍由播放按鈕控制。

### 本次驗證

- Qt 6.11.2 / MinGW 13.1 重新編譯；CTest 的 Week 1 與 Week 2 測試 2/2 通過。
- 另以 Windows 原生平台執行 Week 2 測試通過（非 offscreen）：sample.srt 搭配 week2_fixture.mp4，在 1.500 秒截圖確認兩行白字及藍框顯示於影片上；格式警告、未儲存提示截圖確認文字清楚。
- 新增停止後點第一列的回歸檢查：播放器處於暫停、位置為 1.000 秒，且收到新的有效解碼影格，並非僅驗證時間屬性。
- 在模擬深色色盤下驗證編輯框與訊息對話框的前景／背景；驗證格式錯誤還原與取消未儲存提示，不寫入使用者檔案。
- 驗證字幕工具窗最小化、還原、隱藏跟隨，以及原有游標、同步、跳轉與 SRT 測試。

本次未重測 Em Beihold MP4、聲音、其他影音格式、Qt 5 或 qmake 建置；使用者手動寫檔／重讀仍未驗證，既有 SRT 自動化暫存檔往返測試有通過。截圖為本機測試產物，位於 build-week2/week2-native.png 及其 .warning.png / .unsaved.png，不作為所有顯示卡及後端的相容性保證。

本版修改：mainwindow.cpp、CMakeLists.txt、SubtitleStudio.pro、tests/week2_tests.cpp、README_Week2.md。版本號為 0.2.1。
