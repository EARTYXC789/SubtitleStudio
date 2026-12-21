# Subtitle Studio v1.4.0-beta

Qt Designer / C++17 字幕編輯器，維持左側 16:9 Fit 影片預覽、右側字幕清單、下方多軌時間軸與深色主題。

## 建置

需要 Qt 6.5+（Widgets、Multimedia、MultimediaWidgets）、C++17、CMake 與 Ninja。以下由儲存庫根目錄執行，請依 Qt 安裝位置調整：

```powershell
$env:PATH = "C:\Qt\6.11.2\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;" + $env:PATH
& C:/Qt/Tools/CMake_64/bin/cmake.exe -S SubtitleStudio -B SubtitleStudio/build-v140-debug -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=C:/Qt/6.11.2/mingw_64
& C:/Qt/Tools/CMake_64/bin/cmake.exe --build SubtitleStudio/build-v140-debug -j 4
& C:/Qt/Tools/CMake_64/bin/ctest.exe --test-dir SubtitleStudio/build-v140-debug --output-on-failure
& ./SubtitleStudio/build-v140-debug/SubtitleStudio.exe
```

也可由 Qt Creator 開啟 CMakeLists.txt 或 SubtitleStudio.pro。qmake 請使用全新建置目錄執行 `qmake ../SubtitleStudio.pro CONFIG+=release`，再執行 `mingw32-make -j4 release`。部署其他電腦需使用相同 kit 的 windeployqt；無 Qt 電腦的部署仍待驗證。實測環境與結果見 [TEST_REPORT.md](../verification/TEST_REPORT.md)。

## 專案與 SRT

| 操作 | 入口 / 快捷鍵 | 行為 |
| --- | --- | --- |
| 新增專案 | Ctrl+N | 確認未儲存修改後清空字幕、軌道、影片及歷史 |
| 開啟專案 | Ctrl+O | 完整驗證 `.ssp` 後才替換目前文件 |
| 儲存專案 | Ctrl+S | 原子寫入 `.ssp`；成功才更新路徑與乾淨狀態 |
| 另存專案 | Ctrl+Shift+S | 重算影片相對路徑；首次儲存未命名專案時以檔名命名 |
| 開啟或重新連結影片 | 檔案選單 / 預覽區按鈕 | 保留全部字幕與軌道，可復原 |
| 匯入 SRT | 檔案選單 / 匯入 SRT 按鈕 | 匯入目前編輯軌道；已有字幕時選擇合併或確認替換 |
| 匯出 SRT | 檔案選單 | 輸出全部字幕；不改專案路徑、歷史或星號 |

`.ssp` 使用 UTF-8 JSON，保存軌道順序、軌道與字幕穩定 ID、影片路徑、字幕內容與毫秒時間、播放位置、縮放、Snapping、Auto Follow 及目前編輯軌道。影片不嵌入或複製。移動專案時請保持影片相對位置；影片缺失仍能開啟並編輯字幕，檔案選單可重新連結。影片載入及可定位後才恢復合法播放位置。格式規格見 [PROJECT_FORMAT.md](../technical/PROJECT_FORMAT.md)。

SRT 不保存軌道、ID、影片或操作設定。匯入保留 Unicode、多行與全部時間；匯出依「開始時間、軌道排列、穩定 ID」排序，包含全部軌道，並提示多軌格式限制。輸入接受 UTF-8 BOM、LF／CRLF，輸出 UTF-8、LF、無 BOM。無效 UTF-8 或格式會拒絕；內容不可為空或含空白分隔行。空 SRT 可代表空字幕文件。

## 編輯與歷史

- Ctrl+Z 復原；Ctrl+Y 或 Ctrl+Shift+Z 重做。選單與工具列會顯示下一個操作並自動停用無可用歷史的動作。
- 最多保留 200 筆命令；超出時最舊命令淘汰。新增編輯清除 Redo 分支。儲存成功建立乾淨狀態，Undo 回到此狀態會清除標題星號。
- 新增、刪除、文字／時間／軌道修改、整次拖曳、裁邊、批次平移、F1/F2、軌道管理、SRT 合併／替換及影片重新連結均支援復原。批次操作各為一筆命令。
- 文字編輯器內使用自身的 Undo/Redo；播放、選取、定位、音量、捲動及縮放不加入文件歷史，也不因播放持續變成未儲存。操作狀態於下次儲存記錄。
- 標題星號代表專案未儲存。新增／開啟專案及關閉時可儲存、不儲存或取消；匯出 SRT 不清除星號。沒有自動儲存。

## 時間軸與播放

雙擊表格編輯時間或文字；多行文字可由字幕選單修改。Ctrl/Shift 可複選刪除與平移。F1 記錄開始，F2 在較晚播放位置建立字幕。無影片、載入中或錯誤時停用播放、定位、新增及 F1/F2；仍可編輯既有字幕和軌道。

時間皆為整數毫秒，滿足 `0 <= startMs < endMs < 3600000000000`，格式 `HH:mm:ss,zzz`（小時 2～6 位，也接受小數點）。已載入影片時，新增、時間表格修改、水平拖曳及裁邊不建立新的超界字幕；既有影片超界區段可保持或縮減修正。批次平移會先驗證全部結果，非法或超出影片長度時整批拒絕。專案／SRT 匯入及影片切換保留既有超界字幕；純文字、純跨軌編輯與 Undo/Redo 不破壞它們。

時間軸中央拖曳可水平移動／上下跨軌；左右邊緣裁邊。只有超過系統水平拖曳閾值才變動時間或吸附；純垂直與微晃不裁邊。放開提交一筆歷史，Escape、失焦、切換媒體及縮放取消。按住字幕不啟動邊緣捲動，真正拖曳才啟動。小於 6 px 的字幕直接移動，也可 Alt+左鍵強制移動；精確裁邊請放大或改表格時間。

Snapping 預設啟用，容差 8 px，候選含其他字幕端點、播放線、次刻度與影片邊界。Auto Follow 預設啟用；手動水平捲動停用，重新勾選恢復。V1 是影片參考軌。固定軌道名稱不隨水平捲動；新增／重新命名／重排保留編輯軌道 ID，刪除目前軌道選擇前一軌（首軌則下一軌），字幕保留並重新分配。清單選取字幕會同步編輯軌道。

重疊字幕顯示排列最上層；同軌以最晚開始者優先，同起點以較後列優先，區間為 `[start,end)`。上層結束後恢復仍有效下層。清單選取被遮住字幕後會浮起供操作；播放線可由上方刻度拖曳。

影片輸出、影片剪輯、FFmpeg 輸出整合預留 v2.0.0-beta；本版 FFmpeg 僅為 Qt Multimedia 播放後端。Week 1～3 README 為歷史紀錄，以本版文件為準。
