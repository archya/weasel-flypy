【小狼毫】輸入法
================

基於 中州韻輸入法引擎／Rime Input Method Engine 等開源技術

式恕堂 版權所無

> ### 這是個人定製分支 · Personal fork
>
> 基於上游 [rime/weasel](https://github.com/rime/weasel) 的 `develop` 分支，按個人使用習慣做了源碼與配置兩層改動。
> Rime 方案、碼表與部署文檔見 **[`rime-config/`](rime-config/README.md)**。

## 本版新增功能

> **🅟 源碼級** —— 需自行編譯（`build.bat weasel`），改變輸入法本體行為
> **🅒 配置級** —— `rime-config/` 內的 Rime 配置，複製到 `%AppData%\Rime` 即生效
>
> 編號按實現順序。全部 21 項的實現原理、邊界與回滾方法見
> [`rime-config/docs/weasel_repro_setup.md`](rime-config/docs/weasel_repro_setup.md)。

| # | 功能 | 層級 | 怎麼用 / 效果 | 來源 |
|:--:|---|:--:|---|---|
| 1 | 構建流程整理 | 🅟 | 統一源碼行尾、重整 Boost 檢測與構建流程。`build.bat weasel` 只編譯 Weasel 本體，不動 librime／data（需 `BOOST_ROOT` 指向 Boost 目錄） | `e879ab3` |
| 2 | 打字統計 | 🅟 | 托盤菜單「輸入統計」查看今日匯總：總錄入字數、漢字／英文／數字／標點／其他五類、淨錄入與更正字數、最快速度（全部／僅漢字）、時段峰值。每 30 秒與服務退出前落盤至 `weasel_stats.json`，按日留存，全程不聯網 | `687e7e9` |
| 3 | 資訊彈窗自動置前 | 🅟 | 彈窗在獨立執行緒顯示並臨時附加前台執行緒輸入佇列，自動獲得焦點，不需去工作列點出來；菜單回調立即返回，不阻塞 IPC，避免輸入卡頓 | `687e7e9` |
| 4 | 徹底禁用網絡與自動更新 | 🅟 | 移除 WinSparkle 的初始化、排程檢查與清理；手動「檢查更新」只彈出「網絡功能已禁用」提示，不再發起任何網絡請求 | `687e7e9` |
| 5 | Alt+反引號鍵 撤回上屏 | 🅟 | 刪除上一次上屏的文字（← 鍵 N 次定位 + Delete N 次前向刪除）。記錄最近 200 次上屏；前台視窗執行緒與記錄時不一致則拒絕撤回，防止誤刪其它程式的內容 | `687e7e9` |
| 6 | 全局中英切換熱鍵（初版） | 🅟 | `Ctrl+Alt+/` 在無焦點時亦可切換中英。**已被第 9 項取代**，該組合鍵現已釋放給其它程式 | `8280836` |
| 7 | 全局中英狀態一致性 | 🅟 | 切換時用 `get_status` 即時查詢存活會話（不能讀按鍵快照，否則只會單向切）；會話不存在時回落上次快取；新建會話繼承全局狀態。需配合 `weasel.yaml` 的 `global_ascii: true` | `644dcef` `33e8863` |
| 8 | 狀態提示圖標即時刷新 | 🅟 | 面板是分層視窗，「顯示」不等於「重繪」。候選不變、僅中英狀態改變時補一次顯式刷新，圖標不再停在切換前的樣子 | `5dffd76` `49b300b` |
| 9 | 單擊 Ctrl 全局中英切換 | 🅟 | 以 Raw Input 監聽：按下後 1000 ms 內鬆開、期間無其它按鍵、按下時無其它修飾鍵 → 判定為單擊並全局切換。不吞鍵、不給輸入路徑加延遲，無焦點亦可用。代價：原「點 Ctrl 上屏當前編碼」的語義不再保留 | `b0eee33` `7a2b03c` |
| 10 | 撤回前自動清空候選框 | 🅟 | 有候選框時先注入 Esc（走 TSF 正常鏈路清空 composition）再撤回；無候選框時行為與原版一致，不注入無謂的 Esc | `c60aa56` |
| 11 | 小鶴音形方案 | 🅒 | `table_translator` 形碼引擎 + 1.1 MB 碼表，四碼上限 | `xiaohe_yinxing.schema.yaml` |
| 12 | 四碼唯一自動上屏 | 🅒 | 編碼滿 4 碼且候選唯一時直接上屏，無需空格。真重碼（約 6.3%）仍按設計需選詞 | `speller/auto_select` |
| 13 | 關閉聯想與臨時造詞 | 🅒 | 候選嚴格只來自碼表現成詞條，不再現場拼詞；同時從源頭根除候選註釋裏的「☯」 | `translator/enable_sentence` |
| 14 | Ctrl+/ 上下文熱鍵 | 🅒 | 有候選時選首個上屏，無候選時吞掉該組合鍵 | `key_binder` |
| 15 | 分號／引號選詞 | 🅒 | 有候選時 `;` 選第 2 個、`'` 選第 3 個 | `key_binder` |
| 16 | 標點定製 | 🅒 | 反引號鍵 → `·`，`/` 與 `\` → `、`（半形與全形各一份） | `punctuator` |
| 17 | 候選窗內聯預編輯 | 🅒 | `style/inline_preedit: true`，根治 LibreOffice Writer 等 CUAS 應用裏候選窗錯位（首鍵落右上、換行凍在行首） | `style/inline_preedit` |
| 18 | 候選窗外觀 | 🅒 | 橫排、字號 14、行距與字距歸零、`dota_2` 配色 | `weasel.custom.yaml` |
| 19 | 撤回時連帶刪除剛輸入的空格 | 🅟 | 上屏後緊接著輸入的空格（半角透傳或全角 U+3000）與該次上屏一起撤回，不再只刪掉詞的尾巴留下詞頭；空格後又輸入過其它字元、或切換視窗，則退回原行為 | `5531c9b` |
| 20 | 托盤刪除指定時段輸入統計 | 🅟 | 菜單「輸入統計」→「刪除指定時段資料…」：先輸入日期（YYYY-MM-DD，也接受 2026/12/5、20261205、12-05），再輸入起止小時（0~23，含首尾，留空=全時段，倒序自動交換）。今日按小時段刪除，五類字數按佔比扣減、總量守恆，可選同時清零當日最快速度；歷史日只有日級聚合，整日刪除。刪除立即落盤並彈窗顯示結果（日期無記錄時列出最近 5 個有記錄的日期） | `290299d` `ffc67fe` `5e6ba1a` `fe545f6` |
| 21 | Ctrl+Alt+H 撤換 | 🅟 | 先撤回上一次上屏，再直接上屏另一候選：空格一選→二選、分號二選→一選、標點一選→二選+同符號；四碼唯一自動上屏／無第二候選時只撤回。變數消費即清，替換上屏按新文字長度重新壓入撤回棧（Alt+` 可準確撤回，不支援連按）；一次上屏僅響應一次撤換，之後熱鍵完全不動作，不會連撤更早的上屏；熱鍵鬆手後生效，避免撤回鍵與物理 Ctrl+Alt 合成系統 SAS | `3b8a6c9` `df03c31` `085db0e` `6078050` `8395c4b` `762d934`（2026-12-12 用戶實測通過） |

**已知取捨**：單擊 Ctrl 接管中英切換後，`commit_code`（點 Ctrl 上屏當前編碼）語義不再保留；
`Ctrl+Alt+/` 已釋放；關閉聯想後詞庫覆蓋度即為候選範圍。

[![Download](https://img.shields.io/github/v/release/rime/weasel)](https://github.com/rime/weasel/releases/latest)
[![Build status](https://github.com/rime/weasel/actions/workflows/commit-ci.yml/badge.svg)](https://github.com/rime/weasel/actions/workflows/commit-ci.yml)
[![GitHub Tag](https://img.shields.io/github/tag/rime/weasel.svg)](https://github.com/rime/weasel)

授權條款：GPLv3

項目主頁：https://rime.im

您可能還需要 RIME 用於其他操作系統的發行版：

  * ibus-rime、fcitx5-rime 或 fcitx-rime 用於 Linux
  * 【鼠鬚管】用於 macOS （64位）

安裝輸入法
----------

本品適用於 Windows 8.1 ~ Windows 11

初次安裝時，安裝程序將顯示「安裝選項」對話框。

若要將【小狼毫】註冊到繁體中文（臺灣）鍵盤佈局，請在「輸入語言」欄選擇「中文（臺灣）」，再點擊「安裝」按鈕。

安裝完成後，仍可由開始菜單打開「安裝選項」更改輸入語言。

使用輸入法
----------

選取輸入法指示器菜單裏的【中】字樣圖標，開始用小狼毫寫字。

可通過快捷鍵 <kbd>Ctrl+`</kbd> 或 <kbd>F4</kbd> 呼出方案選單、切換輸入方式。

定製輸入法
----------

通過 開始菜單 » 小狼毫輸入法 訪問設定工具及常用位置。

用戶詞庫、配置文件位於 `%AppData%\Rime`，可通過菜單中的「用戶文件夾」打開。高水平玩家調教 Rime 輸入法常會用到。

修改詞庫、配置文件後，須「重新部署」方可生效。

定製 Rime 的方法，請參考 Wiki [《定製指南》](https://github.com/rime/home/wiki/CustomizationGuide)。如需定製 Weasel 獨有的樣式和行為，請參考本倉庫 [Wiki 頁面](https://github.com/rime/weasel/wiki)。

致謝
----

### 輸入方案設計：

  * 【朙月拼音】系列及【八股文】詞典
    - 部分數據來源於 CC-CEDICT、Android 拼音、新酷音、opencc 等開源項目
    - 維護者：佛振、瑾昀
  * 【注音／地球拼音】
    - 維護者：佛振、瑾昀
  * 【倉頡五代】
    - 發明人：朱邦復先生
    - 碼表源自 www.chinesecj.com
    - 構詞碼表作者：惜緣

  【五笔】【粵拼】【上海／蘇州吳語】【中古漢語拼音】【國際音標】等衆多方案
  不再以安裝包預裝形式提供。可由 <https://github.com/rime/plum> 下載安裝。

### 程序設計：

  * [佛振](https://github.com/lotem)
  * [鄒旭](https://github.com/zouxu09)
  * [Xiangyan Sun](https://github.com/wishstudio)
  * [Prcuvu](https://github.com/Prcuvu)
  * [nameoverflow](https://github.com/nameoverflow)
  * [fxliang](https://github.com/fxliang)
  * [Azuk 443](https://github.com/determ1ne)

  查看更多 [代碼貢獻者](https://github.com/rime/weasel/graphs/contributors)

### 美術：

  * 圖標設計／[Patricivs](https://github.com/Patricivs)
  * 配色方案／Aben、P1461、Patricivs、skoj、佛振、五磅兔

### 本品引用了以下開源軟件：

  * [Boost C++ Libraries](http://www.boost.org/) (Boost Software License)
  * [curl](https://curl.haxx.se/) (MIT/X derivate license)
  * [google-glog](https://github.com/google/glog) (BSD 3-Clause License)
  * [Google Test](https://github.com/google/googletest) (BSD 3-Clause License)
  * [LevelDB](https://github.com/google/leveldb) (BSD 3-Clause License)
  * [librime](https://github.com/rime/librime) (BSD 3-Clause License)
  * [marisa-trie](https://github.com/s-yata/marisa-trie) (BSD 2-Clause License, LGPL 2.1)
  * [OpenCC / 開放中文轉換](https://github.com/BYVoid/OpenCC) (Apache License 2.0)
  * [plum](https://github.com/rime/plum) (GNU Lesser General Public License v3.0)
  * [WinSparkle](https://github.com/vslavik/winsparkle) (MIT License)
  * [yaml-cpp](https://github.com/jbeder/yaml-cpp) (MIT License)
  * [7-Zip](https://www.7-zip.org) (GNU LGPLv2.1+ with unRAR restriction)

問題與反饋
----------

發現程序有 bug，請到 GitHub 反饋
<https://github.com/rime/weasel/issues>

歡迎提交 pull request
<https://github.com/rime/weasel/pulls>

Rime 輸入法（不限於 Windows 平臺）功能、使用方法與配置相關的問題，請反饋到
<https://github.com/rime/home/issues>

聯繫方式
--------

技術交流，歡迎光臨 [Rime 代碼之家](https://github.com/rime/home)，或致信 Rime 開發者 <rimeime@gmail.com>

謝謝！
