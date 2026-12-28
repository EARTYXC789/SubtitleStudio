# 外部工具安裝指南：FFmpeg

Subtitle Studio 使用 **FFmpeg** 與 **ffprobe** 進行影片串流資訊探測（解析度、顯示長寬比、旋轉角度、音軌清單）以及將多軌字幕合成輸出為 MP4 影片。本程式不自動下載外部工具，請依以下步驟安裝並設定。

> 若僅進行字幕文字編輯、時間軸調整、專案存取（`.ssp`）與 SRT 匯入／匯出，不需安裝 FFmpeg 亦可正常使用。

---

## 需求元件

安裝的 FFmpeg 套件需同時包含 `ffmpeg` 與 `ffprobe`，並具備以下編解碼器與濾鏡支援（一般官方發行版皆已內建）：

- 執行檔：`ffmpeg`、`ffprobe`（Windows 為 `ffmpeg.exe`、`ffprobe.exe`）
- 編碼器與解碼器：`libx264`（H.264）、`aac`、`png`
- 濾鏡：`concat`、`overlay`、`format`、`pad`、`setdar`

---

## 程式尋找順序

Subtitle Studio 會依下列順序自動尋找 FFmpeg 與 ffprobe：

1. **手動指定路徑**：於主視窗選擇「**檔案 → 設定 FFmpeg／重新讀取影片資訊…**」所設定的路徑（儲存在本機應用程式設定中）。
2. **程式旁隨附資料夾（推薦免設定）**：主程式執行檔同目錄下的 `ffmpeg/` 資料夾。
3. **系統環境變數 `PATH`**：系統全域可執行指令路徑。

`ffprobe` 會優先使用與 `ffmpeg` 相同資料夾中的版本，找不到時才退回搜尋系統 `PATH`。

---

## 安裝方式

### Windows

#### 方法 A：放入程式旁的 `ffmpeg` 資料夾（免修改系統設定）

1. 前往 [FFmpeg 官方下載頁](https://ffmpeg.org/download.html#build-windows)，選擇任一 Windows 發行版（例如 `gyan.dev` 的 `ffmpeg-release-essentials.zip` 或 `BtbN` 的 GPL 發行版）並下載解壓縮。
2. 在 `SubtitleStudio.exe` 所在的資料夾內建立 `ffmpeg` 資料夾。
3. 將解壓縮後 `bin/` 內的 `ffmpeg.exe` 與 `ffprobe.exe` 複製到該資料夾：

```text
SubtitleStudio/
├── SubtitleStudio.exe
└── ffmpeg/
    ├── ffmpeg.exe
    └── ffprobe.exe
```

4. 啟動 Subtitle Studio 即可自動偵測，無須額外設定路徑。

#### 方法 B：透過套件管理工具安裝至系統 `PATH`

在 PowerShell 或命令提示字元執行下列任一指令，安裝後重新開啟 Subtitle Studio：

```powershell
# 使用 winget
winget install Gyan.FFmpeg

# 或使用 Scoop
scoop install ffmpeg

# 或使用 Chocolatey
choco install ffmpeg
```

#### 方法 C：在程式內手動指定位置

若已將 FFmpeg 解壓縮於其他目錄，開啟 Subtitle Studio 後選擇「**檔案 → 設定 FFmpeg／重新讀取影片資訊…**」，點選瀏覽並指定 `ffmpeg.exe`（請確保同目錄下也有 `ffprobe.exe`）。

---

### macOS

使用 Homebrew 安裝：

```bash
brew install ffmpeg
```

安裝完成後會自動加入 `PATH`，或可於程式內手動指向 `/opt/homebrew/bin/ffmpeg`（Apple Silicon）／`/usr/local/bin/ffmpeg`（Intel）。

---

### Linux

依發行版套件管理工具安裝：

```bash
# Ubuntu / Debian
sudo apt update && sudo apt install ffmpeg

# Fedora
sudo dnf install ffmpeg

# Arch Linux
sudo pacman -S ffmpeg
```

---

## 驗證安裝與常見問題

1. **確認系統指令可用**（若安裝於 `PATH`）：
   ```powershell
   ffmpeg -version
   ffprobe -version
   ```
2. **確認程式內偵測狀態**：開啟一部影片後，主視窗狀態列會自動顯示影片串流與音軌探測結果，且「**檔案 → 輸出影片…**」轉為可用。
3. **找不到 `ffprobe` 或探測失敗**：請確認 `ffmpeg.exe` 與 `ffprobe.exe` 位於同一資料夾，接著選擇「**檔案 → 設定 FFmpeg／重新讀取影片資訊…**」重新讀取。
4. **輸出時提示缺少編碼器或濾鏡**：部分精簡版 FFmpeg 可能未編譯 `libx264`（H.264），請改用標準或 `essentials`／`full` GPL 版本。
