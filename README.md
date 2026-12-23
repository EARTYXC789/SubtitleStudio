# Subtitle Studio — v2.1.0-beta

Subtitle Studio 是使用 Qt 6.5+／C++17 的多軌字幕編輯器。可在影片預覽中選取、拖曳定位、調整字級與換行範圍，也可從清單或時間軸複選後批次修改樣式、調整位置、對齊與等距分布。

## 目前版本

- 影片預覽、字幕清單與時間軸共用字幕選取。預覽支援控制點、畫面吸附、全螢幕，以及操作取消和復原／重做。
- 專案、軌道與字幕支援逐欄樣式繼承與覆寫，可設定文字、描邊、背景及陰影。每軌可分別設定預覽可見、鎖定與影片輸出。
- SSP Schema 2 保存定位、樣式及軌道狀態。Schema 1 專案可直接開啟，儲存時升級。可另存以保留舊檔。SRT 用於交換文字與時間。
- 預覽與 MP4 輸出共用字幕排版。關閉「編輯外框」可依影片輸出旗標預覽字幕。輸出需安裝 FFmpeg 與 ffprobe，套件須支援 H.264／libx264、所選音訊的 AAC 編碼，以及 PNG、concat、overlay、format、pad、setdar。

本版已進行靜態審查。建置、單元測試、GUI、FFmpeg、ffprobe 及實際影片輸出仍待實機驗收。 [測試紀錄](doc/verification/TEST_REPORT.md)

## 版本紀錄

下表依發布版本由新到舊排列。完整變更及早期版本請參閱 [CHANGELOG](doc/history/CHANGELOG.md)。

| 版本 | 主要變更 | 開發日誌 |
| --- | --- | --- |
| [v2.1.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.1.0-beta) | 視覺化與多選編輯、三層樣式、正規化定位、SSP Schema 2、來源探測與輸出快取 | [v2.1.0](doc/verification/V2_1_0_DEVELOPMENT.md) |
| [v2.0.5-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.5-beta) | 背景探測媒體、在 SSP Schema 1 保存專案樣式、重用暫存字幕 PNG | [v2.0.5](doc/verification/V2_0_5_DEVELOPMENT.md) |
| [v2.0.4-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.4-beta) | 以共用 Qt 排版與透明影像合成字幕、使用 1080p 參考字級、切換編輯外框 | [v2.0.4](doc/verification/V2_0_4_DEVELOPMENT.md) |
| [v2.0.3-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.3-beta) | 重整影片字幕預覽、強化來源及影音時間檢查、驗證輸出影格數 | [v2.0.3](doc/verification/V2_0_3_DEVELOPMENT.md) |
| [v2.0.2-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.2-beta) | 修正匯出提交與取消競態，統一音訊串流索引，加強時間驗證 | [v2.0.2](doc/verification/V2_0_2_DEVELOPMENT.md) |
| [v2.0.1-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.1-beta) | 新增 ffprobe 探測與音訊選擇，檢查輸出路徑，驗證容器與解碼 | [v2.0.1](doc/verification/V2_0_1_DEVELOPMENT.md) |
| [v2.0.0-beta](https://github.com/EARTYXC789/SubtitleStudio/tree/v2.0.0-beta) | 新增非同步 MP4 H.264／AAC 輸出、進度與取消。當時的字幕合成採用 ASS | [v2.0.0](doc/history/CHANGELOG.md#v200-beta) |

## 建置與文件

- [建置、使用指南及 FFmpeg 安裝](doc/guide/README.md)
- [架構與資料流](doc/technical/ARCHITECTURE.md) · [SSP 專案格式](doc/technical/PROJECT_FORMAT.md)
- [v2.1.0-beta 功能規格](doc/design/V2_1_0_FUNCTIONAL_SPEC.md) · [GUI 技術交接](doc/design/V2_1_0_GUI_HANDOFF.md)

## 專題與歸檔

- [專題企畫書](doc/project/12組專題企畫書.pdf) · [期末專題](doc/project/12組期末專題.pdf)
- [歷史 GUI 截圖](doc/images/gui-remake.png) · [歷史開發文件](doc/archive) · [清理紀錄](doc/history/CLEANUP.md)
