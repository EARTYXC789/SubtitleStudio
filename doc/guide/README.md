# Subtitle Studio v1.3.1-beta

Qt / C++17 大學期末專題字幕編輯器，v1.3 軌道與時間軸編輯 beta 版。人工驗收仍有待完成項目，詳見 TEST_REPORT.md。保留 Qt Designer、CMake 與 qmake 專案。

功能：UTF-8 SRT 匯入／匯出、多行字幕、表格新增／修改／刪除、自動編號、影片播放／暫停／停止／定位／音量、字幕預覽、可縮放時間軸、F1/F2 快速打軸、全部或選取字幕時間平移、未儲存確認與安全寫入。

## 建置

已驗證環境與實際結果見 [TEST_REPORT.md](../verification/TEST_REPORT.md)。需要 Qt 6.5 以上（正式支援 Qt 6），含 Widgets、Multimedia、MultimediaWidgets、C++17 編譯器、CMake 與 Ninja。以下從儲存庫根目錄執行，其他安裝位置請調整路徑：

```powershell
$env:PATH = "C:\Qt\6.11.2\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;" + $env:PATH
& C:/Qt/Tools/CMake_64/bin/cmake.exe -S SubtitleStudio -B SubtitleStudio/build-v131-debug -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.11.2/mingw_64
& C:/Qt/Tools/CMake_64/bin/cmake.exe --build SubtitleStudio/build-v131-debug -j 4
& C:/Qt/Tools/CMake_64/bin/ctest.exe --test-dir SubtitleStudio/build-v131-debug --output-on-failure
& ./SubtitleStudio/build-v131-debug/SubtitleStudio.exe
```

Qt Creator 可直接開啟 CMakeLists.txt 或 SubtitleStudio.pro 並選擇相符的 Qt kit。qmake 的實測狀態見測試報告。交付其他電腦需使用相同 Qt kit 的 windeployqt 部署 DLL、平台及影音外掛；未驗證無 Qt 電腦的部署。

## 使用

1. 開啟影片，再匯入 `tests/sample.srt` 或 `tests/srt/unicode-lf.srt`；影片與字幕可獨立載入。
2. 雙擊表格時間或內容修改；多行文字用「字幕 → 修改多行字幕」。時間為 `HH:mm:ss,zzz`（也接受小數點），結束必須晚於開始。內容不可為空或含空白分隔行。
3. 單擊表格列定位、雙擊編輯；點擊時間軸定位並選取。Ctrl/Shift 複選後可刪除或平移。
4. F1 記錄影片開始位置，F2 在較晚位置建立字幕並開啟編輯。時間平移輸入正／負整數毫秒。
5. Ctrl+S 儲存，Ctrl+Shift+S 另存。標題星號表示未儲存；新增、開啟字幕或關閉時選擇儲存／不儲存／取消。只有儲存成功才清除星號。

空檔可作空文件；非連續正整數編號會依列順序重新編號。輸出 UTF-8、LF、無 BOM。輸入接受 UTF-8 BOM、LF、CRLF；無效 UTF-8 或格式會拒絕並保留文件。時間採 [開始, 結束)，跨軌重疊時顯示排列最上層的有效字幕；同軌以最晚開始者優先，同起點以較後列優先。上層結束後恢復仍有效的下層字幕。小時支援 2～6 位。

[ARCHITECTURE.md](../technical/ARCHITECTURE.md) 說明架構；[TEST_REPORT.md](../verification/TEST_REPORT.md) 記錄驗收與限制。Week 1～3 README 為歷史紀錄，以本版報告為準。

## v1.3.1-beta

無影片、載入中或錯誤時停用新增字幕、播放、定位及 F1/F2；匯入、編輯、儲存字幕仍可使用。時間軸可拖曳紅色把手，定位每 50 ms 節流，放開精確定位。Auto Follow 預設啟用；手動水平捲動會取消勾選，重新勾選即可恢復。V1 顯示影片名稱與起訖，僅供參考。預覽預設 Fit，16:9 容器內保留來源比例；字幕依影片內容範圍定位。不提供影片輸出。

## 軌道與時間軸編輯

- 每段字幕具有穩定的軌道 ID。時間軸上方選擇新增字幕的軌道；新增、重新命名、上移／下移、刪除可管理軌道。刪除會確認並將字幕移至相鄰軌道，至少保留一軌。
- 字幕清單新增「軌道」欄，可輸入既有軌道名稱變更歸屬。時間軸左側名稱區固定，不隨水平捲動。
- 拖曳區塊中央水平移動、上下跨軌；拖曳左右邊緣調整時間。放開才提交，Escape 取消；拖曳期間顯示位置及時間，邊緣可自動水平／垂直捲動。
- Snapping 預設啟用，以 8 像素容差吸附其他字幕端點、播放線、次刻度及影片邊界。多個候選以最近者為準，等距時依字幕／邊界候選的固定順序。
- 載入影片後新增及拖曳受影片長度限制；既有或匯入的超界字幕完整保留。影片結尾已無空間時新增不產生修改。
- SRT 保存全部文字與時間，無法保存軌道名稱、順序與歸屬；多軌或改名後儲存會先提示。重新匯入全部分配至 S1；本版尚無可保存軌道的專案格式。
- 無影片仍可編輯既有字幕與軌道；影片相依的新增、播放、定位及 F1/F2 停用。

影片輸出、影片剪輯及 FFmpeg 輸出整合預留至 v2.0.0-beta。本版的 FFmpeg 僅為 Qt Multimedia 播放後端。

## v1.3.1-beta 操作修正

新增字幕從目前播放時間開始，預設 2000 ms，結尾截至影片長度；可與其他軌道重疊，影片結尾拒絕新增並顯示提示。
純垂直跨軌及小於系統拖曳距離的水平晃動不變更時間；水平或斜向移動超過閾值後仍吸附。跨軌不裁切既有超界字幕。
短字幕的裁邊區域隨寬度縮小，中央可移動；小於 6 px 的字幕直接移動，也可 Alt+左鍵強制移動。要精確裁切極短字幕請放大時間軸或編輯表格時間。
字幕與播放線重疊時優先操作字幕，播放指標可從上方刻度把手拖曳。從清單選取被遮住的字幕後，該字幕會浮到上層供編輯。
Escape、失焦、切換媒體與縮放取消暫時拖曳；Snapping 開關會即時更新提案。SRT 仍無法永久保存軌道名稱、順序及歸屬，儲存提示可取消。
