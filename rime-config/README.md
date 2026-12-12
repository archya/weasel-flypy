# rime-config — 小鹤音形 · 小狼毫（Weasel）个人配置备份

本目录是一套在 Windows 上长期自用的 Rime 输入法配置：**小狼毫（Weasel）+ 小鹤音形方案**。
包含全部用户配置、方案定义、码表，以及配套的部署说明与验收脚本。

配套的**源码改动**（单击 Ctrl 全局中英切换、Alt+` 撤回、状态图标刷新等）在本仓库父目录，
见 [仓库首页](https://github.com/archya/weasel-flypy) 与 [`docs/weasel_repro_setup.md`](docs/weasel_repro_setup.md)。

---

## 一、快速部署（换机 / 重装）

1. 安装 [小狼毫 Weasel](https://github.com/rime/weasel/releases) —— 本项目基于 **0.17.4**（librime 1.13.1）
2. 把**本目录下的 10 个 `.yaml` 文件**复制到 Rime 用户目录：

   ```
   %AppData%\Rime
   ```

   （即 `C:\Users\<你的用户名>\AppData\Roaming\Rime`。注意 `%AppData%` 本身已是 Roaming 层，不要再加一层 `Roaming`。）

3. 托盘图标右键 → **重新部署**
4. 部署完成后**退出一次 WeaselServer**（任务管理器结束进程，或命令行 `WeaselServer.exe /q`），
   让 TSF 重新拉起。**改方案配置后必须重启服务才生效**——librime 的 `ConfigComponent`
   有 schema 缓存，重新部署只重建 `build/` 副本，不会让运行中的服务重载。

> ⚠️ **不要复制 `build/` 目录**。它存放的是部署时由上面这些 yaml 编译生成二进制副本
> （`.table.bin` / `.prism.bin` / `weasel.yaml`），让程序自己生成即可，本仓库也不收录它。
>
> ⚠️ 运行时真正加载的是 `%AppData%\Rime\build\weasel.yaml`，**不是**你编辑的 `weasel.yaml`。
> 改外观要么改 `build/` 那份，要么改源文件后从设置界面"应用"一次同步进 `build/`。

---

## 二、文件说明

| 文件 | 作用 | 关键点 |
|---|---|---|
| `xiaohe_yinxing.schema.yaml` | 小鹤音形方案定义 | `table_translator` 形码引擎；`auto_select: true` 四码唯一自动上屏；`enable_sentence: false` 关闭联想造词 |
| `xiaohe_yinxing.dict.yaml` | 小鹤音形码表（1.1 MB） | `词语<Tab>编码` 格式，`sort: by_weight`。来源见[第五节](#五码表来源与授权) |
| `default.custom.yaml` | 全局 patch | 按键绑定、标点、`ascii_composer/switch_key`、方案列表 |
| `weasel.yaml` | 小狼毫外观与行为 | `global_ascii: true`、`inline_preedit: true`、配色方案集 |
| `weasel.custom.yaml` | 外观 patch（设置界面生成） | `color_scheme`、字号、横排、间距 |
| `default.yaml` | Rime 预设（随发行版） | 作为基线留存，便于对比 |
| `key_bindings.yaml` | Rime 预设按键表 | 同上 |
| `punctuation.yaml` | 标点表 | 被 punctuator 引用 |
| `symbols.yaml` | 符号表 | 被 punctuator 引用；**列表型节点，不可用 map 覆盖** |
| `user.yaml` | 用户选项状态 | 上次选的方案、简繁状态等，可删 |

子目录：

- `docs/` —— 完整部署与原理文档（推荐先读 `weasel_repro_setup.md`）
- `docs/build-artifacts/` —— 部署后 `build/` 目录的真实副本，排障时用来对照"配置是否真的生效"
- `tools/` —— Python 验收脚本（见第七节）

---

## 三、定制点一览

> 完整 **21 项**功能清单（按实现顺序编号，附提交依据）见[仓库首页 README](https://github.com/archya/weasel-flypy#本版新增功能)。
> 本节按「改哪里」重新组织，便于定位。

### 配置级（本目录即可生效）

| 功能 | 实现位置 | 说明 |
|---|---|---|
| **四码唯一自动上屏** | `schema.yaml` → `speller/auto_select: true` | 配合 `max_code_length: 4`。编码满 4 码且候选唯一时直接上屏，无需空格。真重码（约 6.3%）按设计不自动上屏 |
| **关闭联想与临时造词** | `schema.yaml` → `translator/enable_sentence: false` | 严格只出词库里有的候选，不再现场拼词。这一项同时根治了候选注释里出现「☯」的问题（详见 `docs/weasel_repro_setup.md` §十一） |
| **Ctrl+/ 上下文热键** | `default.custom.yaml` → `key_binder/bindings` | 有候选时选首个上屏，无候选时吞键。哑键用 `F13`——`KeyEvent::Parse` 不认识的键名会**静默丢弃整条绑定**，不能用 `VoidSymbol` |
| **分号／引号选第 2、3 候选** | `default.custom.yaml` → `key_binder/bindings` | `{accept: semicolon, send: 2, when: has_menu}`、`{accept: apostrophe, send: 3, when: has_menu}`。形码输入时手不离主键区即可选词 |
| **关闭 Shift 中英切换** | `default.custom.yaml` → `ascii_composer/switch_key` | `Shift_L/R: noop`，改由全局「单击 Ctrl」接管 |
| **标点定制** | `default.custom.yaml` → `punctuator` | `` ` `` → `·`、`/` 与 `\` → `、`。**标量只能覆盖标量**：写成 `` { commit: "·" } `` 这类 map 会与预设 `symbols.yaml` 的列表节点冲突，报 `copy on write failed; incompatible node type` |
| **候选窗内联预编辑** | `weasel.yaml` → `style/inline_preedit: true` | 根治 LibreOffice Writer 等 CUAS 应用里候选窗错位（首键落右上、换行冻行首） |
| **候选窗外观** | `weasel.custom.yaml` | 横排、字号 14、行距与字距归零、`dota_2` 配色 |

### 源码级（父目录 C++ 改动，需自行编译）

| 功能 | 主要文件 | 说明 |
|---|---|---|
| **构建流程整理** | `build.bat` | 统一源码行尾、重整 Boost 检测与构建流程。`build.bat weasel` 只编译本仓库，不动 librime／data；需 `BOOST_ROOT` 指向 Boost 目录 |
| **单击 Ctrl 全局中英切换** | `WeaselServer/WeaselServerApp.cpp` | Raw Input `RIDEV_INPUTSINK` 监听：1000 ms 内按下并松开、期间无其它键、按下时无其它修饰键 → 判定为单击。经命名管道广播到所有会话。**必须配套 `switch_key` 的 `Control_L/R: noop`**，否则双触发 |
| **全局状态一致性** | `RimeWithWeasel/RimeWithWeasel.cpp` + `weasel.yaml` → `global_ascii: true` | 切换时用 `get_status` 实时查询存活会话；会话不存在时回落缓存；新建会话继承全局状态。让「无焦点也能切」与「各文本框状态一致」同时成立 |
| **Alt+\` 撤回** | `WeaselUndo/WeaselUndo.h` + `RimeWithWeasel/RimeWithWeasel.cpp` | 记录最近 200 次上屏（字符数 + 窗口线程）；前台线程不一致则拒绝撤回。有候选框时先注入 Esc 清空候选（走 TSF 正常链路）再执行撤回；无候选框时行为与原生一致。**上屏后紧接着输入的空格（含全角 U+3000）会与该次上屏一起删除**，避免撤回后留下词头；空格后又输入过其它字符、或换了窗口，则退回原行为 |
| **Ctrl+Alt+H 撤换** | `WeaselUndo/WeaselUndo.h` + `RimeWithWeasel/RimeWithWeasel.cpp` + `WeaselServer/WeaselServerApp.cpp` | 热键先撤回上一次上屏，再把「另一候选」以 `commit=` 上屏。每次上屏前按键前的候选 0/1 快照与 `commit.text` 比对算出变量：一选→二选、二选→一选、一选+标点→二选+同标点；其余（四码唯一自动上屏、纯标点、其它候选、鼠标点候选）→空。变量为空时只撤回、零额外按键；变量消费即清，替换上屏按新文本长度重新压入撤回栈（`Alt+\`` 可按新长度准确撤回），但不再开放撤换机会，故不支持连按；`WeaselUndo::m_swapAvailable` 一次性闸门使**一次上屏只响应一次撤换**，用掉后热键完全不动作（不会继续撤回更早的上屏项），`Alt+\`` 普通撤回也会作废机会，下一次上屏才重置。上屏通道复用候选点击的 `VK_SELECT` 探针（`_Respond` → TSF `Committer` → `DoEditSession`）。热键触发后等 Ctrl/Alt **物理松开**才执行撤回（20ms 轮询、3s 超时放弃），避免撤回键 `VK_DELETE` 与物理 Ctrl+Alt 合成系统 SAS（Ctrl+Alt+Del） |
| **状态图标即时刷新** | `WeaselUI/WeaselPanel.cpp` + `RimeWithWeasel/RimeWithWeasel.cpp` | 面板是分层窗口，「显示」不等于「重绘」。只变状态、候选不变的提示（中/英、简/繁）必须显式走一次 `UI::Refresh()` |
| **打字统计** | `WeaselStats/WeaselStats.h` | 托盘点开看今日汇总：五类字数、净录入与更正、最快速度、时段峰值。30 秒定时与退出前落盘 `weasel_stats.json`（含按日 history），纯本地不联网 |
| **弹窗自动置前** | `WeaselServer/WeaselServerApp.h` → `ShowInfoBoxInForeground` | detached 线程 + `AttachThreadInput`，弹窗自动获得焦点，不必去任务栏点出来；回调立即返回，不阻塞 IPC |
| **禁用网络与自动更新** | `WeaselServer/WeaselServerApp.cpp` | 移除 WinSparkle 初始化／检查／清理；「检查更新」只弹出「网络功能已禁用」提示，不发起任何网络请求 |

---

## 四、已知取舍

- 单击 Ctrl 接管中英切换后，**原先"点 Ctrl 上屏当前编码"（`commit_code`）的语义不再保留**。这是功能设计的必然结果，不是 bug。
- `Ctrl+Alt+/` 已释放给其它程序使用。
- 关闭 `enable_sentence` 后，词库里没有的组合**不会**被现场拼出来——这正是需求要的，但意味着词库覆盖度决定了一切。
- 四码唯一自动上屏对**真重码**无效（约 3622/57838 个四码编码存在重码），这些仍需手动选词。

---

## 五、码表来源与授权

`xiaohe_yinxing.dict.yaml` 由**用户从「小鹤音形」官方工具导出的码表转换而来**，格式由
`编码<Tab>词语` 调换为 Rime 的 `词语<Tab>编码`，并附加了词频权重。

- **码表与「小鹤音形」输入方案的知识产权归原作者（小鹤 / flypy）所有**，本仓库作者不对码表主张任何权利。
- 本仓库仅将其作为**个人配置备份**公开存档，**不作任何商业用途**。
- 如需在其它场合使用该输入方案，请前往官方渠道获取并遵守其授权条款。
- 本仓库的**源代码部分**（Weasel 及其衍生改动）遵循上游的 **GPLv3**。

若原作者认为此处公开存档不妥，请提 Issue，我会立即移除码表文件。

---

## 六、排障速查

| 现象 | 首先检查 |
|---|---|
| 改了配置没反应 | ① 是否重新部署？② **是否重启了 WeaselServer 服务**？③ 运行时加载的是 `build/` 副本 |
| 单击 Ctrl 不能切中英 | ① `default.custom.yaml` 里 `Control_L/R` 是否为 `noop`？② 配套源码是否编译并部署？③ 服务启动后首次部署期间会静默忽略切换，等 1–2 秒 |
| 中英切换了但图标不变 | 属已知问题，需配套源码改动（父目录 `WeaselUI` + `RimeWithWeasel`） |
| 候选窗里有「☯」 | `translator/enable_sentence` 必须为 `false`（不是靠隐藏注释颜色——那是错旋钮） |
| 部署报 `incompatible node type` | `punctuator` 里用 map 覆盖了列表型节点。改成纯标量 |
| 候选窗在 LibreOffice 里错位 | `style/inline_preedit` 是否为 `true`（改 `build/weasel.yaml`） |

更详细的根因分析见 [`docs/weasel_repro_setup.md`](docs/weasel_repro_setup.md) 与
[`docs/weasel_settings_snapshot.md`](docs/weasel_settings_snapshot.md)。

---

## 七、验收脚本

`tools/` 下是开发期用来做客观验收的 Python 脚本（Windows，需 `pip install pywin32` 等）：

| 脚本 | 用途 |
|---|---|
| `verify_auto_select.py` | 离线跑 librime（`rime.dll` + `rime_get_api`）验证四码自动上屏，不碰 TSF/服务 |
| `verify_single_ctrl.py` | 验证单击 Ctrl 判定：三次严格交替、Ctrl+A / 长按 1.4s / Ctrl+Shift 不误触 |
| `verify_undo_candidates.py` | 验证有候选框时 Alt+\` 先注入 Esc 清空、无候选框时不注入 |
| `verify_panel_icon_cli.py` / `verify_panel_icon_hotkey.py` | 用屏幕 DC BitBlt 抓面板像素，验证中/英图标是否真的重绘（`PrintWindow` 对分层窗口无效） |
| `probe_rawinput_availability.py` | 探测 Raw Input 在 message-only 窗口上是否可用 |

> 验收 Weasel 有几个固定的坑：服务启动时会先跑一次部署（期间切换被忽略）；glog 有 30 秒缓冲
> 不能当实时判据；`display_tray_icon: false` 时托盘图标不可作判据。详见文档。
