# 儲存庫與本地清理紀錄

保留 v1.5.0-beta 版本號及全部七個既有 Tag 名稱，未建立新 Tag。
歷史清理使用 git-filter-repo 精確路徑清單；九個 Commit 逐一比對 Git tree，除 443 個指定影片、建置產物及 IDE 路徑外，所有 blob 與檔案模式完全相同。未發現簽署 Commit 或 Tag。

目前文件移至 docs/，舊開發文件移至 docs/archive/；兩張 GUI 圖片位元組相同，保留 docs/gui-remake.png。所有原始碼、版本檔、tests/、測試影片與 SRT 及兩份專題 PDF 保留。使用者 sample.srt 修改保留於工作目錄，未納入清理 Commit。

外部完整備份：`C:/Users/jajin/Desktop/SubtitleStudio-cleanup-backup-20261221/`，包含 original/、all-history.bundle、精確移除清單、Commit/Ref 對照與獨立 rewrite.git。原本示範影片已不在本地工作目錄；其內容仍可從備份 Git bundle 還原。

本地確認為可重新產生的建置檔案已實際刪除；`SubtitleStudio/debug/SubtitleStudio.exe` 因系統拒絕存取暫留。未強制終止使用者程式。使用者已確認重寫 GitHub main 與全部七個既有 Tags；以明確舊值的 force-with-lease 及 atomic 推送，再同步本地 refs，保留未提交修改。

依要求未執行編譯、CTest、GUI 或功能測試；只執行備份 SHA-256 核對、Git tree 比對、refs 數量及 git fsck 完整性檢查。
