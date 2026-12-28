# 外部工具安裝指南（FFmpeg 與 Whisper）

Subtitle Studio 的字幕編輯、時間軸調整、`.ssp` 專案存取與 `.srt` 匯入／匯出皆不依賴外部工具即可離線使用。若需使用 **MP4 字幕合成輸出** 與 **語音辨識自動產生字幕**，請依本指南安裝 **FFmpeg** 與 **whisper.cpp（`whisper-cli`）**。本程式不會自動下載外部執行檔或模型檔。

## 功能與工具對應總覽

| 功能 | 所需外部工具 | 建議放置位置（執行檔同目錄下） |
| --- | --- | --- |
| 影片資訊探測與 MP4 字幕合成輸出 | **FFmpeg**（`ffmpeg`、`ffprobe`） | `ffmpeg/` |
| 自動產生字幕（離線語音辨識） | **FFmpeg** ＋ **whisper.cpp**（`whisper-cli`、`ggml-small.bin`） | `ffmpeg/` 與 `whisper/` |

### 建議隨附資料夾結構（Windows 免設定 PATH）

將所需工具直接放在 `SubtitleStudio.exe` 旁的 `ffmpeg/` 與 `whisper/` 資料夾，啟動程式即可自動偵測：

```text
SubtitleStudio/
├── SubtitleStudio.exe
├── ffmpeg/
│   ├── ffmpeg.exe
│   └── ffprobe.exe
└── whisper/
    ├── whisper-cli.exe
    ├── ggml-small.bin
    ├── whisper.dll
    ├── ggml.dll
    ├── ggml-base.dll
    └── (壓縮包內其餘隨附 DLL)
```

---

## 一、安裝 FFmpeg（影片探測、音訊抽取與 MP4 輸出）

### 需求元件

安裝套件須同時包含 `ffmpeg` 與 `ffprobe`，並具備以下編解碼器與濾鏡支援（官方標準版與 GPL 發行版皆已內建）：

- 執行檔：`ffmpeg`、`ffprobe`（Windows 為 `ffmpeg.exe`、`ffprobe.exe`）
- 編解碼器：`libx264`（H.264）、`aac`、`png`
- 濾鏡：`concat`、`overlay`、`format`、`pad`、`setdar`

### 程式尋找順序

1. **手動指定路徑**：於主視窗選擇「**檔案 → 設定 FFmpeg／重新讀取影片資訊…**」所設定的路徑（儲存於本機應用程式設定）。
2. **程式旁隨附資料夾（推薦免設定）**：執行檔同目錄下的 `ffmpeg/` 資料夾。
3. **系統環境變數 `PATH`**。

`ffprobe` 會優先使用與 `ffmpeg` 位於同一資料夾的版本，找不到時再回退搜尋系統 `PATH`。

### 各平台安裝步驟

#### Windows

- **方法 A（隨附資料夾，免改系統設定）**：
  1. 前往 [FFmpeg 官方下載頁](https://ffmpeg.org/download.html#build-windows)，下載 Windows 發行版（例如 `gyan.dev` 的 `ffmpeg-release-essentials.zip` 或 `BtbN` GPL 版本）並解壓縮。
  2. 於 `SubtitleStudio.exe` 同目錄建立 `ffmpeg` 資料夾，將壓縮包 `bin/` 內的 `ffmpeg.exe` 與 `ffprobe.exe` 複製進去。
- **方法 B（透過套件管理器安裝至 `PATH`）**：
  ```powershell
  # 使用 winget
  winget install Gyan.FFmpeg

  # 或使用 Scoop
  scoop install ffmpeg

  # 或使用 Chocolatey
  choco install ffmpeg
  ```
- **方法 C（程式內手動指定）**：開啟「**檔案 → 設定 FFmpeg／重新讀取影片資訊…**」並指定 `ffmpeg.exe`（請確認同目錄下亦有 `ffprobe.exe`）。

#### macOS

```bash
brew install ffmpeg
```

#### Linux

```bash
# Ubuntu / Debian
sudo apt update && sudo apt install ffmpeg

# Fedora
sudo dnf install ffmpeg

# Arch Linux
sudo pacman -S ffmpeg
```

---

## 二、安裝 Whisper（離線語音辨識自動產生字幕）

「**字幕 → 自動產生字幕（語音辨識）…**」會先呼叫 **FFmpeg** 從影片抽取 16 kHz 單聲道 WAV 音軌，再透過本機 **whisper.cpp（`whisper-cli`）** 離線辨識語音，完成後自動建立「**語音辨識**」軌道（按一次 `Ctrl+Z` 即可整批復原）。

### 需求元件

1. **FFmpeg**：請先完成上方 FFmpeg 安裝。
2. **`whisper-cli` 執行檔**：Windows 版請務必保留壓縮包內與 `whisper-cli.exe` 一起提供的所有 `.dll`。
3. **多語言模型檔 `ggml-small.bin`**（約 488 MB，支援中文、英文、日文等）。

### 程式尋找順序

開啟自動產生字幕對話框時，程式依序帶入路徑：

1. **上次手動指定的路徑**（儲存於本機應用程式設定）。
2. **程式旁隨附資料夾（推薦免設定）**：執行檔同目錄下的 `whisper/` 資料夾內的 `whisper-cli.exe`（或 `whisper-cli`）與 `ggml-small.bin`。
3. **系統環境變數 `PATH`**（僅 `whisper-cli` 執行檔）。

### 安裝步驟

#### 步驟 1：取得 `whisper-cli`

- **Windows**：
  1. 前往 [whisper.cpp Releases](https://github.com/ggml-org/whisper.cpp/releases) 下載最新 Windows 預編譯壓縮包：
     - 一般電腦（CPU）：選擇 `whisper-bin-x64.zip`
     - NVIDIA GPU 加速（CUDA）：選擇對應 CUDA 版本的 `whisper-cublas-*.zip`
  2. 於 `SubtitleStudio.exe` 同目錄建立 `whisper` 資料夾，將 `whisper-cli.exe` **與所有隨附 `.dll`**（如 `whisper.dll`、`ggml*.dll`、`SDL2.dll`；CUDA 版另含 `cublas*.dll`、`cudart*.dll`、`nvrtc*.dll` 等）完整複製進去。
- **macOS**：
  ```bash
  brew install whisper-cpp
  ```
- **Linux**：可自 [whisper.cpp 儲存庫](https://github.com/ggml-org/whisper.cpp) 依官方說明編譯並取得 `whisper-cli`。

#### 步驟 2：下載多語言模型 `ggml-small.bin`

1. 前往 [Hugging Face — ggerganov/whisper.cpp](https://huggingface.co/ggerganov/whisper.cpp/tree/main)（亦可直接點擊程式對話框中的「**開啟模型下載頁面**」按鈕）。
2. 下載 `ggml-small.bin`，放入 `whisper/` 資料夾內（或置於本機任意目錄後於對話框手動瀏覽指定）。

---

## 三、驗證與常見問題

1. **驗證 FFmpeg 偵測**：開啟影片後，主視窗狀態列會顯示串流與音軌探測結果，「**檔案 → 輸出影片…**」轉為可用。若在 `PATH` 安裝，亦可於終端機執行 `ffmpeg -version` 與 `ffprobe -version` 確認。
2. **找不到 `ffprobe` 或缺少編碼器**：確認 `ffmpeg.exe` 與 `ffprobe.exe` 位於同目錄且為含 `libx264` 之版本，接著於「**檔案 → 設定 FFmpeg／重新讀取影片資訊…**」重新讀取。
3. **無法啟動 `whisper-cli.exe` 或閃退（Windows）**：請確認壓縮包內的所有 `.dll` 皆與 `whisper-cli.exe` 位於同一資料夾；若下載 CUDA 版但本機無相容 NVIDIA 驅動，請改用 CPU 版 `whisper-bin-x64.zip`。
4. **抽出聲音失敗**：請確認來源影片確實包含可解碼音軌（純影像無音訊檔案無法進行語音辨識）。
5. **中文繁體轉換說明**：於 Windows 選擇「中文（繁體）」時，程式會於辨識完成後自動將文字轉為繁體中文，少數一對多異體字仍建議播放微調。
