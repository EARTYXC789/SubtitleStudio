# Subtitle Studio — v3.0.1-beta

Subtitle Studio 是一款以 **Qt 6.5+／C++17** 開發的跨平台多軌字幕編輯器，採用純黑灰無縫 FILL 工作區與傳統選單列設計。支援離線語音辨識自動產生字幕（Whisper）、影片預覽視覺化拖曳定位、三層樣式繼承、滑出式快捷樣式列、多軌時間軸互動編修，以及透過 FFmpeg 將預覽一致的字幕直接合成輸出為 MP4 影片。

## 核心功能

- **離線語音辨識自動產生字幕（v3.0.0-beta）**：透過「字幕 → 自動產生字幕（語音辨識）…」，由本機 FFmpeg 抽取 16 kHz 單聲道音軌並呼叫 `whisper.cpp`（`whisper-cli` + `ggml-small.bin`）離線辨識（支援繁體中文、英文、日文與自動偵測），完成後自動建立「語音辨識」軌道並支援單次 `Ctrl+Z` 整批復原。

- **純黑灰無縫 FILL 工作區**：採中性黑灰主題與多 DPI 向量圖示，結合左側 16:9 影片預覽、右側時間排序字幕清單與下方多軌時間軸，並保留「檔案・編輯・字幕・軌道」傳統選單列與完整快捷鍵。
- **視覺化預覽編輯**：預覽、清單與時間軸以穩定 ID 同步選取；支援畫面上拖曳定位、四角等比調整字級、左右拉寬控制換行、方向鍵微調、畫面吸附（桃亮紅 `#FF3B6B` 導線）、對齊／等距分布與全螢幕預覽。
- **滑出式快捷樣式列與三層繼承**：選取字幕時於清單頂部自動展開符號式快捷列（文字色、字型、`A-`/`A+`、`B`/`I`/`U`/`S`）；完整樣式支援「專案 → 軌道 → 字幕」三層逐欄繼承與覆寫。
- **多軌時間軸與歷史管理**：支援多軌新增／重排／獨立控制（預覽可見、鎖定、影片輸出）、拖曳跨軌與裁邊、8 px 吸附、F1／F2 快速打軸、批次平移與最多 200 筆 `QUndoStack` 復原／重做。
- **SSP 專案與 SRT 交換**：`.ssp`（UTF-8 JSON，Schema 2，向下相容 Schema 1）以原子寫入保存完整軌道、樣式、定位與媒體相對路徑；另支援標準 UTF-8 `.srt` 匯入與匯出。
- **所見即所得 MP4 影片輸出**：預覽與匯出共用 `SubtitleRenderer`（1080p 參考座標＋透明 PNG 合成），透過 FFmpeg／ffprobe 輸出 H.264／AAC MP4；支援將 `ffmpeg`／`ffprobe` 直接放置於程式旁的 `ffmpeg/` 資料夾免設定使用。

## 快速開始

### 環境需求

- **開發建置**：Qt 6.5+（`Widgets`、`Multimedia`）、C++17 編譯器、CMake + Ninja（或 `qmake`）
- **外部工具（影片輸出與語音辨識）**：[FFmpeg 與 Whisper 安裝指南](doc/guide/EXTERNAL_TOOLS.md)（支援放置於執行檔旁的 `ffmpeg/`、`whisper/` 資料夾免設定使用，或透過系統 `PATH`／程式內手動指定）

### CMake 建置與執行（Windows PowerShell 範例）

請依本機 Qt 安裝路徑調整環境變數：

```powershell
$env:PATH = "C:\Qt\6.11.2\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;" + $env:PATH
& C:/Qt/Tools/CMake_64/bin/cmake.exe -S SubtitleStudio -B SubtitleStudio/build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_PREFIX_PATH=C:/Qt/6.11.2/mingw_64
& C:/Qt/Tools/CMake_64/bin/cmake.exe --build SubtitleStudio/build -j 4
& C:/Qt/Tools/CMake_64/bin/ctest.exe --test-dir SubtitleStudio/build --output-on-failure
& ./SubtitleStudio/build/SubtitleStudio.exe
```

詳細建置、操作流程與外部工具設定請見 [使用指南](doc/guide/README.md) 與 [外部工具安裝指南（FFmpeg 與 Whisper）](doc/guide/EXTERNAL_TOOLS.md)。

## 版本紀錄

下表依發布版本由新到舊排列，完整變更與早期里程碑請參閱 [CHANGELOG](doc/history/CHANGELOG.md)。

| 版本 | 主要變更 | 開發／驗證紀錄 |
| --- | --- | --- |
| [v3.0.1-beta](https://github.com/EARTYXC789/SubtitleStudio/releases/tag/v3.0.1-beta) | 語音辨識依標點斷句、拆分長句並分配時間，更新中英文字型預設，簡化樣式控制與修正選取狀態 | [版本日誌](doc/history/CHANGELOG.md#v301-beta) |
| [v3.0.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v3.0.0-beta) | 新增離線語音辨識自動產生字幕（`AutoSubtitleDialog` + `whisper.cpp` + FFmpeg 抽音，支援繁中／英／日／自動偵測與單次復原）、FFmpeg 隨附資料夾自動查找、整併外部工具安裝指南與完整文件優化 | [實機驗證紀錄](doc/verification/TEST_REPORT.md#v300-beta-自動產生字幕與實機回歸驗證) |
| [v2.3.3-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.3.3-beta) | 修復 5 項執行期錯誤、10,000 筆重疊拖曳預覽提速 29.2 倍、CMake 共用靜態庫優化、全專案易讀重構與繁體中文介面潤飾、CTest 10/10 與 FFmpeg 實機驗證 | [實機驗證紀錄](doc/verification/TEST_REPORT.md#v233-beta-錯誤修復效能優化與實機回歸驗證) |
| [v2.3.2-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.3.2-beta) | 時間軸吸附與命中索引、預覽順位查表、邊界防護、繁體中文註解與回歸案例 | [靜態檢查](doc/verification/TEST_REPORT.md#v232-beta-靜態檢查) |
| [v2.3.1-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.3.1-beta) | 可讀性改善、共用字幕邏輯、減少重複的資料處理 | [靜態檢查](doc/verification/TEST_REPORT.md#v231-beta-靜態檢查) |
| [v2.3.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.3.0-beta) | 正式原始碼高內聚整併（32 → 19 個 `.h/.cpp`，保留 6 個 `.ui`）、清理舊建置殘留、CMake／qmake／CTest 10/10 通過 | [測試紀錄](doc/verification/TEST_REPORT.md#v230-beta-模組整併與回歸驗證) |
| [v2.2.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.2.0-beta) | 黑灰無縫 FILL 主題、傳統選單列、5 個獨立 `.ui` 對話框、滑出符號快捷樣式列、清單時間排序與欄序重排、桃亮紅吸附導線、實機 CTest 10/10 與 FFmpeg MP4 驗收 | [v2.2.0](doc/verification/V2_2_0_GUI_VERIFICATION.md) |
| [v2.1.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.1.0-beta) | 視覺化與多選編輯、三層樣式繼承、正規化定位、SSP Schema 2、來源探測與輸出快取 | [v2.1.0](doc/verification/V2_1_0_DEVELOPMENT.md) |
| [v2.0.5-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.5-beta) | 背景探測媒體、於 SSP Schema 1 保存專案樣式、重用暫存字幕 PNG | [v2.0.5](doc/verification/V2_0_5_DEVELOPMENT.md) |
| [v2.0.4-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.4-beta) | 以共用 Qt 排版與透明影像合成字幕、採用 1080p 參考字級、切換編輯外框 | [v2.0.4](doc/verification/V2_0_4_DEVELOPMENT.md) |
| [v2.0.3-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.3-beta) | 重整影片字幕預覽、強化來源及影音時間檢查、驗證輸出影格數 | [v2.0.3](doc/verification/V2_0_3_DEVELOPMENT.md) |
| [v2.0.2-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.2-beta) | 修正匯出提交與取消競態，統一音訊串流索引，加強時間驗證 | [v2.0.2](doc/verification/V2_0_2_DEVELOPMENT.md) |
| [v2.0.1-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.1-beta) | 新增 ffprobe 探測與音訊選擇，檢查輸出路徑，驗證容器與解碼 | [v2.0.1](doc/verification/V2_0_1_DEVELOPMENT.md) |
| [v2.0.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.0-beta) | 新增非同步 MP4 H.264／AAC 輸出、進度與取消（當時採用 ASS 合成） | [v2.0.0](doc/history/CHANGELOG.md#v200-beta) |

## 文件導覽

- **使用與安裝**：[建置與使用指南](doc/guide/README.md) · [外部工具安裝：FFmpeg 與 Whisper](doc/guide/EXTERNAL_TOOLS.md)
- **技術與架構**：[開發者指南與架構](doc/technical/ARCHITECTURE.md) · [SSP 專案格式](doc/technical/PROJECT_FORMAT.md)
- **規格與設計**：[v2.1.0-beta 功能規格](doc/design/V2_1_0_FUNCTIONAL_SPEC.md) · [GUI 技術交接](doc/design/V2_1_0_GUI_HANDOFF.md)
- **測試與歷史**：[版本紀錄（CHANGELOG）](doc/history/CHANGELOG.md) · [驗證與測試紀錄](doc/verification/TEST_REPORT.md) · [清理紀錄](doc/history/CLEANUP.md)

## 專題與歸檔

- [專題企畫書](doc/project/12組專題企畫書.pdf) · [期末專題](doc/project/12組期末專題.pdf)
- [歷史 GUI 截圖](doc/images/gui-remake.png) · [歷史開發文件](doc/archive)
