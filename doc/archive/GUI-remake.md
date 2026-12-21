# GUI remake 修改與驗證

分支：codex/GUI-remake（整合至 main，版本 v1.1.0-beta）。
所有文件、測試與建置均位於本專案目錄。示意.svg 僅用作配置參考，依後續要求改用 Dark 深色主題。

## 修改
- mainwindow.ui：上方保留選單、工具列及命令列；中央以水平 QSplitter 放置影片預覽與字幕表格；下方時間軸橫跨兩區。
- 左右初始尺寸約 60:40，禁止收合，使用者可拖曳分隔線。
- aspectratiowidget.h：依可用寬、高計算置中的 16:9 預覽表面，沒有固定像素寬高；整數座標允許一像素取整誤差。
- QVideoWidget 保持 Qt::KeepAspectRatio，黑色背景；非 16:9 來源由 Qt 保持原比例填黑邊。
- 播放進度與時間、播放停止與音量分成兩列，位於預覽下方。表格初始欄寬調整，保留四欄與可拖曳欄寬、水平捲動。
- 字幕浮層、Signals/Slots、時間軸繪製和核心字幕邏輯沿用。
- CMake 改用生成目錄的 ui_mainwindow.h，避免原始碼內舊生成檔遮蔽；保留 qmake 支援。

## 驗證結果
Windows / Qt 6.11.2 / MinGW 13.1 / CMake / Ninja，Debug 建置成功。
CTest：week1_tests、week2_tests、week3_tests、week4_tests、gui_layout_tests，5/5 通過。
新增測試：SubtitleStudio/tests/gui_layout_tests.cpp。
測試視窗尺寸：1120×820、760×640、1600×900、900×1100。
各尺寸測試 60:40、40:60、75:25 分隔位置（受最小可用尺寸限制），檢查影片比例、區塊位置、時間軸全寬、表格填滿、字幕新增與編輯。
實際 Windows 平台 GUI 執行成功並載入既有 320×180 測試影片，截圖位於 [GUI 截圖](../images/gui-remake.png)。
非 16:9 真實影片未另備測試素材；已檢查 QVideoWidget 使用 KeepAspectRatio，未設定裁切或拉伸。

## 重現
在 PowerShell 專案根目錄：
~~~powershell
$env:PATH = 'C:/Qt/6.11.2/mingw_64/bin;C:/Qt/Tools/mingw1310_64/bin;C:/Qt/Tools/Ninja;' + $env:PATH
& C:/Qt/Tools/CMake_64/bin/cmake.exe -S SubtitleStudio -B SubtitleStudio/build-gui-remake -G Ninja -DCMAKE_BUILD_TYPE=Debug -DCMAKE_PREFIX_PATH=C:/Qt/6.11.2/mingw_64
& C:/Qt/Tools/CMake_64/bin/cmake.exe --build SubtitleStudio/build-gui-remake -j 4
& C:/Qt/Tools/CMake_64/bin/ctest.exe --test-dir SubtitleStudio/build-gui-remake --output-on-failure
& ./SubtitleStudio/build-gui-remake/gui_layout_tests.exe --screenshot
& ./SubtitleStudio/build-gui-remake/SubtitleStudio.exe
~~~

開始工作前已有的修改（Makefile、debug 產物、sample.srt 等）保留，未納入任何提交。本次 GUI 修改以「更新GUI介面」提交；原先無關的本機變更不納入提交。

## Dark 主題更新
- 保留目前 GUI 配置，將面板、選單、工具列、表格、輸入框、Qt 對話框與時間軸改為深底淺字。
- 使用 Fusion 與統一深色 QPalette，使捲軸、下拉選單及停用控制項保持一致。
- 藍色選取與字幕邊框、紅色播放指示線保留；播放中表格高亮改為深藍底。
- week2_tests 的既有輸入框與對話框檢查由淺底深字改為深底淺字，其餘功能檢查保留。
- Debug 重新建置成功，全部 5 組 CTest 通過；實際 Windows Qt 視窗截圖：[GUI 截圖](../images/gui-remake.png)。
- 作業系統提供的原生檔案選擇器外觀仍由 Windows 管理。