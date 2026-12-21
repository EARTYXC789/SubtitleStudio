# v1.3 儲存庫清理紀錄

清理前 HEAD：5e0eb41。487 個追蹤檔案，Git blob 合計 104,079,589 bytes。
移除追蹤 442 個可重新產生檔案，合計 51,598,575 bytes；原有內容保留於本機。
原有保留檔案 45 個，合計 52,481,014 bytes（不含本次新增文件及後續功能檔案）。

判定來源：build*/ 內 CMakeCache、CMakeFiles、Autogen、Ninja/Makefiles、執行檔與測試輸出；debug/release 內編譯物件與 moc；Qt Creator 的 .qtcreator、.qtc_clangd；qmake .qmake.stash、Makefile、版本資源檔；uic 產生的 ui_mainwindow.h。檔案標頭及現有建置流程可核對產生來源；先前 CMake 與 qmake 均已重建成功，v1.3 發佈前另需乾淨重建。

保留原始碼、Designer .ui、CMakeLists.txt、.pro、測試與素材、PDF、GUI 圖片及示範影片。未刪除素材，未改寫歷史或既有標籤。
