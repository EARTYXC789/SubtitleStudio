# v2.0.4-beta 開發日誌

## 開發基準與問題

遠端 `main` 與 `v2.0.3-beta` 的基準提交為 `dba03ccbb4e7c41618d93d8ec1be6ef93d7859a3`。使用者原有的 `SubtitleStudio/tests/sample.srt` 修改保留於工作區。

使用者回報輸出影片字幕偏小，排列及樣式與預覽不同。原預覽依視窗高度選字級，再由 QPainter 繪製。輸出由 Qt 先換行、用 ASS 記錄位置，再交給 libass 量測與繪製，使用各自的字型選擇、描邊及間距。

## 共用渲染與輸出

- 新增 `subtitlerenderer.h/.cpp`。兩端共用 SubtitleStyle、QTextLayout 排版與 QPainter 描邊。採正方像素顯示座標，高度基準為 1080，預設字級 36。Qt Fit 矩形及輸出儲存像素各自縮放同一份排版。
- 新增 `subtitleoverlay.h/.cpp`。字幕起訖依半開毫秒區間掃描，僅在活動集合變更時產生事件。相同集合重用 PNG，空白影像清除舊字幕。Qt 的預乘 Alpha 在寫入前轉為非預乘 RGBA，FFmpeg 以 overlay 合成。單一 ffconcat 清單保持指令及輸入數量固定。
- 更新 `videopreviewwidget.h/.cpp`、`mainwindow.h/.cpp` 與 `subtitlelookup.h/.cpp`。保留原影片子元件及有限影格快取。編輯框與選取提示獨立繪製，輸出預覽取用當前影格時間。影片時間與播放指標各有活動集合游標。
- 更新 `videoexporter.h/.cpp`。移除 ASS 生成及其特殊字元限制，保留來源檢查、非同步 FFmpeg、音訊絕對索引、VFR、解碼核對與安全提交。影片流 DAR 與來源時間基準來自 ffprobe。Qt 後端的 viewport 與方向則用於探測前的預覽。
- 字級調整同時更新預覽與輸出，確認後存為本機偏好。Qt Designer 主要版面、SSP schema 1 及 SRT 維持相容。完整樣式編輯器留待 v2.1.0-beta。

## 靜態檢查與待驗收

已審閱 CMake、qmake、Qt 6.5+ 相容分支、Designer XML、輸出 Alpha 與時間資料流、暫存容量、工作執行緒取消及生命週期。回歸測試原始碼涵蓋比例、DPI、三條重疊字幕、輸出模式、Unicode 與字面符號、毫秒邊界、Alpha、背景取消、資源限制及原有提交條件。

本版未編譯、建置或執行測試，未啟動 GUI，未執行 FFmpeg 或 ffprobe，也未實際輸出影片或量測效能。待驗收包含 Qt 後端的來源時間起點、各平台字型、Windows 混合 DPI、旋轉及非方形像素、VFR 與早起音訊、長片取消及原子提交。H.264/yuv420p 的色度取樣、繪製光柵解析度與壓縮可能影響最終顏色和邊緣。

來源解析度、事件與暫存大小有明確上限。受影片本身影格間隔影響，短字幕可能沒有對應的一格畫面。缺少可用影格 PTS 的播放後端以播放指標預覽字幕。
