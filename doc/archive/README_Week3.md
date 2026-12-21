# Subtitle Studio — Week 3 (0.3.0)

沿用 Week 1/2 的 MainWindow、SubtitleItem、SRT 讀寫與 Qt Multimedia 播放器。

## 操作

- 開啟影片與匯入字幕後，時間軸顯示時間刻度、藍框字幕區塊與紅色播放線。文字過長以省略號截斷，重疊字幕分層顯示。
- 點擊時間軸可定位；點擊字幕區塊同時選取表格列。表格選取也會更新時間軸框線；播放中的淺藍底色高亮仍與使用者選取分開，避免干擾編輯。
- 下拉選單提供 10、50、200、1000 毫秒／像素，底部水平捲軸瀏覽長影片；重疊軌道超出高度時可垂直捲動。超長 SRT 會自動限制繪圖精度以符合 Qt 捲軸整數範圍。
- F1 記錄目前影片位置，狀態文字顯示開始時間；F2 建立起訖區間，選取新列並開啟文字編輯。尚未 F1、結束等於或早於開始會提示；失敗保留開始時間供重試。成功後需重新 F1。需先載入可定位的影片；更換影片、新建或匯入字幕會清除打軸狀態。
- 「字幕時間平移」按鈕或選單輸入整數毫秒：負數提前、正數延後。可作用於全部或已選取字幕；表格可用 Ctrl/Shift 複選。開始不可小於零；沿用既有 SRT 六位小時上限。全部驗證成功才修改，失敗保留整份資料。

## 實作與修改檔案

- timelinewidget.h / timelinewidget.cpp：QAbstractScrollArea 與 QPainter，時間刻度、文字截斷、字幕藍框、重疊分層、播放線、縮放與捲動、滑鼠命中。只讀 MainWindow 擁有的 QVector<SubtitleItem>，不另存字幕副本。
- mainwindow.h / mainwindow.cpp：以 Signals/Slots 連接時間軸、選取、播放器；F1/F2 QAction、狀態與驗證；QDialog 整數平移、一次驗證再套用。修改後重建既有查找索引，刷新表格、時間軸及字幕預覽。
- CMakeLists.txt / SubtitleStudio.pro：加入時間軸來源與標頭，版本 0.3.0；CMake 加入 Week 3 測試。
- tests/week3_tests.cpp：平移原子性、選取範圍、超過 24 小時、整數極值拒絕、F1/F2 驗證與編輯器、時間軸實際滑鼠事件、選取與定位、捲動、平移後預覽。
- README_Week3.md / CHANGELOG.md：操作與驗證紀錄。

Designer mainwindow.ui 保留原始預留元件，執行時隱藏靜態 ruler/track，在同一版面加入 TimelineWidget。ui_mainwindow.h 為既有產物，不手動修改；建置使用 AUTOUIC。

## 建置與驗證

Windows / Qt 6.11.2 / MinGW 13.1 / C++17：

```powershell
$env:PATH = "C:\Qt\6.11.2\mingw_64\bin;C:\Qt\Tools\mingw1310_64\bin;C:\Qt\Tools\Ninja;" + $env:PATH
& C:/Qt/Tools/CMake_64/bin/cmake.exe -S SubtitleStudio -B SubtitleStudio/build-week3 -G Ninja -DCMAKE_PREFIX_PATH=C:/Qt/6.11.2/mingw_64
& C:/Qt/Tools/CMake_64/bin/cmake.exe --build SubtitleStudio/build-week3
& C:/Qt/Tools/CMake_64/bin/ctest.exe --test-dir SubtitleStudio/build-week3 --output-on-failure
& ./SubtitleStudio/build-week3/SubtitleStudio.exe
```

實測主程式與三個測試可執行檔建置成功；CTest 3/3 通過，包含 Week 1 SRT 往返與 GUI 增刪編輯、Week 2 實際解碼／播放／定位／游標回歸、Week 3 新增功能。另直接以 Windows 原生平台執行 week3_tests.exe 搭配 week2_fixture.mp4，結束碼 0。

## 限制

尚未人工逐項操作驗收 F1/F2 實體鍵盤與所有縮放、複選組合；自動化以 QAction 觸發打軸，時間軸則送出實際滑鼠事件。未重測實際喇叭、其他影音格式、Qt 5 或 qmake 建置。CMake 提示缺少 Vulkan headers，但不影響此次建置與影片解碼測試。時間軸長影片需手動捲動到播放線，沒有自動跟隨。未發現已測範圍的未解決功能錯誤。
