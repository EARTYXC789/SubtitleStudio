# Subtitle Studio — v2.3.3-beta

Subtitle Studio 是使用 Qt 6.5+／C++17 的多軌字幕編輯器，採用黑灰無縫 FILL 工作區與傳統選單列。可在影片預覽中選取、拖曳定位、調整字級與換行範圍，也能從字幕清單滑出快捷樣式列，或透過清單與時間軸複選後批次修改樣式、調整位置、對齊與等距分布。

## 目前版本

- **實機除錯、熱路徑優化、易讀重構與人性化中文化（v2.3.3-beta）**：修復快捷字型選單、退出全螢幕版面順序、時間軸刻度間隙右鍵、清單跨鎖定軌右鍵與影片輸出同名資料夾判斷等 5 項錯誤；消除樣式覆寫與比對的 `QVariant` 裝箱及時間軸全量繪製掃描，10,000 筆重疊字幕拖曳預覽重繪由 `3,334 ms` 降至 `114 ms`（**29.2 倍加速**），CMake 共用靜態函式庫將建置步驟由 ~195 降至 59；全專案 19 個核心檔與 10 個測試檔統一易讀排版與繁體中文註解，並全面載入 Qt 繁體中文翻譯與潤飾介面／錯誤文案；通過 CMake／`qmake` 零警告建置、CTest **10/10** 與 FFmpeg 8.1 實機驗證。 [實機驗證紀錄](doc/verification/TEST_REPORT.md#v233-beta-錯誤修復效能優化與實機回歸驗證)
- **黑灰無縫 FILL 工作區與傳統選單列**：整合純中性黑灰主題（`studiotheme`）與多 DPI 向量圖示（`studioicons`），面板以 0px 邊距填滿視窗；保留「檔案・編輯・字幕・軌道」傳統選單列與全部既有快捷鍵。
- **獨立 `.ui` 對話框模組化**：將樣式設定、定位與文字區域、影片輸出、FFmpeg 設定、批次平移時間拆分為 5 個獨立 `.ui` 檔（支援 Qt Designer 編輯與 CMake／qmake 雙建置）。
- **預覽互動與視覺回饋**：影片預覽、字幕清單與時間軸以穩定 cue ID 共用選取；拖曳時選取外框保留原本軌道配色，畫面吸附導線與安全區輔助線採桃亮紅色（`#FF3B6B`）；支援控制點縮放、全螢幕、操作取消與復原／重做。
- **快捷樣式列與時間排序清單**：選取字幕時於清單頂部平滑滑出符號式快捷樣式列（調色盤、字型、`A-`/`A+`、`B`/`I`/`U`/`S`）；字幕清單於檢視層依時間排序（`startMs ↑, endMs ↑, trackOrder ↑, cueId ↑`），欄位視覺配置為 `編號 | 軌道 | 開始時間 ▲ | 結束時間 | 字幕內容（自動填滿）`。
- **三層樣式、SSP Schema 2 與共用輸出**：專案／軌道／字幕支援逐欄樣式繼承與覆寫；每軌獨立控制預覽可見、鎖定與影片輸出；SSP Schema 2 向下相容 Schema 1 自動遷移；預覽與 MP4 輸出共用 `SubtitleRenderer`，需安裝含 libx264／AAC／PNG／concat／overlay／format／pad／setdar 的 FFmpeg 與 ffprobe。
- **高內聚模組結構整併（v2.3.0-beta）**：將原本 32 個 `.h/.cpp` 檔精簡整併為 19 個高內聚核心模組檔（9 組 `.h/.cpp` + `main.cpp`，完整保留 6 個 `.ui` 檔與全部 10 組自動化測試），並清理舊版 in-source `qmake` 編譯殘留物。

歷史驗證紀錄涵蓋 v2.3.0-beta 的 CMake／qmake 建置與 CTest 10/10，以及 v2.2.0-beta 的 100%／150% DPI 與 FFmpeg 實機驗收。 [v2.3.0 測試紀錄](doc/verification/TEST_REPORT.md#v230-beta-模組整併與回歸驗證) · [v2.2.0 實機驗收報告](doc/verification/V2_2_0_GUI_VERIFICATION.md)

## 版本紀錄

下表依發布版本由新到舊排列。完整變更及早期版本請參閱 [CHANGELOG](doc/history/CHANGELOG.md)。

| 版本 | 主要變更 | 開發／驗收日誌 |
| --- | --- | --- |
| [v2.3.3-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.3.3-beta) | 修復 5 項執行期錯誤、10,000 筆重疊拖曳預覽提速 29.2 倍、CMake 共用靜態庫優化、全專案易讀排版與繁體中文註解重構、介面與系統對話框人性化中文化、CMake／qmake 零警告與 CTest 10/10＋FFmpeg 8.1 實機驗證 | [實機驗證紀錄](doc/verification/TEST_REPORT.md#v233-beta-錯誤修復效能優化與實機回歸驗證) |
| [v2.3.2-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.3.2-beta) | 時間軸吸附與命中索引、預覽順位查表、邊界防護、繁體中文註解與回歸案例 | [靜態檢查](doc/verification/TEST_REPORT.md#v232-beta-靜態檢查) |
| [v2.3.1-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.3.1-beta) | 可讀性改善、共用字幕邏輯、減少重複的資料處理 | [靜態檢查](doc/verification/TEST_REPORT.md#v231-beta-靜態檢查) |
| [v2.3.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.3.0-beta) | 正式原始碼高內聚整併（32 → 19 個 `.h/.cpp`，移除 13 個微型檔、保留 6 個 `.ui`）、清理舊 `qmake` 殘留物、CMake／qmake／CTest 10/10 全數通過 | [測試紀錄](doc/verification/TEST_REPORT.md#v230-beta-模組整併與回歸驗證) |
| [v2.2.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.2.0-beta) | 黑灰無縫 FILL 主題、傳統選單列、5 個獨立 `.ui` 對話框、滑出符號快捷樣式列、清單時間排序與欄序重排、桃亮紅吸附導線、實機 CTest 10/10 與 FFmpeg MP4 驗收 | [v2.2.0](doc/verification/V2_2_0_GUI_VERIFICATION.md) |
| [v2.1.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.1.0-beta) | 視覺化與多選編輯、三層樣式、正規化定位、SSP Schema 2、來源探測與輸出快取 | [v2.1.0](doc/verification/V2_1_0_DEVELOPMENT.md) |
| [v2.0.5-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.5-beta) | 背景探測媒體、在 SSP Schema 1 保存專案樣式、重用暫存字幕 PNG | [v2.0.5](doc/verification/V2_0_5_DEVELOPMENT.md) |
| [v2.0.4-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.4-beta) | 以共用 Qt 排版與透明影像合成字幕、使用 1080p 參考字級、切換編輯外框 | [v2.0.4](doc/verification/V2_0_4_DEVELOPMENT.md) |
| [v2.0.3-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.3-beta) | 重整影片字幕預覽、強化來源及影音時間檢查、驗證輸出影格數 | [v2.0.3](doc/verification/V2_0_3_DEVELOPMENT.md) |
| [v2.0.2-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.2-beta) | 修正匯出提交與取消競態，統一音訊串流索引，加強時間驗證 | [v2.0.2](doc/verification/V2_0_2_DEVELOPMENT.md) |
| [v2.0.1-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.1-beta) | 新增 ffprobe 探測與音訊選擇，檢查輸出路徑，驗證容器與解碼 | [v2.0.1](doc/verification/V2_0_1_DEVELOPMENT.md) |
| [v2.0.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.0-beta) | 新增非同步 MP4 H.264／AAC 輸出、進度與取消。當時的字幕合成採用 ASS | [v2.0.0](doc/history/CHANGELOG.md#v200-beta) |

## 建置與文件

- [建置、使用指南及 FFmpeg 安裝](doc/guide/README.md)
- [開發者指南與架構](doc/technical/ARCHITECTURE.md) · [SSP 專案格式](doc/technical/PROJECT_FORMAT.md)
- [v2.1.0-beta 功能規格](doc/design/V2_1_0_FUNCTIONAL_SPEC.md) · [GUI 技術交接](doc/design/V2_1_0_GUI_HANDOFF.md)

## 專題與歸檔

- [專題企畫書](doc/project/12組專題企畫書.pdf) · [期末專題](doc/project/12組期末專題.pdf)
- [歷史 GUI 截圖](doc/images/gui-remake.png) · [歷史開發文件](doc/archive) · [清理紀錄](doc/history/CLEANUP.md)
