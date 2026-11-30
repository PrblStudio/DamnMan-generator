# 電鰻發電機 DamnMan Generator

即時修音器（大調／小調自動修音），**一個程式就能在 Discord、遊戲語音和 DAW 裡用**。
主角是一台漏電的電鰻發電機：SPEED 轉得越低，修得越硬，發電機也漏電越兇。

- **獨立程式**（Windows / macOS）：麥克風 → 修音 → 耳機監聽 + 送到 Discord／遊戲
- **VST3 插件**（Windows / macOS）：Ableton Live、FL Studio、Reaper、Cubase 等
- **AU 插件**（macOS）：Logic Pro、GarageBand 等

> 免費開源，授權 AGPL-3.0。本專案與 Antares Auto-Tune 無關。

---

## 下載

到右邊的 **[Releases](../../releases/latest)** 下載最新版：

| 系統 | 檔案 |
|---|---|
| Windows 10 / 11（64 位元） | `DamnMan-Generator-Windows.zip` |
| macOS 11 以上（Apple Silicon / Intel 都可以） | `DamnMan-Generator-macOS.zip` |

## 安裝

### Windows
1. 解壓縮 zip。
2. 雙擊 **`Install-Windows.bat`**，按「是」允許系統管理員權限。它會自動：
   - 把獨立程式裝好，並在桌面建立「電鰻發電機 DamnMan Generator」捷徑
   - 把 VST3 插件複製到 `C:\Program Files\Common Files\VST3`
   - 檢查 VB-Cable，沒裝的話會打開下載頁
3. 第一次執行 exe 時，Windows SmartScreen 可能會跳「Windows 已保護您的電腦」：按「其他資訊」，再按「仍要執行」（程式沒有付費簽章，所以會出現這個提示）。

### macOS
1. 解壓縮 zip。
2. 對 **`Install-Mac.command`** 按右鍵 →「打開」→ 再按一次「打開」，輸入電腦密碼。它會自動：
   - 把 DamnMan Generator.app 裝到「應用程式」
   - 把 AU / VST3 插件裝到 `~/Library/Audio/Plug-Ins`
   - 檢查 BlackHole，沒裝的話會打開下載頁
3. 第一次開啟程式時請允許「麥克風」權限。

---

## 在 Discord／遊戲裡使用（獨立程式）

### 1. 安裝虛擬音效線（只需要一次）

**Windows：VB-Cable**
1. 到 https://vb-audio.com/Cable/ 下載 VBCABLE_Driver_Pack，解壓縮。
2. 對 `VBCABLE_Setup_x64.exe` 按右鍵 →「以系統管理員身分執行」→ 按 Install Driver。
3. 裝完重新開機。
4. 程式抓不到 VB-Cable 時：到 Windows 設定 → 系統 → 音效 → 所有音效裝置，確認「CABLE Input」和「CABLE Output」都沒有被停用。

**macOS：BlackHole**
到 https://existential.audio/blackhole/ 下載安裝 **BlackHole 2ch**，裝完重新開機。

### 2. 電鰻發電機的設定（控制列最右邊）

| 插孔 | 選什麼 |
|---|---|
| 麥克風 | 有錄音介面的人（Windows）選「ASIO … 輸入 1」（麥克風插在第幾軌就選第幾個），延遲最低。沒有錄音介面的人選一般的麥克風。 |
| 耳機 | 選你的耳機。用 ASIO 的人選同一個 ASIO 的輸出聲道（Apollo Twin：輸出 1-2 = Monitor，輸出 3-4 = 耳機孔）。**不要選喇叭，會回授。** |
| DISCORD | Windows 選 **CABLE Input**；macOS 選 **BlackHole 2ch** |

有錄音介面的人記得關掉介面的直接監聽（Apollo 在 Console 把麥克風軌的監聽關掉；Focusrite 關 Direct Monitor），否則會同時聽到原聲和修音聲。

### 3. Discord 設定（使用者設定 → 語音與視訊）

| 項目 | 設定 |
|---|---|
| 麥克風（輸入裝置） | Windows：**CABLE Output (VB-Audio Virtual Cable)**（是 CABLE「Output」，不是 Input，很容易選反）<br>macOS：**BlackHole 2ch** |
| 麥克風音量 | 拉滿 |
| 輸入設定檔 | 自訂 |
| 自動調整輸入靈敏度 | 關閉，滑桿放在中間附近（講話時滑桿左邊的音量條要能超過門檻變綠色；講話斷斷續續就把滑桿往左拉） |
| 雜訊抑制 | **標準**。**不要選 Krisp！** Krisp 會把修音後的電音當成雜訊整個濾掉，對方會完全聽不到。 |
| 回音消除 | 關閉 |
| 按鍵發話 | 依個人習慣 |

還是有問題的話，輸入設定檔直接改選「**Studio**」（完全不處理聲音），一定能過。

**遊戲內建語音**：麥克風一樣選 CABLE Output（macOS 選 BlackHole 2ch）。遊戲沒有麥克風選單的話，到系統的音效設定把它設成預設輸入裝置。

---

## 在 DAW 裡使用（插件）

1. 打開 DAW，重新掃描插件，找 **DamnMan Generator**（VST3；Mac 上也有 AU）。
2. 掛在人聲軌效果器的第一格，單聲道、立體聲軌都可以。
3. 調性、大／小調照歌曲設定，SPEED 調硬度。
4. 插件會把延遲回報給 DAW，播放時會自動對齊。錄音時想即時監聽，把 DAW 的緩衝調小。
5. 調性、大小調、SPEED、發電開關都可以寫**自動化**。
6. 插件視窗可以拉大縮小（固定比例）。動畫預設「精簡」，省 CPU；關掉插件視窗就完全不繪圖。

插件版沒有麥克風／耳機／DISCORD 插孔和緩衝選單，這些都由 DAW 和你的錄音介面處理。

---

## 控制列說明

| 控制 | 作用 |
|---|---|
| 調性 | 拖曳或滾輪換調 |
| 大／小 | 大調／小調 |
| SPEED | 越往右（數字越小）修得越硬，0 = 機器人電音 |
| 音準螢幕 | 目前的音、偏差幾 cent、修到哪個音；右上角是模式、緩衝大小和延遲 |
| 麥克風音量／耳機音量 | 輸入增益／監聽音量 |
| 緩衝（只有獨立程式） | 下拉選單選緩衝大小，越小延遲越低；聽到爆音、斷音就選大一格 |
| 發電開關 | 開 = 修音，關 = 原聲。Windows 上 **F9** 是全域快捷鍵（玩遊戲全螢幕時也能按） |
| 動畫 | 完整／精簡／關閉。電腦比較吃力時選精簡或關閉 |
| 紅色警示燈 | 閃爍代表設定有問題，點它看說明 |

偵測到嘯叫（回授）時會自動關閉耳機監聽，確認耳機沒選到喇叭後，轉一下「耳機音量」就會恢復。

### 開很久之後沒聲音？

獨立程式會自己盯著音訊：麥克風／耳機或 DISCORD 輸出停超過約 2 秒，就會自動重新連線，這時紅色警示燈會閃、說明會寫「正在自動重新連線」。通常幾秒內就會恢復。

如果常常發生，多半是 Windows 讓 USB 錄音介面省電休眠，可以把它關掉：

1. 開始 → 搜尋「**編輯電源計劃**」→「**變更進階電源設定**」
2. 展開「**USB 設定**」→「**USB 選擇性暫停設定**」→ 改成「**已停用**」
3. 另外到「裝置管理員」→「通用序列匯流排控制器」→ 每個「USB Root Hub」按右鍵「內容」→「電源管理」→ 取消勾選「**允許電腦關閉這個裝置以節省電源**」

Mac 請到「系統設定 → 電池（或能源）」關掉「可行時讓硬碟進入睡眠」，並避免電腦自動睡眠。

**設定檔位置**（刪掉即可重置）
- Windows：`%APPDATA%\DamnMan Generator`
- macOS：`~/Library/Application Support/DamnMan Generator`

---

## 從原始碼編譯

需要 CMake 3.22+，以及 Visual Studio 2022（Windows）或 Xcode（macOS）。JUCE 會在設定時自動下載。

```bash
cmake -S . -B build
cmake --build build --config Release
```

- Windows 需要 WebView2 SDK（NuGet：`Microsoft.Web.WebView2`），請參考 `.github/workflows/build.yml`。
- ASIO 支援（選用）：下載 Steinberg ASIO SDK，加上 `-DASIO_SDK_DIR=<路徑>`。

每次推到 `main` 都會由 GitHub Actions 自動編譯；`CMakeLists.txt` 裡的版本號第一次出現在 main 時會自動發佈到 Releases。

**發新版只要兩步：**
1. 改 `CMakeLists.txt` 第 4 行的版本號（例如 `VERSION 1.1.1`）
2. 在 `CHANGELOG.md` 最上面加一段 `## v1.1.1`，寫這版改了什麼（會自動變成 Releases 頁的說明；沒寫也能發佈）

合併到 `main` 後約 20 分鐘，Releases 就會出現新版的 Windows 和 macOS 安裝包。

## 授權

AGPL-3.0。使用了 [JUCE](https://juce.com)（AGPLv3）、Steinberg VST3 SDK（MIT）、Steinberg ASIO SDK（GPLv3）。
VST 是 Steinberg Media Technologies GmbH 的商標；ASIO 是 Steinberg 的商標。
