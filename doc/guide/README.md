# Subtitle Studio v1.2.0-beta

Qt / C++17 大學期末專題字幕編輯器，Week 4 整合 beta 版。人工驗收仍有待完成項目，詳見 TEST_REPORT.md。保留 Qt Designer、CMake 與 qmake 專案。

功能：UTF-8 SRT 匯入／匯出、多行字幕、表格新增／修改／刪除、自動編號、影片播放／暫停／停止／定位／音量、字幕預覽、可縮放時間軸、F1/F2 快速打軸、全部或選取字幕時間平移、未儲存確認與安全寫入。

## 建置

已驗證環境與實際結果見 [TEST_REPORT.md](../verification/TEST_REPORT.md)。需要 Qt Widgets、Multimedia、MultimediaWidgets、C++17 編譯器、CMake 與 Ninja。以下從儲存庫根目錄執行，其他安裝位置請調整路徑：

```powershell
$env:PATH = "C:\Qt\6.11.2\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;" + $env:PATH
& C:/Qt/Tools/CMake_64/bin/cmake.exe -S SubtitleStudio -B SubtitleStudio/build-week4 -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.11.2/mingw_64
& C:/Qt/Tools/CMake_64/bin/cmake.exe --build SubtitleStudio/build-week4 -j 4
& C:/Qt/Tools/CMake_64/bin/ctest.exe --test-dir SubtitleStudio/build-week4 --output-on-failure
& ./SubtitleStudio/build-week4/SubtitleStudio.exe
```

Qt Creator 可直接開啟 CMakeLists.txt 或 SubtitleStudio.pro 並選擇相符的 Qt kit。qmake 的實測狀態見測試報告。交付其他電腦需使用相同 Qt kit 的 windeployqt 部署 DLL、平台及影音外掛；未驗證無 Qt 電腦的部署。

## 使用

1. 開啟影片，再匯入 `tests/sample.srt` 或 `tests/srt/unicode-lf.srt`；影片與字幕可獨立載入。
2. 雙擊表格時間或內容修改；多行文字用「字幕 → 修改多行字幕」。時間為 `HH:mm:ss,zzz`（也接受小數點），結束必須晚於開始。內容不可為空或含空白分隔行。
3. 單擊表格列定位、雙擊編輯；點擊時間軸定位並選取。Ctrl/Shift 複選後可刪除或平移。
4. F1 記錄影片開始位置，F2 在較晚位置建立字幕並開啟編輯。時間平移輸入正／負整數毫秒。
5. Ctrl+S 儲存，Ctrl+Shift+S 另存。標題星號表示未儲存；新增、開啟字幕或關閉時選擇儲存／不儲存／取消。只有儲存成功才清除星號。

空檔可作空文件；非連續正整數編號會依列順序重新編號。輸出 UTF-8、LF、無 BOM。輸入接受 UTF-8 BOM、LF、CRLF；無效 UTF-8 或格式會拒絕並保留文件。時間採 [開始, 結束)，重疊時顯示最晚開始者，同起點以較後列優先，短字幕結束後恢復仍有效的長字幕。小時支援 2～6 位。

[ARCHITECTURE.md](../technical/ARCHITECTURE.md) 說明架構；[TEST_REPORT.md](../verification/TEST_REPORT.md) 記錄驗收與限制。Week 1～3 README 為歷史紀錄，以本版報告為準。

## v1.2.0-beta

無影片、載入中或錯誤時停用新增字幕、播放、定位及 F1/F2；匯入、編輯、儲存字幕仍可使用。時間軸可拖曳紅色把手，定位每 50 ms 節流，放開精確定位。Auto Follow 預設啟用；手動水平捲動會取消勾選，重新勾選即可恢復。V1 顯示影片名稱與起訖，僅供參考。預覽預設 Fit，16:9 容器內保留來源比例；字幕依影片內容範圍定位。不提供影片輸出。
