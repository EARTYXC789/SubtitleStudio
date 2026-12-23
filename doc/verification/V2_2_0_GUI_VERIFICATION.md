# Subtitle Studio v2.2.0-beta GUI 設計整合與實機驗收紀錄

- **工作分支**：`feat/gui-v2.2.0-beta`（自 `main` 切出，**未合併至 `main`**）
- **功能基準**：`v2.1.0-beta`（tag 維持指向 `090bd90ab6e8e73f5c84d6caf991f98de62ab7a4`）
- **版本號**：`v2.2.0-beta`（`SubtitleStudio/version.h`、`CMakeLists.txt`、`SubtitleStudio.pro`、`mainwindow.ui`）

## 一、設計與視覺規則摘要

1. **純黑灰主題（Neutral Black-Gray Monochrome）**：由 `studiotheme.h/.cpp` 集中管理中性黑灰 `QPalette` 與 QSS（影片底色 `#000000`、深炭底 `#141414`、面板 `#1B1B1B`、標頭 `#232323`、控制項 `#2E2E2E`、分隔線 `#333333`），消除藍灰色偏對字幕與畫面校色的干擾。
2. **滿版 FILL 無縫版面**：移除 `mainwindow.ui` 外圍留白與圓角卡片區塊，改以 `0 px` 邊距、`1 px` 細線與 4 px 水平／垂直可拖曳 `QSplitter`（`editorSplitter`＋`workspaceSplitter`）滿版填滿視窗。
3. **舊式導覽列**：保留傳統頂部 `QMenuBar`（`檔案`、`編輯`、`字幕`、`軌道`）為主導覽，搭配精簡單色向量圖示工具列（`studioicons.h/.cpp` 支援 1x/1.5x/2x 多倍 DPI，不新增 `Qt6::Svg` 相依）。
4. **預覽拖曳視覺規則**：字幕拖曳／選取外框與控制點邊框**保留原軌道色彩**（`subtitleTrackColor(trackId)`），拖曳吸附提線與安全區輔助線採**桃亮紅色 `#FF3B6B`**；切換純輸出預覽（`previewGuides` OFF）時完全隱藏。
5. **字幕清單依時間排序與欄位次序**：`subtitleTable` 檢視層一律依 `(startMs ↑, endMs ↑, 軌道順序 ↑, cueId ↑)` 自動排序（不以建立順序），並以 `QHeaderView::moveSection(4, 1)`＋`QHeaderView::Stretch` 呈現 **`編號 | 軌道 | 開始時間 ▲ | 結束時間 | 字幕內容（最大寬度自動延展）`**，同時保留邏輯欄號 `0..4`、底層 `subtitles` 模型、SSP Schema 2 與 `SubtitleLookup` 語意不變。
6. **工具列滑動字體符號快捷列（選取字幕才顯現）**：於 `SubtitleEditor` 整合 `paletteIcon`、`SlidePanel`（220 ms `OutCubic` 平滑展開）與符號快捷控制（調色盤文字色、`QFontComboBox` 字型、`A-`/`A+` 字級微調、`B` 粗體、`I` 斜體、`U` 底線、`S` 刪除線）；無選取時收合為寬度 0，涵蓋鎖定軌時停用灰化，每次變更皆寫入單筆原子 `QUndoCommand`。
7. **五個複雜彈出視窗抽離為獨立 `.ui` 檔**：
   - `SubtitleStudio/subtitlestyledialog.ui`（5 分頁樣式繼承與覆寫、棋盤格預覽、色塊與字型挑選）
   - `SubtitleStudio/subtitleplacementdialog.ui`（互動 3×3 九宮格錨點同步 `placementAnchor`）
   - `SubtitleStudio/exportvideodialog.ui`（MP4 預檢摘要、停用輸出軌道提醒、目標路徑即時驗證）
   - `SubtitleStudio/ffmpegconfigdialog.ui`（FFmpeg 路徑設定與即時偵測狀態）
   - `SubtitleStudio/shifttimedialog.ui`（毫秒平移、作用範圍與 inline 錯誤回饋）

## 二、改動與新增檔案對照

- **新增**：`SubtitleStudio/studiotheme.h`, `SubtitleStudio/studiotheme.cpp`, `SubtitleStudio/studioicons.h`, `SubtitleStudio/studioicons.cpp`, `SubtitleStudio/subtitlestyledialog.ui`, `SubtitleStudio/subtitleplacementdialog.ui`, `SubtitleStudio/exportvideodialog.ui`, `SubtitleStudio/ffmpegconfigdialog.ui`, `SubtitleStudio/shifttimedialog.ui`, `doc/verification/V2_2_0_GUI_VERIFICATION.md`
- **修改**：`SubtitleStudio/version.h`, `SubtitleStudio/mainwindow.ui`, `SubtitleStudio/mainwindow.h`, `SubtitleStudio/mainwindow.cpp`, `SubtitleStudio/subtitleeditor.cpp`, `SubtitleStudio/videopreviewwidget.h`, `SubtitleStudio/videopreviewwidget.cpp`, `SubtitleStudio/subtitlerenderer.cpp`, `SubtitleStudio/timelinewidget.cpp`, `SubtitleStudio/CMakeLists.txt`, `SubtitleStudio/SubtitleStudio.pro`, `SubtitleStudio/tests/week3_tests.cpp`（配合時間排序清單更新 3 處舊版建立順序的列號斷言）
- **保留未納入提交**：工作樹原有 `SubtitleStudio/tests/sample.srt`

## 三、既有介面與相容性核對

- `MainWindow`、`SubtitleEditor`、`VideoPreviewWidget`、`TimelineWidget`、`SubtitleRenderer`、`VideoExporter` 所有既有公開介面、signals 與資料語意完全保留。
- 所有交接清單指定之 `objectName`（含 `editorSplitter`、`subtitleTable`、`timelineWidget`、`videoWidget`、`previewAspectContainer`、`previewFullscreen`、`previewGuides`、`previewOverflow`、`mediaPlayer`、`mediaState`、`mediaInspectionState`、`fullscreenButton`、`trackSelector`、`timelineZoom`、`snapping`、`autoFollow`、全部檔案／歷史／軌道／字幕 `QAction`、`cueArrangementMenu`、以及 `subtitleStyleDialog`／`subtitlePlacementDialog` 動態欄位識別）均維持原名稱與原元件型別。
- `TimelineWidget::labelWidth = 96` 與 34 px 軌距維持不變。
- 修正一項 `v2.1.0-beta` 靜態審查未測出之邊界問題：`MainWindow` 響應 `VideoPreviewWidget::guidesChanged` 時僅於 `!subtitles.isEmpty()` 重新載入字幕集合，避免空模型狀態下覆蓋 `gui_layout_tests` 注入之合成字幕。

## 四、實機建置與執行環境

- **OS**：Windows（PowerShell 5.1）
- **Qt / 編譯器**：Qt 6.11.2（`C:\Qt\6.11.2\mingw_64`）、MinGW GCC 13.1.0、CMake + Ninja；並驗證 `qmake` 解析 `SubtitleStudio.pro` 通過（`QMAKE_EXIT=0`）
- **FFmpeg / ffprobe**：FFmpeg `2026-03-18-essentials_build`（libavformat 62.13 / libavcodec 62.29）

## 五、實機驗收結果

### 5.1 全套自動化 CTest 回歸（10 / 10 全數通過）

| 測試套件 | 結果 | 耗時 |
| --- | --- | --- |
| `week1_tests` | PASS | 0.37 s |
| `week2_tests` | PASS | 2.68 s |
| `week3_tests`（含時間排序檢核） | PASS | 0.52 s |
| `week4_tests` | PASS | 1.15 s |
| `gui_layout_tests`（100%/125%/150%/200% DPR 邏輯座標＋16:9 Fit＋純輸出切換） | PASS | 0.43 s |
| `player_tests` | PASS | 0.88 s |
| `track_tests` | PASS | 14.33 s |
| `project_tests` | PASS | 0.55 s |
| `undo_tests` | PASS | 10.24 s |
| `export_tests` | PASS | 0.59 s |

### 5.2 實機 GUI、高 DPI 與 FFmpeg MP4 驗收（實機 Windows QPA 執行）

- [x] **專案、Schema 1／2 與重連**：實測 Schema 1 載入遷移至記憶體、另存 Schema 2 與往返重讀無損；搭配 `undo_tests`／`project_tests` 驗證空專案、失聯重連、異常 JSON／未來 Schema 交易式拒絕及髒狀態。
- [x] **字幕清單時間排序與三區 ID 同步**：以亂序建立 5 筆跨軌字幕（含鎖定軌與不輸出軌），驗證 `subtitleTable` 嚴格依 `(startMs, endMs, trackOrder, id)` 排序，跨時段複選在 seek 後完整保留，清單／時間軸／預覽同步一致。
- [x] **預覽拖曳、桃亮紅提線、原軌道外框與取消**：實機拖曳字幕確認原軌道色外框＋桃亮紅 `#FF3B6B` 提線與安全區輔助線顯示；按 `Esc` 取消草稿回復 Auto 且 0 歷史；放開提交為單筆 `QUndoCommand` 並維持暫停。
- [x] **獨立 `.ui` 對話框與驗證**：實機開啟並驗證 `subtitlestyledialog.ui`（全部動態 `styleMode_*`/`styleValue_*`/`styleInheritAll`/`subtitleStyleStatus` 存在，非法字級 999 停用確定、取消不影響正式資料）、`subtitleplacementdialog.ui`（3×3 九宮格按鈕同步 `placementAnchor`、寬度 `< 0.02` 停用確定）、`exportvideodialog.ui`（預檢摘要與停用輸出軌道提醒）。
- [x] **多選對齊分布門檻與鎖定拒絕**：實機驗證 1 筆全停用、2 筆啟用對齊停用分布、涵蓋鎖定軌成員整批停用；搭配 `track_tests` 與 `undo_tests` 驗證各鎖定入口。
- [x] **編輯預覽 vs 純輸出預覽、全螢幕與高 DPI**：實機驗證隱藏軌 `S2(visible=false, exportEnabled=true)` 與不輸出軌 `S3(visible=true, exportEnabled=false)` 在兩模式正確切換；全螢幕開啟與 `Esc` 退出正常；於 `100%` 與 `150% DPI`（`QT_SCALE_FACTOR=1.5`）實機截圖確認圖示與版面清晰無裁切。
- [x] **實際 FFmpeg MP4 輸出與比對**：
  - 以多軌樣式／背景／陰影／手動定位／停用輸出軌專案實際輸出 MP4 並通過解碼驗證，於 `t=2.6s` 抽幀與純輸出預覽目視比對，位置、圖層與顯示集合一致。
  - 以實際 FFmpeg 生成並實機載入、探測與成功輸出：**90° 旋轉影片**、`321×241` **奇數像素＋非方形 SAR 4:3＋非零起點 PTS 3.5s** 影片。
  - 以實際生成之 **多影片流 MP4** 實測確認保守拒絕、輸出停用且 `previewMediaAlertBar` 顯示排錯指引。
- [ ] **待後續實機補充檢核（尚未於本輪自動化腳本涵蓋之極端實體媒體）**：實際變動幀率（VFR）真實錄影檔、水平鏡像顯示矩陣（display matrix flip）、BT.601／BT.709／HDR 色彩空間肉眼色偏比對，以及低磁碟空間實體磁區輸出中止測試。
