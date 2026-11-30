# 小狼毫（Weasel）最新设置快照

> 快照刷新：**2026-11-30（同日两轮）**（上一版 2026-11-24）：① `speller/auto_select: true` 四码唯一自动上屏（§十）；② **`translator/enable_sentence: false` 等 5 项关闭临时造词/联想/词库自动收录，从源头消除太极 ☯**（§十一）。
> 2026-11-29 那轮是**纯源码**（Alt+` 撤回先清候选框，提交 `c60aa56`），未动配置；11-30 两轮都改了源方案并重新部署，故 `xiaohe_yinxing.schema.yaml`、`xiaohe_yinxing.build.schema.yaml` 与 `换机最小文件集/` 共 3 份各刷新两次。详见 `weasel_repro_setup.md` §十、§十一。
> 本目录保存用户级 Rime/Weasel 当前**全部生效配置**，用于备份与换机。配套说明见 `weasel_repro_setup.md`。

## 一、历次刷新补进了什么（旧快照缺失）

| 改动 | 落在哪个快照文件 | 关键值 |
|---|---|---|
| 中英状态全域一致 | `weasel.user.yaml` / `weasel.build.yaml` | `global_ascii: true` |
| 引擎内不再处理 Ctrl 中英切换 | `default.user.yaml`（即 `default.custom.yaml`） | `ascii_composer/switch_key/Control_L、Control_R: noop` |
| Ctrl+/ 上下文热键 | `default.user.yaml` + 方案编译副本 | `key_binder/bindings`：`Control+slash` → `has_menu` 发 `1`、`always` 发 `F13`（哑键吞键） |
| `` ` ``/`~` 直上屏且不报合并错 | `xiaohe_yinxing.schema.yaml` | `punctuator/half_shape` 里 `` "`": "·" `` / `"~": "~"` —— **纯字符串**（不能写成 `{commit: X}`） |
| 全局「单击 Ctrl」 | **源码**（不在快照内） | `WeaselServerApp.cpp`，见第四节 |
| **四码唯一自动上屏**（11-30） | `xiaohe_yinxing.schema.yaml` + `xiaohe_yinxing.build.schema.yaml` | `speller/auto_select: true`（配合 `max_code_length: 4`）；改后须部署重建 build 副本并重启服务 |
| **彻底取消临时造词/现拼**（11-30 第二轮） | `xiaohe_yinxing.schema.yaml` + `xiaohe_yinxing.build.schema.yaml` | `translator/enable_sentence: false`（本轮实际改动）；`enable_completion` / `enable_encoder` / `enable_user_dict` 三项早已为 `false`；另显式锁定 `contextual_suggestions: false`、`sentence_over_completion: false`。候选严格只来自词库精确匹配，**与配色无关** |

## 二、关键结论

1. **太极标（☯）已从源头取消（11-30 第二轮，现行方案）**：☯ 是 librime 给「现场拼出的候选」附的 `comment`（`kUnitySymbol = " ☯ "`），两处来源 —— `TableTranslation::Peek` 的 `is_constructed`（自动编码造词，需 `enable_encoder`）与 `SentenceTranslation::PrepareSentence` 的 `MakeSentence`（自动组句，需 `enable_sentence`）。**关掉 `enable_sentence: false`（外加已关的 `enable_encoder` / `enable_user_dict`），这类候选根本不再产生**，与配色、布局、客户端位数无关，所有配色一律不再出现太极。
   - 09-01 的旧做法「把生效配色的注释色设透明」只是**藏图案**：11-30 实测切到 `dota_2`（`comment_text_color: 0x5c758f` 不透明）太极复发、切回 `brisk` 又消失。它现在只影响「是否隐藏形码提示等其它注释」，**不要再当作主方案**。
   - 副作用（需求本身）：词库里没有对应编码的词，现在完全没有候选，不再现拼一个带 ☯ 的句子。

2. **⚠️ 运行时真正读取的样式文件是 `build/weasel.yaml`，不是 `weasel.yaml`**（启动日志：`loading config file '...\AppData\Rime\build\weasel.yaml'`）。`build/weasel.yaml` 是设置界面「应用」时生成的**编译副本**。
   - 改样式必须落到 `build/` 那份；只改源文件不会生效。
   - 若以后用设置界面改外观并「应用」，会重新生成 `build/weasel.yaml` 覆盖手改内容 → 治本做法：改 `weasel.yaml` 后经界面「应用」一次。

3. **生效配色是 `brisk` 而非 `aqua`**：`weasel.custom.yaml` 的 patch 把 `style/color_scheme` 覆盖为 `brisk`。透明注释色加在 `brisk` 块 —— 这套做法只对 `brisk` 有效（换配色复发），太极的彻底解法见第 1 条。

4. **`ascii_composer` 的配置来源**：`AsciiComposer::LoadConfig()` 先读**方案自身 config**（你的方案里没有这段），回退到名字为 **"default"** 的配置，也就是运行时读的 `build/default.yaml`。所以 Ctrl→`noop` 必须落在 `default.yaml`（源 `default.custom.yaml` + `build/` 副本两处）。

5. **`key_binder` 的生效处是方案编译副本** `build/<方案>.schema.yaml`（不是 `build/default.yaml`）——改 `default.custom.yaml` 后必须**重新部署**才重建。

6. **属性合并规则**：`punctuator` 覆盖项必须与预设 `symbols.yaml` 的**节点类型**一致 —— map 只能覆盖 map，标量可以覆盖标量或列表。`` "`": { commit: "·" } `` 覆盖列表会报 `incompatible node type` 并级联 5 条错误。

7. **`speller/auto_select` 与 `max_code_length` 是一对**：`auto_select_pattern` 留空时，`AutoSelectUniqueCandidate` 用 `reached_max_code_length(cand, 4)` 判定"候选编码达到 4 码"，且要求菜单只有 1 个候选。真正 commit 依赖 `processors` 里的 `express_editor`（`_auto_commit = true` → `OnSelect → Commit`）；换成 `fluid_editor` 就只会确认、不上屏。改方案配置后 `WeaselDeployer.exe /deploy` 只重建 `build/` 副本，**运行中的服务不会自动重载**（`OnNotify` 不处理 `deploy`），必须重启。
## 三、文件清单（本目录）

8. **「临时造词」与「词库自动收录」的开关全在方案 `translator` 段**：`enable_sentence`（临时组句/现拼）、`enable_encoder`（自动编码造词）、`enable_completion`（编码补全联想）、`enable_user_dict`（写用户词典/调频）。`enable_user_dict: false` 会让 `UserDictionaryComponent::Create` 直接返回 NULL，于是 `Memorize` 首行退出、`encoder_` 不创建 —— 实证 `xiaohe_yinxing.userdb/*.ldb` 停在 08-31。另两条可能产生联想候选的 `contextual_suggestions` / `sentence_over_completion` 在 librime 里默认 `false`，本轮已显式写死防预设变化。改方案配置后必须 `/deploy` + **重启服务**。
| 文件 | 说明 | 是否运行时加载 |
|---|---|---|
| `weasel.build.yaml` | **运行时实际加载的样式**（来自 `Rime\build\weasel.yaml`） | ✅ 是 |
| `weasel.user.yaml` | 用户可编辑样式源（`Rime\weasel.yaml`） | 经「应用」后生成 build |
| `weasel.custom.yaml` | 设置界面生成的 patch（`color_scheme: brisk` 等） | ✅ 是（patch 叠加） |
| `default.user.yaml` | `Rime\default.custom.yaml`（全局按键 + 方案列表 + Ctrl `noop`） | 重新部署后进 build |
| `xiaohe_yinxing.schema.yaml` | 当前激活方案**源文件**（含 `speller/auto_select: true` 与 `translator/enable_sentence: false` 等） | 重新部署后进 build |
| `xiaohe_yinxing.build.schema.yaml` | 方案**编译副本**（引擎真正读的那份；由部署生成） | ✅ 是 |

> 另有 `换机最小文件集/`：换机时只需搬这 5 个文件（含 1.1MB 码表），已在本次刷新中同步为最新。

## 四、源码级改动（不在快照里，换机需重新编译）

| 功能 | 位置 | 说明 |
|---|---|---|
| 全局「单击 Ctrl」中英切换 | `WeaselServer/WeaselServerApp.cpp` | Raw Input `RIDEV_INPUTSINK` + 单击判定（1000ms 内松开、期间无其它键、无其它修饰键）→ 命名管道 → `ToggleGlobalAsciiMode` |
| 全局 ascii 缓存与广播 | `RimeWithWeasel/RimeWithWeasel.cpp` | `m_global_ascii_last`；`get_status` 实时查询；`_UpdateUI` 在校验「ctx 未变但 ascii 变了」时补一次 `UI::Refresh()` |
| 无输入上下文处面板重绘 | `WeaselUI/WeaselPanel.cpp` | `Refresh()` 的重绘条件加入 `m_status.ascii_mode != m_oascii` |
| **Alt+` 撤回先清候选框**（11-29，`c60aa56`） | `WeaselServer/WeaselServerApp.cpp` + `WeaselUndo/WeaselUndo.h` | 按前台进程枚举可见小狼毫面板判定有无候选框；有则在同一批 `SendInput` 里先中和修饰键、注入 Esc 清候选框，再 `←`×N + `Delete`×N 撤回；无则原行为不变 |
| 撤回 / 输入统计 / 禁更新 / 托盘获焦 | 同上各模块 | 早前改动，见 `weasel_repro_setup.md` |

编译与部署：`unset HTTPS_PROXY https_proxy HTTP_PROXY http_proxy NO_PROXY no_proxy` 后 `cmd //c "build.bat weasel"`；配置改动用 `output\WeaselDeployer.exe /deploy`（命令行可用）。

## 五、恢复 / 换机步骤

1. 关闭小狼毫（托盘退出）。
2. 把本目录（或 `换机最小文件集/`）的文件复制到 `%AppData%\Rime\`（同名覆盖）。
3. 运行 `WeaselDeployer.exe /deploy` 重建 `build/` 下的编译副本；若只改了样式，重启小狼毫即可。
4. 需要源码级功能时，重新编译 `weasel/` 并让 TSF 拉起新的 `WeaselServer.exe`。
5. 若太极重现：**先查源头** —— `build/xiaohe_yinxing.schema.yaml` 的 `enable_sentence` / `enable_encoder` / `enable_user_dict` 是否为 `false`（部署没重建或没重启服务都会让旧值生效）；再查是否被设置界面「应用」覆盖了 `build/weasel.yaml` 的 `brisk` 透明注释色（那只是治标）。
6. 若中英切换"切两次＝没切"：检查 `default.yaml` 里 `ascii_composer/switch_key` 的 Ctrl 是否被改回 `commit_code`（应为 `noop`）。
7. 若四码不自动上屏：先确认 `build/xiaohe_yinxing.schema.yaml` 里也有 `auto_select: true`（部署没重建就只有源文件有）；再确认已**重启服务**；最后确认该编码是否本身是重码（码表里 3622 个 4 码有多词条，按设计不自动上屏）。
8. 若怀疑词库被自动收录：看 `xiaohe_yinxing.userdb/` 下 `.ldb/.log` 的修改时间是否变化；`enable_user_dict: false` 时应保持不变。
