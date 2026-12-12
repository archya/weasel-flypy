# 小狼毫（Weasel）配置复现指南（换机 / 重装用）

> 适用环境：本机 RIME 用户目录 **`%AppData%\Rime`**（即 `C:\Users\<用户名>\AppData\Roaming\Rime`）
> ⚠️ 路径注意：`%AppData%` 本身已是 `...\AppData\Roaming` 这一层，**不要**写成 `%AppData%\Roaming\Rime`（会多一层 Roaming 导致打不开）。
> 当前 Weasel 版本：0.17.4 / librime 1.13.1（从源码编译安装；本机仓库 `weasel/` 已改，HEAD 见文末）
> 更新时间：**2026-11-30**（同日两轮：四码唯一自动上屏；**彻底取消临时造词/现拼 + 关闭词库自动收录，从源头消除太极 ☯**；承接 11-29 的撤回先清候选框、11-24 的中英切换「单击 Ctrl」与 punctuator 合并告警修复、09-01 的 `inline_preedit`）

本指南汇总了你在小狼毫上做的**全部定制**，目标是：换机器或重装后，用最小代价恢复完全一致的环境。

---

## 变更历史（倒序，回查用）

| 日期 | 改动 | 落点 | 详见 |
|---|---|---|---|
| 2026-11-30 | **彻底取消临时造词/现拼**：`translator/enable_sentence: false`（+ 显式锁定 `contextual_suggestions` / `sentence_over_completion`），从源头不再产生带 ☯ 的构造/句子候选；`enable_user_dict: false` 早已关闭词库自动收录。所有配色一律不再出现太极，**纯配置** | `xiaohe_yinxing.schema.yaml`（源）+ `build/` 副本（部署重建） | §十一 |
| 2026-11-30 | **四码唯一自动上屏**：`speller/auto_select: true`，4 码且候选唯一时第 4 键直接上屏（纯配置、无源码改动） | `xiaohe_yinxing.schema.yaml`（源）+ `build/` 副本（部署重建） | §十 |
| 2026-11-29 | **Alt+` 撤回**：有候选框→先清空候选框再撤回，无候选框→直接撤回 | 源码 `WeaselServer/WeaselServerApp.cpp` + `WeaselUndo/WeaselUndo.h`（提交 `c60aa56`） | §九 |
| 2026-11-24 | 中英切换改为**全局「单击 Ctrl」**（Raw Input，不吞键/与焦点无关）；`Ctrl+Alt+/` **释放** | 源码 `WeaselServer/WeaselServerApp.cpp`（提交 `b0eee33` + `7a2b03c`）+ `default.custom.yaml` 的 Ctrl 改 `noop` | §八 |
| 2026-11-24 | 修 **punctuator 合并告警**：`` ` `` / `~` 由 `{commit: X}` 改**纯字符串** | `xiaohe_yinxing.schema.yaml` + `build/` 副本 | §八 踩坑记录 4 |
| 2026-11-24 | 全局中英切换落地（`global_ascii: true` + 服务端 toggle + 无焦点可切） | 源码（`8280836` … `644dcef` `33e8863`）+ `weasel.yaml` | §八 |
| 2026-11-24 | 修「无输入上下文处状态提示图标停在切换前」 | 源码 `RimeWithWeasel.cpp` + `WeaselUI/WeaselPanel.cpp`（`5dffd76` + `49b300b`） | §八 踩坑记录 3 |
| 2026-11-23 | **Ctrl+/ 上下文热键**：有候选→1 选上屏，无候选→吞键 | `default.custom.yaml` + `build/default.yaml` + `build/<方案>.schema.yaml` 的 `key_binder` | §4.1 下方注 |
| 2026-11-23 | `` ` ``→`·`、`Shift+` `` ` ``→`~` 直接上屏（不弹候选） | `punctuator/half_shape` | §4.4 |
| 2026-09-01 | 太极标 ☯ 消除（生效配色注释色设透明）+ `inline_preedit` 修 LibreOffice 候选窗错位 | `weasel.yaml` + `build/weasel.yaml` | §二 |

---

## ★ 必须知道的一个关键事实（曾踩大坑）

**小狼毫运行时真正读取的样式文件是 `%AppData%\Rime\build\weasel.yaml`，不是 `weasel.yaml`。**

- `build/weasel.yaml` 是小狼毫设置界面「应用」时生成的**编译副本**。
- `weasel.yaml` 只是可编辑的源文件，改动后**必须**经设置界面「应用」或重启服务才会进入 `build/`。
- 「重新部署」**不会**重载样式文件（只更新通知文字），改样式后必须**重启小狼毫**（托盘退出→重开，或注销重登）。

> 结论：换机/恢复时，**`build/weasel.yaml` 与 `weasel.yaml` 两份都要恢复一致**，否则配置会“看起来改了却不生效”。

---

## 一、当前改了什么（清单）

| # | 文件 | 类型 | 作用 |
|---|---|---|---|
| 1 | `xiaohe_yinxing.dict.yaml` | 新增 | 小鹤音形码表（68372 条，`词语<Tab>编码`，UTF-8 无 BOM） |
| 2 | `xiaohe_yinxing.schema.yaml` | 新增 | 小鹤音形方案（`table_translator` 形码引擎）；`punctuator/half_shape` 里 `` ` ``→`·`、`~`→`~` **必须是纯字符串**（见 §八 踩坑记录 4）；**`speller/auto_select: true` 四码唯一自动上屏**（§十）；**`translator/enable_sentence: false` 等 5 项关闭临时造词/联想/自动收录**（§十一） |
| 3 | `default.custom.yaml` | 修改 | 全局按键（二/三选、`Control+slash` 有候选选首个／其余吞键）、方案列表、**`ascii_composer/switch_key` 的 Ctrl 改 `noop`**（让位给全局「单击 Ctrl」） |
| 4 | `weasel.custom.yaml` | 修改 | 外观 patch（候选窗横向、配色 `brisk`、字号） |
| 5 | `weasel.yaml` | **修改** | 样式源：`style/inline_preedit: true` + 生效配色 `brisk` 的注释色设透明（消太极）+ **`global_ascii: true`**（中英状态全域一致） |
| 6 | `build/weasel.yaml` | 生成 | 运行时实际加载：含上述 `inline_preedit`、`brisk` 透明注释色、`global_ascii` |
| 7 | `xiaohe_yinxing.userdb/` | 自动生成 | 首次选用后按需编译产物（已关闭调序，基本为空，可不必搬） |
| 8 | `WeaselServer/WeaselServerApp.cpp` | **改源码** | 全局中英切换：Raw Input(`RIDEV_INPUTSINK`) 监听「单击 Ctrl」→ 命名管道 → `ToggleGlobalAsciiMode`（提交 `b0eee33` + `7a2b03c`） |
| 9 | `RimeWithWeasel/`、`WeaselUI/` | **改源码** | 全局 ascii 缓存/广播 + 无输入上下文处面板重绘（`5dffd76` + `49b300b`） |
| 10 | `WeaselUndo/WeaselUndo.h` | **改源码** | Alt+` 撤回：候选框开着时先注入 Esc 清候选框，再撤回上一笔上屏（`c60aa56`，见 §九） |

**未动过的本体**：`default.yaml`、`luna_pinyin.*` 等分发包文件——所有定制都走 `.custom.yaml` 覆盖层 + 对 `weasel.yaml` 的少量定向修改，符合规范。

**当前方案列表**：仅 `[xiaohe_yinxing]`（你已确认不需要 `stroke`，故未保留）。

---

## 二、两项配置修复说明（这是本指南新增的重点）

### 修复 1：LibreOffice Writer 候选窗错位（首键落右上 / 换行冻行首 / 不跟随光标）
- **现象**：在 LibreOffice Writer 等走 CUAS 兼容层的应用里，候选窗不跟随光标。
- **解法（配置级，零代码）**：`weasel.yaml` 的 `style` 段设 `inline_preedit: true`。
  - 开启后候选窗走“应用内联真实文本光标”绘制，从根绕开 CUAS 下浮动窗自取退化光标矩形的错位链路。
  - 对所有 CUAS 应用（LibreOffice 等）通用，是官方既有机制。
- **无需改源码**：本仓源码已回滚至纯净 `develop`，问题1 的全部代码尝试均废弃。

### 修复 2：候选词后的“太极标” ☯（09-01 旧做法，已被 §十一 取代）
> ⚠️ **本节只是「遮住图案」的治标做法，不是现行方案**。2026-11-30 实测：切到 `dota_2` 配色后，输入「上去」太极又出现（该配色 `comment_text_color: 0x5c758f` 不透明），切回 `brisk` 又消失。用户要求**直接取消这个功能**，现行彻底解法见 **§十一**：关闭 `translator/enable_sentence` 等，从源头不再产生这类候选。下面保留作历史与「只想隐藏注释」时的参考。
- **现象**：打“着啊”这类不在词典里的词，候选后跟一个太极 ☯；在用户词库里的词（如“这样”）则不显示。它只在候选栏、**不会上屏**。
- **根因**：太极 = RIME 核心给候选附的“注释”（`comment`），值来自 librime 的 `kUnitySymbol`（" ☯ "）。由 `table_translator` 对“现场拼出、不在词典里”的候选（如小鹤音形的整句）附上；在词典里的候选注释为空，故无标。
- **解法（配置级）**：把**生效配色**的注释色设成透明，绘制门槛（颜色透明）即拦下注释 → 太极不再绘制。
  ```yaml
  preset_color_schemes:
    brisk:                       # ← 生效配色（被 weasel.custom.yaml 覆盖为 brisk，不是默认 aqua）
      comment_text_color: 0x00000000          # 注释/太极标透明 → 不绘制
      hilited_comment_text_color: 0x00000000   # 高亮候选项注释同步透明
  ```
- **代价（已知）**：这会隐藏**全部候选注释**，包括小鹤音形的“形码提示”（候选后的编码，如 `zhe / a`）。若只想隐藏图案而不取消功能，配置级确实只能整块隐藏；**现行方案（§十一）是配置级从源头取消，无需改前端源码**，且顺带保住了「词库里现成的词才出候选」这一语义。
- **生效配色是 `brisk` 不是 `aqua`**：透明注释色必须加在 `brisk` 块（`weasel.custom.yaml` 的 patch 把 `style/color_scheme` 覆盖成 `brisk`）。若切回 `aqua`，需在该配色块也加同样两行 —— 这正是「换配色复发」的根因（仅靠配色方案时）；**§十一 生效后换任何配色都不再需要这一步**。

> 排查提示：若重启后仍见太极，① 先按 §十一 检查 `build/xiaohe_yinxing.schema.yaml` 的 `enable_sentence` 是否为 `false`（源头）；② 再检查 `%LOCALAPPDATA%\Temp\rime.weasel\*.INFO.*.log` 里 `loading config file '...\build\weasel.yaml'` 确认读的是哪份样式，以及 `brisk` 块是否含上面两行透明色（治标）。

---

## 三、方法 A：整体搬运（最稳，推荐）

适合换机时直接克隆整个用户配置。

1. **新机器安装小狼毫**
   - 方式一：用本机已编译的安装包 `weasel/output/WeaselSetup.exe` 拷过去安装；
   - 方式二：装官方预编译版（https://github.com/rime/weasel/releases ），注意版本尽量接近 0.17.x。
2. **拷贝 RIME 用户目录**
   - 把旧机 `%AppData%\Rime\` **整个目录** 复制到新机同名位置（覆盖）。
   - 好处：`build/` 里的预设方案会一起跟过来，无需重装预设。
   - 若只想保留小鹤，最少只需拷以下文件（见方法 B / 换机最小文件集）：
     `weasel.yaml`、`build/weasel.yaml`、`weasel.custom.yaml`、`default.custom.yaml`、`xiaohe_yinxing.schema.yaml`、`xiaohe_yinxing.dict.yaml`
3. **重启小狼毫**（托盘右键「退出」→ 重开，或注销重登；仅「重新部署」不够，它不重载样式）。
4. **选用方案**：按 `F4` 或在托盘方案菜单选「小鹤音形」即可。

---

## 四、方法 B：手工重建（最小文件集 + 关键片段）

若你不想搬整个 `Rime\`（例如新机想用官方版、或只想保留小鹤），按下面内容重建。最小文件集见 `output/换机最小文件集/`。

### 4.1 `default.custom.yaml`（完整内容）
```yaml
customization:
  distribution_code_name: Weasel
  distribution_version: 0.17.4
  generator: "Rime::SwitcherSettings"
  modified_time: "Sat Aug 29 00:48:27 2026"
  rime_version: 1.13.1
patch:
  "key_binder/bindings":
    - {accept: semicolon, send: 2, when: has_menu}   # ; = 二选上屏
    - {accept: apostrophe, send: 3, when: has_menu}  # ' = 三选上屏
    - {accept: "Control+slash", send: "1", when: has_menu}  # Ctrl+/ 有候选→选首个上屏
    - {accept: "Control+slash", send: "F13", when: always}  # Ctrl+/ 无候选→吞掉按键
  "punctuator/half_shape":
    "/": "、"
    "\\": "、"
  "punctuator/full_shape":
    "`": "·"
    "/": "、"
    "\\": "、"
  schema_list:
    - {schema: xiaohe_yinxing}
  ascii_composer/switch_key:
    Shift_L: noop          # 关闭左 Shift 中英文切换
    Shift_R: noop          # 关闭右 Shift 中英文切换
    Control_L: noop        # 中英切换已改由全局「单击 Ctrl」接管（源码 Raw Input）
    Control_R: noop        # 引擎内不再处理，否则有输入上下文处会与全局切换双触发
```
> 注：`ascii_composer/switch_key` 这段是经托盘「输入法设定」面板重新生成时带进来的。`Control_L/R` **必须为 `noop`**：全局「单击 Ctrl」（源码）已经接管中英切换，若引擎内还留着 `commit_code`，在有输入框的地方会切两次＝没切。想恢复默认 Shift 切换，删掉 `Shift_*` 两行即可。

> **Ctrl+/ 上下文热键**（2026-11-23 新增）：`has_menu` 那条负责"有候选→1 选上屏"，`always` 那条负责"其余情况把 Ctrl+/ 吞掉"（key_binder 只要匹配就返回 kAccepted，与 `send` 目标 `F13` 是否被处理无关）。`F13` 是哑键，作用只是让重定向落到"无人处理"的死角；不能用 `VoidSymbol` 等不存在的键名，否则该条绑定会被 `KeyEvent::Parse` 丢弃。
> - 生效位置：`key_binder` 由**方案编译副本** `build/<方案>.schema.yaml` 提供给引擎，所以改完 `default.custom.yaml` 必须**托盘「重新部署」**（或重启小狼毫/重载方案）才生效；只改 `default.custom.yaml` 而方案编译副本未重建时不会生效。
> - 副作用：西文态下 Ctrl+/ 也会被吞（`has_menu` 条件自带 `!ascii_mode`，而 `always` 无条件匹配；`ascii_composer` 对 Ctrl 组合键返回 kNoop 而非 kRejected，不会截断处理器链）。若不希望西文态受影响，删掉 `always` 那条即可（保留"有候选则选首个"，但"无候选吞键"随之失效）。
> - 哑键每次会以 `type="thru"` 记入 `commit_history`（`engine.cc:110`）。影响面：`punctuator::is_after_number` 与 `table_translator` 的 `latest_text()`；与撤回功能（`Editor::RevertLastEdit` 走 `ReopenPreviousSelection`/`PopInput`）无关。

### 4.2 `weasel.custom.yaml`（完整内容）
```yaml
customization:
  distribution_code_name: Weasel
  distribution_version: 0.17.4
  generator: "Rime::UIStyleSettings"
  modified_time: "Sun Aug 30 16:30:18 2026"
  rime_version: 1.13.1
patch:
  "style/horizontal": true      # 候选窗横向排列（外观，只认这个文件）
  "style/color_scheme": brisk   # 生效配色 = brisk（透明注释色须加在 brisk 块）
  "style/font_point": 14
  "style/label_font_point": 14
  "style/comment_font_point": 14
  "style/margin_y": 0
  "style/spacing": 0
  "style/candidate_spacing": 0
```
> ⚠️ 横向排列是**前端外观**，必须写在 `weasel.custom.yaml`，写在 `default.custom.yaml` 无效。

### 4.3 `weasel.yaml` —— 在默认文件基础上改这两处（修复 1 + 修复 2）
默认的 `weasel.yaml` 很长（全套配色）。你**只需**在默认内容上做以下定向修改，**其余保持默认**：
1. 在 `style:` 段（靠近文件顶部）加一行：
   ```yaml
   style:
     inline_preedit: true     # ← 修复 LibreOffice 候选窗错位
     # ... 其他默认项 ...
   ```
2. 在 `preset_color_schemes` 下的 **`brisk:`** 块末尾加两行透明注释色（生效配色是 brisk）：
   ```yaml
   preset_color_schemes:
     # ... 其他配色 ...
     brisk:
       name: "輕盈／Brisk"
       # ... 默认 brisk 项 ...
       comment_text_color: 0x00000000          # ← 修复太极标（注释透明→不绘制）
       hilited_comment_text_color: 0x00000000   # ← 高亮候选项注释同步透明
     # ... 其他配色 ...
   ```
> 若你切换配色（如改回 `aqua`），需在新的生效配色块也加同样两行，否则**仅靠这套配色方案时**太极会在那个配色下回来。现行 §十一 已从源头取消临时造词，换任何配色都不会再出现 ☯；这两行现在只影响「是否隐藏形码提示等其它注释」。

### 4.4 `xiaohe_yinxing.schema.yaml`（完整内容，干净版）
```yaml
# Rime schema
# encoding: utf-8

schema:
  schema_id: xiaohe_yinxing
  name: 小鹤音形
  version: "1.0"
  author:
    - 码表来自用户导出（小鹤音形）
  description: |
    小鹤音形输入方案，由用户导出的码表转换生成。
    码表格式：词语<Tab>编码，使用 table_translator 形码引擎。

switches:
  - name: ascii_mode
    reset: 0
    states: [ 中文, 西文 ]
    abbrev: [ 中, Ａ ]
  - name: full_shape
    states: [ 半角, 全角 ]
  - name: ascii_punct
    states: [ 。，, ．， ]

engine:
  processors:
    - ascii_composer
    - recognizer
    - key_binder
    - speller
    - punctuator
    - selector
    - navigator
    - express_editor
  segmentors:
    - ascii_segmentor
    - matcher
    - abc_segmentor
    - punct_segmentor
    - fallback_segmentor
  translators:
    - punct_translator
    - table_translator
  filters:
    - uniquifier

speller:
  alphabet: abcdefghijklmnopqrstuvwxyz
  delimiter: " ;"
  max_code_length: 4

translator:
  dictionary: xiaohe_yinxing
  enable_sentence: true
  enable_encoder: false        # 词组码用码表里显式给的，不自动造词
  enable_completion: false     # 只显示编码精确匹配的字/词（不前缀补全）
  enable_user_dict: false      # 关闭自动调序（候选顺序固定为码表原始权重）
  max_phrase_length: 7
  preedit_format:
    - "xform/^([a-z]*)$/$1/"

punctuator:
  import_preset: symbols
  half_shape:
    "/": "、"
    "\\": "、"
    "[": "【"
    "]": "】"
    "`": "·"      # 必须是「纯字符串」：预设 symbols.yaml 里 '`' 是列表，
    "~": "~"      # 写成 { commit: "·" } 会在合并预设时报
                  # "incompatible node type: commit" 并级联出多条错误
  full_shape:
    "/": "、"
    "\\": "、"
    "[": "【"
    "]": "】"
key_binder:
  import_preset: default
recognizer:
  import_preset: default
  patterns:
    punct: '^/([0-9]0?|[A-Za-z]+)$'
```
> 注意：源码里曾误写入一行 `"style/horizontal": true`（在 `key_binder` 与 `recognizer` 之间），**无效且多余**，上面干净模板已去掉——横向只配在 `weasel.custom.yaml`。

### 4.5 生成 `xiaohe_yinxing.dict.yaml`（转换脚本）
小鹤导出文件格式为 `编码<Tab>词语`（UTF-16 LE + BOM）。用以下 Python 脚本转换成 RIME 词典：
```python
# convert_xiaohe.py
# 用法: python convert_xiaohe.py <导出文件.txt> <输出.dict.yaml>
import codecs, sys

src, dst = sys.argv[1], sys.argv[2]
with codecs.open(src, encoding="utf-16") as f:
    lines = f.read().splitlines()

out = [
    "# Rime dictionary",
    "# encoding: utf-8",
    "#",
    "# 小鹤音形码表（由用户导出文件转换：原始 编码<Tab>词语 -> RIME 词语<Tab>编码）",
    "#",
    "---",
    "name: xiaohe_yinxing",
    'version: "1.0"',
    "sort: by_weight",
    "...",
]
n = 0
for ln in lines:
    if not ln.strip():
        continue
    parts = ln.split("\t")
    if len(parts) != 2:
        continue
    code, word = parts
    out.append(word + "\t" + code)
    n += 1

with codecs.open(dst, "w", encoding="utf-8") as f:
    f.write("\n".join(out) + "\n")
print("written entries:", n)
```
要点：
- 必须把 `编码<Tab>词语` 反转为 `词语<Tab>编码`（RIME 词典顺序）。
- 输出必须是 **UTF-8 无 BOM、LF 换行**，否则整行被静默跳过。
- 若搜狗/小鹤导出里用了 `ü`，需规整成 `v`（`lv`/`nv`/`jv`），否则这些字打不出。

### 4.6 重建后必须做的一步（让 `build/weasel.yaml` 生效）
手工写好上面文件后，**重启小狼毫**（或经设置界面「应用」一次让它把 `weasel.yaml` + `weasel.custom.yaml` 编译进 `build/weasel.yaml`），再确认：
- `%AppData%\Rime\build\weasel.yaml` 含 `inline_preedit: true` 与 `brisk` 块的两行透明注释色。
- 若「应用」后 `build/weasel.yaml` 的 `brisk` 块没出现透明色（被覆盖），按 4.3 的片段手动补回并重启。

---

## 五、部署命令（通用）
```
WeaselDeployer.exe /install
```
退出码 `0` 即成功。可用最新日志核对（`%LOCALAPPDATA%\Temp\rime.weasel\*.INFO.*.log`）：
- `build/weasel.yaml` 中 `horizontal: true` → 横向生效
- `build/weasel.yaml` 中 `inline_preedit: true` → 候选窗跟随光标（修问题1）
- `build/weasel.yaml` 的 `brisk` 块 `comment_text_color: 0x00000000` → 注释被隐藏（治标）；**太极的彻底消除请看 `build/xiaohe_yinxing.schema.yaml` 的 `enable_sentence: false`（§十一）**

---

## 六、从源码编译（可选，仅当不能用预编译包时）
如果你要自己重新编译 Weasel（例如官方版不满足、或要二次开发），完整踩坑流程在用户级 skill：
```
build-rime-weasel-windows
```
关键坑回顾（Pitfall 1–8）：
1. Boost 找不到 → 在 `env.bat` 设 `BOOST_ROOT` 绝对路径。
2. CMake < 3.5 不兼容 → 设 `CMAKE_POLICY_VERSION_MINIMUM=3.5`。
3. `afxres.h` 缺失 → `WeaselTSF.rc` / `WeaselServer.rc` 改为 `#include "winres.h"`（本机未装 MFC）。
4. `b2` 找不到 `vcvarsall` → 用正确的 MSVC 环境。
5. 配置期大量 `not found` 噪声 → 良性，可忽略。
6. Win32 编译缺 `Hostx64/x86/cl.exe` → `librime\build.bat` 加 `-T%PLATFORM_TOOLSET%,host=x86`。
7. Win32 cmake 缓存工具集冲突 `v143` vs `v143,host=x86` → 删过时 Win32 缓存（如 `deps/glog/build_Win32`）。
8. 预设方案部署 `rime-install preset` 报 404 → 本机无 bash 时内置 `.bat` 安装器不识别 `preset` 组名；改用显式包名：
   ```
   cd weasel\plum
   rime-install.bat bopomofo cangjie essay luna-pinyin prelude stroke terra-pinyin
   cd ..\output
   WeaselDeployer.exe /install
   ```

> 增量编译提示：只改前端代码时基本增量；重编 librime 用 `build.bat rime` 开头会清部分缓存，属正常。

---

## 七、注意事项汇总
- **换机最小文件集**（`output/换机最小文件集/`）：`weasel.yaml` + `build/weasel.yaml`*(注：build 由“应用”生成，最小集可只带 `weasel.yaml`，恢复时经设置界面“应用”一次即可生成)* + `weasel.custom.yaml` + `default.custom.yaml` + `xiaohe_yinxing.schema.yaml` + `xiaohe_yinxing.dict.yaml` + 一次部署/重启。
- **横向在 `weasel.custom.yaml`**，不在 `default.custom.yaml`（曾踩坑）。
- **`inline_preedit: true` 与透明注释色要落在 `weasel.yaml` 且经“应用”进入 `build/weasel.yaml`**——只改不重载 = 不生效（曾绕多轮）。
- **小鹤方案是独立形码方案**，不依赖任何预设包；若还要用拼音/笔画等，需另外装预设（见第六节命令）。
- **隐私**：所有统计/词库均只存字数与码，不存上屏明文。
- **`/` 键已占为“、`”**：原本 `/字母` 符号快捷输入（如 `/fh`）失效；想保留符号引导键则只映射 `\`。
- **太极标**：现行解法是 §十一 的 `enable_sentence: false`（从源头取消现拼），与配色无关；09-01 的透明注释色是旧做法，只会隐藏全部候选注释（含小鹤形码提示），且换配色复发，**不要再当作主方案**。

---

## 八、全局中英切换（2026-11-24 新增，源码级；热键后改为「单击 Ctrl」）

**目标**：焦点不在文本框（桌面、资源管理器、任务栏）也能切中英文，且所有应用共享同一个状态。

**三条腿，缺一不可**：

| 组成部分 | 落点 | 作用 |
|---|---|---|
| `global_ascii: true` | `weasel.yaml` + `build/weasel.yaml`（设置界面无此开关，只能改 yaml） | 一个应用切换 → 广播到所有会话；新会话继承当前状态 |
| **单击 Ctrl** | `WeaselServerApp` 注册 Raw Input（`RIDEV_INPUTSINK`），源码 | 与焦点无关、与前台窗口无关 |
| `ascii_composer/switch_key` 的 Ctrl = `noop` | `default.custom.yaml` → `build/default.yaml` | 关掉引擎内的 Ctrl 切换，避免双触发 |

**为什么不用 `RegisterHotKey`（含 2026-11-24 晚的改动）**：
- 它表达不了"单独点一下修饰键"，只能绑组合键；
- 它会**独占组合键**——原先占的 `Ctrl+Alt+/` 会让其它程序收不到该快捷键，已释放；
- 现改用 **Raw Input + `RIDEV_INPUTSINK`**：注册在原有的隐藏 message-only 窗口上即可（实测 message-only 窗口也能收到 `WM_INPUT`），**不吞键、不在系统输入路径上同步回调**（不像 `WH_KEYBOARD_LL` 那样给每次按键加延迟，也没有 `LowLevelHooksTimeout` 掉钩风险）。
- 单击判定：按下 Ctrl 后 **1000ms** 内松开、期间没按其它键、且按下时没有同时按着别的修饰键 → 切换；按了别的键（Ctrl+A / Ctrl+Shift / 本机 Ctrl+/）一律取消。阈值常量 `kAsciiTapMaxMs` 在 `WeaselServer/WeaselServerApp.cpp` 顶部。
- **代价**：原先 `Control_L: commit_code`（点 Ctrl 时把当前编码上屏再切英文）的语义不再保留——现在只切状态。

**源码改动（提交 `8280836` → `b0eee33` → `7a2b03c`）**：
- `ID_WEASELTRAY_TOGGLE_ASCII`(40018) → `RequestHandler::ToggleGlobalAsciiMode()` → `RimeWithWeaselHandler::ToggleGlobalAsciiMode()`（取反后 `SetOption(0, "ascii_mode", next)`，借"无会话客户端"分支自动广播全会话）
- 新增 `m_global_ascii_last` 缓存：**所有会话都销毁时**新会话仍能继承上次状态（原实现只遍历存活会话，无会话就回落到 schema 的 `reset: 0`）
- 热键处理**必须在独立线程里发命名管道命令**：server 的 pipe 线程持 `g_api_mutex` 串行处理，若消息线程同步等待响应、而 pipe 线程又要回调 UI/托盘（回到消息线程），会互等死锁
- 编译坑：SDK 里 `RAWINPUT` 的联合体成员名是 **`data`**，必须写 `raw.data.keyboard`（按自定义结构体的直觉写 `raw.keyboard` 会报 `C2039`）

**改这条链路的正确操作顺序**：
1. `unset HTTPS_PROXY https_proxy HTTP_PROXY http_proxy NO_PROXY no_proxy` 后 `cmd //c "build.bat weasel"`（否则 MSBuild 报 `MSB6001` 环境变量重复）
2. 构建会先 `output\weaselserver.exe /q` 退出旧进程，编译完由 TSF 自动拉起新进程
3. **无需**覆盖 `System32\weasel.dll` / `SysWOW64\weasel.dll`——那两个是 TSF 组件，本次协议未变（只复用了 `WEASEL_IPC_TRAY_COMMAND` 的新 ID）

**验收（可自动化，`output/verify_tools/verify_single_ctrl.py`）**：先 `WeaselServer.exe /nascii` 作基线（证明提示链路可用），再连点三次 Ctrl，应看到状态提示严格交替 英/中/英；期间试 Ctrl+A / 长按 1.4s / Ctrl+Shift / Ctrl+/，都不应触发切换。

> **✅ 本机实测结论（2026-11-24，用户亲测）**：单击 Ctrl **无误触、也无"不灵敏"的感觉**；Ctrl 组合键照常工作；**`Ctrl+/` 上下文热键表现正常**。本功能验收通过。

> **验收环境四坑（本项目反复栽在这里）**：① 服务**启动时会先跑一次部署**（维护期间 `m_disabled` 为真，切换被静默忽略、面板窗口也可能没就绪）→ 必须先轮询等面板就绪；② 沙箱里**命令启动的服务会在该命令结束时被清理**→ "启动 + 验收"必须写进同一条命令；③ **glog 有缓冲**，日志文件长时间不刷新 → 不能拿日志当实时判据；④ 面板"弹不弹提示"取决于当时有没有活跃会话 → 单看提示会假阴性，必须配合 CLI 基线与"后续单击仍为同一状态"的反证。

**已知副作用**：`Ctrl+Alt+/` 已**释放**（其它程序可正常使用该组合）；单击 Ctrl 不吞键，Ctrl 组合键照常工作。若同时开着 `global_ascii`，在别的窗口（如在网页内容区）切了状态，回到编辑框也是同一状态——这是本功能的预期行为。

**踩坑记录 4（2026-11-24 晚，punctuator 合并报错）**：`` "`": { commit: "·" } `` 是 **map** 节点，而预设 `symbols.yaml` 里 `'`'` 的值是**列表** → 合并预设时要在已有列表节点下创建子节点 `commit` → `config_data.cc:175 copy on write failed; incompatible node type: commit`，随后 `error merging branch commit/` / half_shape` / `failed to merge tree: symbols:punctuator` / `error building config: xiaohe_yinxing.schema` 共 6 条。修复：改成**纯字符串** `` "`": "·" ``（`ConfirmUniquePunct` 走 `As<ConfigValue>` → `ConfirmCurrentSelection()`，也是"直接上屏"，语义不变），并与 `/` `\` 的既有写法统一。**属性：map 只能覆盖 map；标量可以覆盖标量或列表。**
> 顺带纠正一条旧认知：**`WeaselDeployer.exe /deploy` 命令行部署是可用的**（→ `Configurator::UpdateWorkspace()`，退出码 0，会重建 `build/` 下的方案副本与 `default.yaml`）。以前"命令行部署无效"的结论只适用于 `WeaselServer.exe`。

**踩坑记录（2026-11-24，提交 `644dcef`）**：toggle 最初读 `pair.second.status.is_ascii_mode` 判断当前状态，结果只能单向切到英文。原因是 **`SessionStatus.status` 只是"该会话上一次按键请求时的快照"，只在 `_Respond` 里刷新；广播式 `set_option` 不会更新它** → 第二次按读到陈旧值，`next` 恒为 `true`。修复：改用 `rime_api->get_status()` 实时查询，并在 `SetOption()` 里对 `ascii_mode` 一律更新缓存。**凡绕过按键去改引擎状态的路径，都不能读这张快照。**

**踩坑记录 2（2026-11-24，提交 `33e8863`）**：功能已生效但"看起来没反馈"——`_GetStatus()` 在 `rime_api->get_status()` **失败时静默保留**上一次的 `stat.ascii_mode`，而会话已销毁时（焦点在无输入上下文的窗口，或 `_UpdateUI(m_active_session)` 指向死会话）就会一直显示旧状态。修复：`global_ascii` 模式下用 `m_global_ascii_last` 兜底。**凡"状态必须正确"的显示路径，都要给 `get_status` 失败留兜底。**

**踩坑记录 3（2026-11-24，提交 `5dffd76` + `49b300b`，两半缺一不可）**：在**没有输入上下文的窗口**（Edge 网页内容区、非编辑栏处）按热键，弹出的中/英 图标**一直是切换前的状态**；有编辑栏处正常。原因是一组组合缺陷：

1. `UI::Update` 的守卫 `if (ctx_ == ctx && status_ == status) return;` —— 传进来的 `status` 就是 `m_ui->status()` 本身（`_GetStatus` 就地改写它），**自比较恒真**，于是"要不要重绘"实际只看 ctx 有没有变。
2. `weasel::UI::Refresh()` **全仓只有 `UI::Update` 一个调用者**（`WeaselUI.cpp:178`）。ctx 不变的场景 Update 在调用它之前就 return → 面板永不重绘。
3. 面板是**分层窗口**（`WeaselPanel::RedrawWindow()` 是重写版：直接 `DoPaint` + 末尾 `UpdateLayeredWindow`）。提示由 `_ShowMessage` 的 `ShowWithTimeout` 弹出，而窗口**本来就可见**，`ShowWindow(SW_SHOWNA)` 不产生 WM_PAINT → 弹的就是上一帧画好的旧图标（这也解释了"连续按也不变"）。
4. `WeaselPanel::Refresh()` 自身的 `if (m_ctx != m_octx)` 是第二道闸门。

修复：`5dffd76` 给面板加 `m_oascii`，条件改 `m_ctx != m_octx || m_status.ascii_mode != m_oascii`；`49b300b` 在 `_UpdateUI` 里记 `prev_ascii_mode` 与 `ctx_unchanged`，状态确实变了就 `m_ui->Refresh()` 补一次（`Refresh()` 会先 `Hide()` 并清掉倒计时定时器，所以**必须先记 `IsShown()`、后按原样重新 `ShowWithTimeout`**，否则提示会消失）。

> **最关键的教训**：只改第 4 点（`5dffd76`）是**死代码**，该函数压根没被调用，用户复测"毫无变化"。**改"判定条件"时必须同时确认"这个函数有没有人调用"。**

**自动验收工具（`output/verify_tools/`）**——不必再靠肉眼：

| 脚本 | 做法 |
|---|---|
| `verify_panel_icon_cli.py` | 用 `WeaselServer.exe /ascii｜/nascii` 强制设定状态（与热键同一条 `SetOption → _UpdateUI` 路径），**从屏幕 DC BitBlt 面板矩形**做哈希，含"提示消失后再抓一次"的对照组 |
| `verify_panel_icon_hotkey.py` | `keybd_event` 模拟按键（当年用于 Ctrl+Alt+/；现该热键已释放，脚本仍在，可改成别的组合） |
| **`verify_single_ctrl.py`** | **当前主用**：「单击 Ctrl」完整验收——CLI 基线 + 三次单击看严格交替 + Ctrl+A/长按/Ctrl+Shift/Ctrl+/ 反向验证；内置"轮询等面板就绪"（避开启动期部署） |
| `probe_rawinput_availability.py` | 选型探针：验证 `RIDEV_INPUTSINK` 能否在本窗口非前台时收到键盘事件，以及 message-only 窗口能否作为 hwndTarget |
| **`verify_undo_candidates.py`** | Alt+` 撤回验收（§九）：造同特征假候选窗 + `WH_KEYBOARD_LL` 捕获注入键，验证"有候选框→出现 Esc / 无候选框→无 Esc"两条分支 |
| **`verify_auto_select.py`** | 四码唯一自动上屏验收（§十）：用 `output/rime.dll` + `rime_get_api()` **离线跑引擎**，逐键检查 commit / 候选数 / preedit；含 1000 个 4 码编码抽样统计、重码对照与连续输入验证；不依赖服务进程与 TSF |

实测结果（2026-11-24，均在本机跑通）：
- 中/英 面板内容严格区分：中文 `c613c4078eb6`（平均 RGB 197~201 灰）/ 英文 `4169cca6e976`（228,207,200 暖）/ 提示消失期为纯桌面（对照组有效）。
- **单击 Ctrl 两轮验收**：第 1 轮 CLI 基线 中文 ✓、tap 三次严格 `英/中/英` ✓、四类组合键与长按全部未误触 ✓；第 2 轮单击行为完全一致（tap#3 hash 与第 1 轮相同）。

> **验证本身也有坑**：`PrintWindow(hwnd, dc, PW_RENDERFULLCONTENT)` 对小狼毫面板**返回 FALSE 且什么都不画**，抓到的是未初始化位图（症状：非白像素数恰好等于矩形总像素数）——据此会得出完全错误的结论。**这类验收必须用"屏幕 BitBlt + 消失期对照"。**（`_obsolete/` 里留了这两个踩坑脚本作反例。）

**编译后必须由用户/系统拉起服务**：`build.bat` 开头会 `output\weaselserver.exe /q`，随后须由 TSF 在按键重试 6 次后自动执行 `output\start_service.bat`，或用户手动双击该脚本（沙箱内代启的进程会被清理）。

---

## 九、撤回功能 Alt+`（2026-11-29 修改，提交 `c60aa56`）

**原有行为**：`WeaselUndo::instance().UndoLast()` 弹栈顶，校验前台线程后注入 `←`×N + `Delete`×N 删掉最近一次上屏文本（`WeaselUndo/WeaselUndo.h`）。

**本次需求**：按 Alt+` 时先检查当前是否有候选框 —— **有 → 先清空候选框再撤回；没有 → 直接撤回**。

**为什么必须清**：候选框开着时注入的方向键/删除键会落在**组字态**上（`←` 变成移动组字光标、`Delete` 被 IME 吃掉），撤回会乱删或完全失效。

### 三个关键设计点

1. **「有候选框」怎么判**：候选窗**不是**服务端那个面板。`WeaselTSF/CandidateList.cpp` 在前台应用进程里自己 `UI::Create` 了一份 `WeaselPanel`；服务端的 `m_ui` 只画中/英状态提示与托盘图标。所以 `HasVisibleCandidateWindow()` 按 **前台窗口的 pid** 枚举顶层窗口，找"属于该进程、可见的小狼毫面板"。
   - 面板类名由 WTL 动态生成（实测 `ATL:00007FF746D40E20`，含模块地址，各进程/每次加载都不同），**不能硬编码类名**；改用稳定特征：`WS_EX_LAYERED | TOOLWINDOW | TOPMOST | NOACTIVATE` + 类名以 `ATL:` 开头 + 矩形非空 + 可见。实测该组合全系统只有小狼毫面板满足。
   - 按 pid 过滤还能顺带排除服务端的**状态提示面板**（它在 `WeaselServer.exe` 进程里），不会把切中/英的提示误当成候选框。
   - **安全降级**：万一某应用里判据失效，最多退化为"没检测到 → 直接撤回"（即改动前的行为），不会更糟。
2. **「清空」为什么用注入 Esc，而不是服务端 `clear_composition`**：`inline_preedit` 的组字文本由 TSF 客户端持有，只在服务端改引擎状态，客户端那半边（composition 文本 + 候选窗）不会自己消失。注入 Esc 让 TSF 走正常按键链路 → librime `editor.cc` 的 `XK_Escape → CancelComposition → ctx->Clear()`，两边同步清空。
   - 触发热键时 Alt/` 物理仍按住，所以 Esc **之前必须先中和修饰键**（注入 5 个 keyup），否则会变成 `Alt+Esc`（切换窗口）。
3. **顺序保证**：Esc 与撤回键放在**同一次 `SendInput`** 里（顺序：中和修饰键 → Esc → `←`×N → `Delete`×N）。键盘事件进同一输入队列，前台线程同步处理完 Esc 的 keydown 才会取走 `←`，因此撤回一定落在已清空的编辑态。分成两次 `SendInput` 会有插入风险。
   - `UndoLast(false)` 的注入序列与改动前**逐键一致**（零回归）；`UndoLast(true)` 只是在前缀里多插入 Esc down/up。
   - 栈为空 / 窗口线程校验失败时**仍会发送清空前缀** —— 用户按键的意图至少包含"取消当前输入"，不能因为没东西可撤回就什么都不做。

### 验收（`output/verify_tools/verify_undo_candidates.py`）

造一个与 `WeaselPanel` 同特征、同类名形态的可见窗口并置为前台，装 `WH_KEYBOARD_LL` 捕获注入键，模拟按 Alt+`，对照两条分支：

| 场景 | 捕获到的注入键(DOWN) | Esc | 判定 |
|---|---|---|---|
| A 假候选框**可见** | `LMENU, \`, Esc` | 1 | 先清候选框 ✓ |
| B 假候选框**隐藏** | `LMENU, \`` | 0 | 直接撤回、不注入无谓的 Esc ✓ |

两轮结果完全一致。注意脚本里 `ctypes` 必须显式声明 Win32 函数原型：64 位 `HWND/HINSTANCE/HHOOK` 常大于 2³¹，默认的 `c_int` 转换会抛 `OverflowError`；另外 Alt 按住时系统发的是 `WM_SYSKEYUP(0x105)`，只判断 `WM_KEYUP(0x101)` 会把松开误记成按下。

### 已知边界

- **Chromium 类编辑器**（含 WorkBuddy 聊天框）过滤合成键，Esc 与撤回键都到不了 —— 这是 `WeaselUndo` 原有的适用范围限制（注释里已写明），本次未扩大。
- 判据依赖"候选窗是可见的顶层面板"。若某程序只处于 `inline_preedit` 组字态而没有候选窗，会走"直接撤回"分支；这类场景需要另行处理。
- 修改的是 `WeaselServer` 侧，协议未变，**不需要**覆盖 `System32/weasel.dll` / `SysWOW64/weasel.dll`，重编 `output/WeaselServer.exe` 并重启服务即可。

---

## 十、四码唯一自动上屏（2026-11-30 新增，纯配置）

**需求**：小鹤音形打满 4 码时，若候选唯一，直接上屏，不必再按空格/选字键；重码则保留候选窗手动选。

### 改动（唯一一处）

`%AppData%\Rime\xiaohe_yinxing.schema.yaml` 的 `speller` 段加一行：

```yaml
speller:
  alphabet: abcdefghijklmnopqrstuvwxyz
  delimiter: " ;"
  max_code_length: 4
  auto_select: true          # 四码唯一自动上屏
```

改完必须 `output\WeaselDeployer.exe /deploy` 重建 `build/xiaohe_yinxing.schema.yaml`（运行时真正读取的编译副本），并**重启小狼毫服务** —— `RimeWithWeaselHandler::OnNotify` 只处理 `option` 消息、不处理 `deploy`，运行中的服务仍持有旧的 schema 缓存。

### 为什么一行就够（源码机制，`librime/src/rime/gear/speller.cc`）

1. `Speller::LoadConfig` 读 `speller/auto_select` → `auto_select_`。
2. 每次按键后 `AutoSelectUniqueCandidate(ctx)`：`seg.menu->Prepare(2) == 1` 判**候选唯一**；`auto_select_pattern_` 为空时用 `reached_max_code_length(cand, max_code_length_)`，即 `cand->end() - cand->start() >= 4` —— 配合已有的 `max_code_length: 4` 恰好表达"四码"；`is_auto_selectable` 另要求候选覆盖到输入末尾、类型为 `table`/`user_table`/`simple`、编码内无分隔符。
3. `ConfirmCurrentSelection()` **本身不 commit**，只把 segment 标为 `kSelected` 并触发 `select_notifier_` → `ConcreteEngine::OnSelect` → `_auto_commit` 为真才 `ctx->Commit()`。本方案 `processors` 用 **`express_editor`**（`ExpressEditor : Editor(ticket, true)`），故 `_auto_commit = true`，**确实上屏**。

> 刻意**不写** `auto_select_pattern`：源码用 `input.substr(cand->start(), cand->end())` 取编码（第二参数传的是**绝对位置**而非长度），候选起点不为 0 时会取多字符导致 `regex_match` 失败；`reached_max_code_length` 用相对长度、无此坑。另外 `max_code_length > 0` 会让 `AutoSelectPreviousMatch` 直接短路，不会引入"逐段回退自动选"的复杂行为。

### 客观验收（`output/verify_tools/verify_auto_select.py`）

用 `output/rime.dll` + `rime_get_api()` **离线跑引擎**（绕开 TSF 与服务进程），逐键检查 commit / 候选数 / preedit。改动前后同一串按键对照：

| 用例 | 改动前（第 4 键） | 改动后（第 4 键） |
|---|---|---|
| `zzzz` → 走走 | 无 commit，候选 1 | **`走走` 直接上屏**，候选 0、preedit 空 |
| `zzzu` → 自作自受 | 无 commit，候选 1 | **`自作自受` 上屏** |
| `zzze` → 啧啧啧 | 无 commit，候选 1 | **`啧啧啧` 上屏** |
| `anui` → 按时/暗示（**真重码**） | 无 commit，候选 2 | 仍无 commit、候选 2，**保留候选窗** ✓ |

- 1~3 码均不上屏（改动前后一致），符合"四码"限定。
- 抽样 **1000 个**「4 码且码表唯一」的编码：**1000/1000 自动上屏**。
- 连续输入 `zzzz` + `zzzu` → `['走走', '自作自受']`，自动上屏后可立刻开始下一组。
- 部署日志 0 错误；11-24 的 punctuator 纯字符串与 Ctrl `noop` 均未被部署覆盖。

### 边界（务必知道）

- **码表本身重码的 4 码不会自动上屏**：共 57838 个 4 码编码，其中 **3622 个（6.3%）有多个词条**（如 `anui` = 按时 / 暗示）。这是"唯一才上屏"的本意；若希望"四码一律取首选上屏"，是另一个语义，需另改。
- `enable_sentence: true` 理论上会额外产生句子候选而令某些编码"不唯一"；1000 个抽样中未出现该情况，实测不受影响。
- 5 键及以上的原有行为不变：`AutoSelectAtMaxCodeLength` 在第 5 键按下时确认 4 码首选（该路径不受 `auto_select` 控制）。

### 回滚

删掉源方案里的 `auto_select: true` → 重新部署 → 重启服务；或把 `output/config_backup_20261130/` 的备份覆盖回源方案。本轮**未改任何 C++ 源码**，`git` 无新提交，二进制仍是 `0.17.4.68.c60aa56`。

---

## 十一、彻底取消临时造词/现拼（2026-11-30 同日追加，纯配置）

**需求演进**：先发现「切到 `dota_2` 配色后输入『上去』又出现 ☯，切回轻盈配色则消失」。用户明确要求 **不是不显示图案，而是直接取消这个功能**——严格只出词库中现有的候选词，不联想不现拼；并给出解法：**关闭临时造词功能 + 关闭词库自动收录**。

### 为什么 09-01 的透明注释色不彻底

`build/weasel.yaml` 里只有 `brisk`（轻盈）配色块被加了 `comment_text_color: 0x00000000`；`dota_2` 块是 `comment_text_color: 0x5c758f` / `hilited_comment_text_color: 0xffffff`，都不透明 → 注释照常绘制。**给每个配色逐个加透明色**也不可靠：设置界面「应用」会重新生成 `build/weasel.yaml`、新增/第三方配色覆盖不到，而且它只是"把图案藏起来"，构造候选本身还在。

### 太极的两处来源（librime 源码，都是「现场拼词」）

| 位置 | 触发 | 标记 |
|---|---|---|
| `TableTranslation::Peek`（`table_translator.cc:78`） | `is_constructed(e)` = `UnityTableEncoder::HasPrefix(e->custom_code)`，即**自动编码造出的词**（需 `enable_encoder` + `user_dict_`） | `kUnitySymbol = " ☯ "` |
| `SentenceTranslation::PrepareSentence`（`table_translator.cc:476`） | `MakeSentence` 把词库词条**现场拼成句子**（需 `enable_sentence` 或 `sentence_over_completion`） | `sentence_->set_comment(kUnitySymbol)` |

两者都不是词典里现成的词。**关掉源头，注释根本不会产生** —— 与配色、布局、TSF 客户端位数全部无关，这才叫"所有配色一律"。

### 改动（唯一一处：方案的 `translator` 段）

`%AppData%\Rime\xiaohe_yinxing.schema.yaml`：

```yaml
translator:
  dictionary: xiaohe_yinxing
  enable_sentence: false          # ← 本轮实际改的一项：关闭临时造词/自动组句
  enable_completion: false        # 已关：只精确匹配已输入的编码，不补全联想
  enable_encoder: false           # 已关：不自动编码造词
  enable_user_dict: false         # 已关：词库自动收录（UserDictionaryComponent::Create 直接返回 NULL）
  contextual_suggestions: false    # librime 默认 false，显式锁定防预设变化
  sentence_over_completion: false  # librime 默认 false，显式锁定防预设变化
  max_phrase_length: 7
```

改完 `output\WeaselDeployer.exe /deploy` 重建 `build/xiaohe_yinxing.schema.yaml`，并**重启服务**（`RimeWithWeaselHandler::OnNotify` 只处理 `option`、不处理 `deploy`，运行中的服务持有旧 schema 缓存）。本轮已 `/q` 退出旧服务，打字时 TSF 拉起的新进程加载新方案。

### 关掉之后的行为（源码依据）

- `TableTranslator::Query`（`table_translator.cc:259`）：`enable_completion_ == false` → 只走 `dict_->LookupWords(&iter, code, false)`（**编码精确匹配**）；`if (enable_sentence_ && !translation)` 不再进 `MakeSentence`，`poet_` 也不再创建 → 候选严格只来自词库里现成的词条。
- `enable_user_dict: false` → `user_dict_` 为 NULL → `TableTranslator::Memorize` 首行 `if (!user_dict_) return false`，`encoder_` 也不会创建 → **不写用户词典、不调频、不自动造词**。实证 `xiaohe_yinxing.userdb/` 的 `.ldb/.log` 停在 08-31、log 为 0 字节。
- ☯ 两处来源都不存在 → **所有配色都不会再有太极**；09-01 留在 `brisk` 块的透明注释色可留可去（留着只是继续隐藏形码提示等其它注释，属另一件事，本轮未动）。
- 与 §十 的 `speller/auto_select: true`（四码唯一自动上屏）不冲突：那是 speller 层，独立。

### 边界（务必知道）

- 词库里没有对应编码的词，现在**完全没有候选**（以前会现拼一个带 ☯ 的句子候选）。这是需求本身，不是回归。
- 「上去」在码表里确实有 `上去<Tab>uhqu`，精确匹配时照常出候选；☯ 出现在非精确匹配的中间态 / 句子候选上。
- `enable_sentence: false` 不影响「四码唯一自动上屏」与第 5 键的 `AutoSelectAtMaxCodeLength`。
- 本轮**按用户要求未运行任何验证**（未注入按键、未跑离线引擎探针、未看运行日志），效果由用户自行实测反馈。

### 回滚

把 `output/config_backup_20261130/xiaohe_yinxing.schema.yaml.20261130-124404.bak` 覆盖回源方案 → 重新部署 → 重启服务。**未改任何 C++ 源码**，`git` 无新提交，HEAD 与二进制仍是 `0.17.4.68.c60aa56`。

---

## 十二、撤回时连带删除刚输入的空格（2026-12-03，源码级）

**需求**：上一次上屏之后紧接着输入了空格，按 Alt+` 撤回时，要把「空格 + 空格之前那次上屏」一起删掉。

### 为什么原来会删错（根因）

撤回是「← 左移 N 次 + Delete 前向删 N 次」，N = 栈顶那次上屏的 UTF-16 单元数。空格在半角／西文态下**不被 Rime 处理**：`process_key` 返回 false → TSF 放行 → 应用自己插入空格字符 → 不走 `get_commit`，`WeaselUndo::Record()` 根本收不到它。于是光标停在空格之后，而 N 不含空格：例如「你好␣」(N=2) 撤回会从位置 3 左移 2 到位置 1，删掉「好␣」，**留下「你」**。要删干净必须让 N = 上屏字符数 + 1。

### 改动（两处）

| 文件 | 改动 |
|---|---|
| `RimeWithWeasel/RimeWithWeasel.cpp` | 在 `ProcessKeyEvent` 里补记透传键：仅当 keydown、无 Ctrl/Alt 修饰、Rime 未吃键、且不是纯修饰键时，空格 → `NotePassThroughSpace()`，其它键 → `NotePassThroughOther()` |
| `WeaselUndo/WeaselUndo.h` | `Record()` 把「纯空格上屏」（全角态 punctuator 提交的 U+3000）也识别为空格；新增 `m_pendingSpace` / `m_pendingSpaceThread` / `m_textAfterCommit` 三个状态与 `std::mutex`；`UndoLast()` 在条件成立时把删除长度 +1 |

**两种空格来源统一**：半角／西文态走 `ProcessKeyEvent` 的 `!handled` 分支；全角态由 `punctuator` 以 `commit` 上屏 U+3000，走 `_Respond → Record()`。二者都只置 `m_pendingSpace`，不单独占一格撤回栈。

### 边界（务必知道）

- **只在「同一前台线程」+「上屏后没插过别的透传字符」时合并**。组字态下空格是确认候选（`handled==TRUE`），不计；空格后又打了字母／退格／方向键／回车，或换了窗口，一律退回改动前的单次撤回，**不会多删**。
- **纯修饰键与 Ctrl/Alt 组合键被忽略**：按 Alt 准备撤回热键时不能把状态清掉；单击 Ctrl 切中英也不影响。
- **幂等而非累加**：TSF 的 `OnTestKeyDown` / `OnKeyDown` 可能对同一次物理按键各送一次 `ProcessKeyEvent`，重复调用只置位。因此连续输入多个空格时只合并 1 个（宁可少删一个空格，也不能多删一个字符）。需要「多个空格全删」要另做按键去重。
- 撤回栈与空格状态被 pipe 线程（`Record` / `Note*`）和消息线程（`UndoLast`）同时访问，已用 `m_mtx` 串行化；`SendInput` 在锁外执行。
- `m_textAfterCommit` 只在下一次上屏时复位；鼠标点击移动光标无法感知（与撤回栈原有的限制一致）。
- 统计侧同步：空格此前已由 `WeaselStats::Add` 的 ascii 透传分支记过 1 字，撤回时 `Correct()` 也多扣 1 字。

### 回滚

`git revert 5531c9b` 后重新 `build.bat weasel`，重启服务即可；**未改任何配置文件**，快照与 `build/` 副本无需刷新。

### 编译验证（2026-12-03，agent 执行）

`unset HTTPS_PROXY https_proxy HTTP_PROXY http_proxy NO_PROXY no_proxy && cmd //c "build.bat weasel"`，x64 / Win32 两轮均 **0 错误**（存量警告 26 / 2，本次改动的两个文件零警告），退出码 0；完整日志 `output/build_verify_20261203.log`（`output/` 已 gitignore，不进仓）。

| 验证项 | 结果 |
|---|---|
| 产物 | `output/WeaselServer.exe` 2,354,176 B / 10:17:04（旧 2,352,128 B / 11-29 21:30），PDB 同步更新 |
| 版本资源 | 内嵌 `0.17.4.73.5531c9b`，与当前 HEAD 一致 |
| 新符号 | `output/WeaselServer.pdb` 中可搜到 `NotePassThroughSpace` / `NotePassThroughOther` |
| 实际重编 | 编译日志第 227 / 616 行显示 `RimeWithWeasel.cpp` 两轮均执行 ClCompile，非「所有输出均为最新」 |
| 运行服务 | 唯一进程 PID 20904，10:19:11 启动，路径 `output\WeaselServer.exe`；晚于 exe 生成时间，已加载新二进制 |

**DLL 无需覆盖**：`WeaselUndo.h` 只被 server 侧 `RimeWithWeasel.cpp` / `WeaselServerApp.cpp` 引用，TSF 工程不引用。全量构建虽顺带重生成 `output/weasel.dll`，`System32` / `SysWOW64` 里的旧 DLL 可继续用（两边 hash 不同属预期，别据此误判部署失败）。

> 编译只能证明新代码进入了二进制，**功能是否符合预期仍需人工实测**：打词 → 空格 → Alt+` 撤回，词与空格应一起消失；空格后又打了字母则退回原行为。

---

## 十三、托盘删除指定时段输入统计（2026-12-08，源码级）

**功能**：托盘菜单「输入统计」下新增「删除指定时段数据 (D)...」（id 40019，三语言 .rc 均已加项）：对话框首行为**日期**（预填今日，接受 `2026-12-05` / `2026/12/5` / `20261205` / `12-05` 当年），其后为起止小时（0~23，含首尾，**留空=全时段**，倒序自动交换）+「同时清零今日最快速度」。今日按小时段删除；**历史日整日删除**；日期无记录时弹窗列出最近 5 个有记录的日期。删除立即主动 Flush 落盘。

**原理**：统一入口 `WeaselStats::DeleteByDate(date, h1, h2, reset_speed)` → 命中今日时走 `DeleteHourRangeLocked`（累加区间 `hourly[h]` 得删除码点数，按占比等比扣减五类桶（floor 余差从最大桶补扣），严格保持「Σ5桶 == total == Σhourly」不变量；`correctedChars` 无小时维度保持不变（净录入随之重算）；`reset_speed` 时清零四项当日峰值并清空 30s 速度窗口（防窗口旧样本在下一次 Add 时把峰值抬回去）；命中历史日时直接从 `m_history` 删除该 `DayRecord`（历史只有日级聚合，故整日删），返回 `whole_day=true`；都未命中则 `found=false` 且不改任何数据。对话框为运行时拼装的 DLGTEMPLATE（免改 .rc 对话框资源、无多语言资源块），detached 线程 + AttachThreadInput 置前，与「输入统计」弹窗同款模式；重复点击用 atomic 守卫。配套的命令行/预演工具在仓库外的 `weasel_stats_tools/delete_stats.py`（支持历史日期整日删除与 dry-run，同款算法）。

**边界**：小时粒度仅对今日生效——历史日只有日级聚合、无小时分布，只能整日删；删除是近似的（五类桶按占比分摊，非逐字精确）；删除区间含录入、更正发生在区间外时，当日净录入可能短暂为负（跨日归档时钳 0）；更细的按分钟删除需要逐键明细，现有聚合模型不支持，故按小时粒度。

**验证**（2026-12-08，agent 本机）：离线单测 `output/verify_tools/stats_delete_test/`（stub `WeaselUserDataPath` 隔离真实数据，cl 直接编 `WeaselStats.h`）27 项断言全过：Load 回读、无命中不动、部分删除手算对照（800/210/55/120/35 −700 → 339/90/24/52/15）、倒序交换、越界裁剪、清零速度、**DeleteByDate 四态（历史整日删/重复删 found=false/今日整日删/未来日期不误删）**、Flush 落盘结构；对话框模板 10 控件经二进制自解析「控件数==cdit、字节精确消费、每项 cb=0」并成功创建（8→10 控件无错位）。`build.bat weasel` 两平台 0 错误，新改文件 0 警告；exe 内嵌版本 `0.17.4.76.ffc67fe`，PDB 含 `DeleteHourRange`/`StatsDeleteDlgProc` 符号；`_verify_menu.py` 枚举新 exe 确认三语言菜单均有 id 40019 新项。交互验收（托盘点菜单、输错值提示、删除结果弹窗）留待用户。

**回滚**：`git revert fe545f6 5e6ba1a ffc67fe 290299d` 后 `build.bat weasel`；配置零改动。

**踩坑（2026-12-09 修，提交 `5e6ba1a`）**：首版运行时 DLGTEMPLATE 的控件**对齐单位算错**——代码写 `while (words.size() & 0x3) Word(0)`，即补齐到 4 个 WORD（8 字节）；规范要求的是 **DWORD 对齐（4 字节，word 下标为偶数）**，多补的填充字让 `CreateDialogIndirectParamW` 的解析器错位。后果是**静默失败**：≥2 个控件的模板一律返回 NULL 且 `GetLastError()==0`，单控件因后面没有数据可错位而侥幸成功，把问题掩盖了两轮 —— 用户侧看到的就是「点菜单毫无反应」。

同一函数的另一个易错点（本仓库代码原本是对的，写在这里防回归）：每个 `DLGITEMTEMPLATE` 标题之后必须跟一个 `cbCreationData` WORD（无附加数据写 0），漏掉会让解析器把**下一个控件的 style 低字**当成创建数据长度。

定位方法（可复用）：用 `rc.exe` 把同一对话框写成 `.rc` 编成资源 DLL，`FindResourceW(hmod, MAKEINTRESOURCE(1), MAKEINTRESOURCE(5))`（**RT_DIALOG=5**，不是 4）取字节逐字段走查，与自己的流逐字比对；再把自建模板 dump 成二进制由 Python 独立解析，要求「控件数 == cdit、字节精确消费、每个 cb=0」。视觉验收用 `output/verify_tools/stats_delete_test/preview_dialog.cpp`（显示对话框 + `PrintWindow(PW_RENDERFULLCONTENT)` + 屏幕 BitBlt 存 BMP）。另注：`ffc67fe` 的 `LPCDLGTEMPLATE` 强转只解决 C2664 编译错误，与本次运行期失败无关。

## 十四、Ctrl+Alt+H 撤换（2026-12-12，源码级）

**功能**：热键先执行撤回，再把「另一候选」直接上屏。变量在每次上屏时重算，只覆盖实际使用的四种上屏模式：

| 上屏模式 | 变量值 |
|---|---|
| 1. 四码唯一自动上屏 | 空 |
| 2. 空格一选上屏 | 二选 |
| 3. 标点一选上屏（`AutoCommitPunct` 提交「一选+标点」） | 二选 + 同标点 |
| 4. 分号二选上屏 | 一选 |

变量为空时**只撤回、不注入探针键**；消费后立即清空。替换上屏以**新文本长度**重新压入撤回栈（原项已被 `UndoLast` 弹掉），保证紧接着 `Alt+\`` 能按新长度准确撤回；但传 `reopen_swap=false` 不再开放撤换机会（明确不做连按）。`Ctrl+/`（绑定 `send: 1`）因同属可打印非字母键，顺带按模式 2 支持。

**一次上屏只给撤换一次机会**：`WeaselUndo::m_swapAvailable` 是「最近一次上屏尚未被撤换/撤回处理」的一次性闸门，`Record()` 置位、`ConsumeSwapChance()`（撤换热键入口）原子取用并清零；用掉后热键**完全不动作**，不撤回、不注入探针、不清候选框。`Alt+\`` 普通撤回也会把机会作废；下一次上屏才重新置位。这样连续按热键不会把撤回栈里更早的上屏项逐个删掉。

**原理（两个提交，分两步编译）**

1. `3b8a6c9` 采集与比对，行为零改动：`RimeWithWeaselHandler::ProcessKeyEvent` 开头仅对 keydown 且 `keycode ∈ [0x20,0x7e]` 非字母键用 `get_context` 存「按键前候选 0/1」到本次请求的局部快照（字母 auto_select、方向键 `0xffxx`、探针键均不采集）；`_Respond` 的 `get_commit` 里 `_UpdateSwapText()` 用 `commit.text` 比对：`==cand0`→`cand1`、`==cand1`→`cand0`、`cand0+纯标点`→`cand1+同标点`、其余→空。标点尾巴用 `IsPunctTail()` 排除法判定——**不能用 `iswalnum`/`iswpunct`**，默认 C locale 下 `iswalnum(L'好')` 也是 0，会把汉字当标点。
2. `df03c31` 热键与上屏：`WeaselServerApp.cpp` 注册 `Ctrl+Alt+H`（非 SAS），`WM_HOTKEY` 分支调 `UndoLast(..., preserve_swap=true)` → `ArmSwap()` 成功才注入 `VK_SELECT` 探针；`_Respond` 仅在该探针键无真实 commit 时把变量写成 `commit=` 并 `WeaselStats::Add`，**不调 `Record()`**。

**为什么用探针键**：消息线程不能同步调 librime／等 pipe（`g_api_mutex` 在 pipe 线程，且它会回调 UI 回消息线程，互等），pipe 线程也不能 `SendInput`（撤回键同步触发 TSF → IPC → 同一 pipe 线程忙等 → 死锁）。`VK_SELECT` 是 `WeaselTSF/CandidateList.cpp:389-399` 候选点击长期在用的现成通路：TSF 收键 → 同步问 server → `_Respond` 回写 `commit=` → `Deserializer` 的 `Committer` → `_UpdateComposition` → `DoEditSession` 插文本。时序靠**前台线程消息队列 FIFO**：撤回键与探针键依次入队，每个键的 `_ProcessKeyEvent` 都同步等 server 响应，故探针的 `_Respond` 必晚于全部撤回键。

**关键陷阱：变量失效不能挂在 `NotePassThroughOther()` 上**。撤回热键注入的 `←`/`Delete`、以及 `VK_SELECT` 探针键都会走那条透传分支，但它们不改变文本内容；若在那里清变量，撤换永远不生效。因此失效判定收窄为 `ProcessKeyEvent` 里「透传了可打印 ASCII（含空格）或退格」，与统计分支同口径。另外只有 `m_swap_probe_request` 为真（探针键 keydown）的 `_Respond` 才允许 `TakeSwapCommit()`，否则撤回键自己的 `_Respond` 会抢先把新词上屏到光标原位、随后被撤回删掉。取完即清，防 `OnTestKeyDown`/`OnKeyDown` 对同一次物理键双发。

**边界**：换窗口／换程序（进程清栈、线程校验）、撤回失败、每次未命中比对的新上屏，都会清空变量并退化成「只撤回」；上屏后又打了字母／回车／退格／透传空格，或撤换机会已用过，则热键**完全不动作**（光标已不紧邻上屏文本，普通撤回会删错位置）；四码唯一自动上屏无第二候选、纯标点、第三候选、鼠标点候选、方向键高亮后标点上屏均存空。空格连带撤回与撤换互斥（透传空格会使变量失效，热键只做撤回）。撤回中和前缀补 `VK_H` keyup，否则探针键会带 Ctrl+Alt。**Chromium contentEditable 仍是撤回功能的盲区**：合成键被过滤但 TSF commit 能成功，可能出现「没删掉却插了新词」。

### 踩坑（2026-12-12 首测）：Ctrl+Alt+H 触发系统 Ctrl+Alt+Del

注册 `MOD_CONTROL|MOD_ALT, 'H'` **本身**不是 SAS（只有 Ctrl+Alt+Del 是），但 `WM_HOTKEY` 触发时用户**物理仍按着 Ctrl+Alt**；`UndoLast()` 随即在同一批 `SendInput` 里注入 `VK_LEFT`×N + `VK_DELETE`×N（撤回必须用 Delete 前向删，不能用 Backspace —— 中文 IME 态会被当「整句撤销」多吃字符，也不能用 Shift 选区），键盘驱动层把它合成 **Ctrl+Alt+Del** → 弹出安全界面。中和前缀只发 Ctrl/Alt 的 keyup，改的是逻辑键盘状态、**松不开物理键**，挡不住；补更多 keyup 同样无效。原注释「热键为 Alt+`（无 Ctrl，故 SAS 不会触发），VK_DELETE 可安全使用」的前提被新热键打破，已一并修订。

修复（`WeaselServerApp.cpp`）：`WM_HOTKEY` 撤换分支只置 `g_swap_pending` 并起 20ms 定时器（`kWeaselSwapDelayTimerId`），`WM_TIMER` 用 `GetAsyncKeyState(VK_CONTROL / VK_MENU)` 轮询物理按下位，**都松开后**才 `DoSwap()` 执行撤回 + 探针；3s（150 拍）仍不松手就放弃，变量与撤回栈都不动，松手后重按热键即可。延迟期间未向系统注入任何键，`GetAsyncKeyState` 反映真实物理状态（同文件 `OtherModifierDown()` 用的是同一通道，已实测可靠）。代价：热键响应延迟到松手（通常 <200ms）；极少数「松手后立刻打下一个字」会让撤回栈压入新项，仍按现有栈语义退化，不会乱删。`Alt+\`` 撤回无 Ctrl，不受影响。

### 踩坑（2026-12-12 复测）：只撤回、不上屏，源于 pid/tid 错配

SAS 修好后复测，四种上屏模式按热键**一律只有撤回、没有新内容上屏**。根因不在探针键或时序，而在 `WeaselUndo::SetSwapText()` 把窗口标识存错了：`::GetWindowThreadProcessId(fg, &m_swapThread)` 的**返回值才是线程 ID**，第二个参数输出的是**进程 ID**；而 `ArmSwap()` 用 `::GetWindowThreadProcessId(fg, nullptr)` 取**线程 ID** 与 `m_swapThread` 比较，不等就 `ClearSwapLocked()` 并返回 false。pid 与 tid 数值几乎必然不等 → `ArmSwap()` 恒失败 → 不注入 `VK_SELECT` → 只剩撤回。该写法类型完全合法（都是 `DWORD*`），编译器不会给任何提示，故能潜伏到人工实测。

定位手法（零插桩）：用 `C:\tmp\probe_swap_chain.py` 之类的离线探针 `ctypes.CDLL("output/rime.dll")`，复刻 `ProcessKeyEvent` 的采集闸门与 `_UpdateSwapText` 比对，先证实四种模式的变量都算对（`anui` + 空格→`暗示`、+ `,`→`暗示，`、+ `;`→`按时`，字母键→空），且 `process_key(0xFF60)` 返回 `handled=False`；则故障必在「变量→探针键」之间，逐段核对热键侧状态即可。修复只改 `SetSwapText()`：用返回值赋 `m_swapThread`，pid 另用临时变量丢弃。

### 踩坑（2026-12-12 四测）：换完按 Alt+` 撤不掉替换后的词

一次性闸门修好后，替换上屏仍不调 `Record()`：原栈顶已被 `UndoLast` 弹掉，栈里只剩更早的上屏项，于是 `Alt+\`` 会**按旧长度删掉更早的词**，而不是刚换上的词。修复：`Record(text, reopen_swap)` 加开关，探针分支调 `Record(swap_text, false)` —— 按**新文本长度**压栈（字符数、码点数与前台线程都取替换后的实际值），保证紧接的撤回准确；`reopen_swap=false` 使一次性闸门不被重新打开，连按语义不变。统计仍是 `UndoLast` 的 `Correct` + 这里的 `Add`，`Record()` 本身不重复计数。

### 踩坑（2026-12-12 三测）：换完再按会继续撤回更早的上屏

修好 pid/tid 后撤换生效，但连按热键出现「1 次撤换 + 6 次撤回 + 再按没反应」（输入 7 次上屏时）。根因不是探针链路：`TakeSwapCommit()` 只清了变量与 `m_swapPending`，**撤回栈里更早的 6 项仍在**；`DoSwap()` 第二次仍调 `UndoLast(preserve_swap=true)` 弹掉栈顶，`ArmSwap()` 因变量空返回 false → 退化成普通撤回，如此直到栈空。即「变量为空时只撤回」这条规则被**重复**施加到了同一次上屏上。

修复：`m_swapAvailable` 一次性闸门 + `ConsumeSwapChance()` 置于 `DoSwap()` 最前，闸门为 false 时**直接 return**（绝不退回 `UndoLast()`）；同时要求 `!m_textAfterCommit`，避免上屏后又插了字符时删错位置。`Record()` 每次真实上屏置位，进程变化清栈、`Alt+\`` 普通撤回、`UndoLast` 失败路径与探针键替换（`_Respond` 不调 `Record`）都不会重新开放机会。改后 7 次上屏连按 = 1 次撤换，之后 6 次无反应；再打一个新词，热键恢复可用一次。

**编译验证（2026-12-12，agent 执行）**：按「先提交再编译」避开版本戳陷阱，编译前把旧 exe 挪入 `output/_stale/` 规避 LNK1104；`unset` 大小写重复代理变量后 `cmd //c "build.bat weasel"`，日志 `output/build_verify_20261212_step2.log` 两轮 **0 错误**（存量警告 26 / 2，本次改动文件零警告），退出码 0，版本戳 `PRODUCT_VERSION=0.17.4.85.df03c31`。`WeaselServer.exe` 2,439,168 → **2,440,704 B / 14:47:15**，PDB 含 `ArmSwap` / `TakeSwapCommit` / `InvalidateSwapText` / `InjectSwapProbeKey` / `m_swap_probe_request`，`RimeWithWeasel.cpp` 与 `WeaselServerApp.cpp` 两平台均实际重编。编译后 `/q` 重启服务：PID 9060 / 14:50:43，路径 `output\WeaselServer.exe`，晚于 exe 生成时间。`WeaselUndo.h` 与 `RimeWithWeasel.h` 只被 server 侧（及 `test/TestWeaselIPC`）引用，**System32/SysWOW64 的 DLL 无需覆盖**。

**SAS 修复后的重编（提交 `085db0e`）**：同样先提交再编译、编译前 `/q` 并挪走旧 exe；日志 `output/build_verify_20261212_sasfix.log` 两轮 **0 错误**（存量警告 26 / 2，改动文件零警告），退出码 0，版本戳 `PRODUCT_VERSION=0.17.4.87.085db0e`。exe 2,440,704 → **2,441,216 B / 16:11:14**，PDB 含 `DoSwap` / `g_swap_pending` / `kSwapMaxPolls`，`WeaselServerApp.cpp` 两平台均实际重编；`/q` 后重启服务 PID 7320 / 16:13:40，路径 `output\WeaselServer.exe`，晚于 exe 生成时间。DLL 仍无需覆盖。

**pid/tid 修复后的重编（提交 `6078050`）**：日志 `output/build_verify_20261212_swapfix.log` 两轮 **0 错误**（存量警告 26 / 2，改动文件零警告），退出码 0，版本戳 `PRODUCT_VERSION=0.17.4.89.6078050`。exe 仍为 **2,441,216 B**（改为等价赋值，代码体积不变）但时间戳 **16:56:03**、内嵌版本已换；PDB 含 `ArmSwap` / `TakeSwapCommit` / `SetSwapText` / `DoSwap` / `InjectSwapProbeKey`，`RimeWithWeasel.cpp` 两平台实际重编。TSF 自动拉起服务 PID 8940 / 16:56:08，路径 `output\WeaselServer.exe`，晚于 exe 生成时间。DLL 仍无需覆盖。

**一次性闸门修复后的重编（提交 `8395c4b`）**：日志 `output/build_verify_20261212_oneshot.log` 两轮 **0 错误**（存量警告 26 / 2，本次改动文件零警告），退出码 0，版本戳 `PRODUCT_VERSION=0.17.4.91.8395c4b`。exe 仍为 **2,441,216 B**（只加一个 bool 与内联判断），时间戳 **21:48:34**、内嵌版本已换；PDB 含 `ConsumeSwapChance` / `m_swapAvailable` / `ArmSwap` / `TakeSwapCommit` / `DoSwap`，`WeaselServerApp.cpp` 与 `RimeWithWeasel.cpp` 两平台均实际重编。TSF 自动拉起服务 PID 7828 / 21:51:52，晚于 exe 生成时间。DLL 仍无需覆盖。

**替换文本入栈修复后的重编（提交 `762d934`）**：日志 `output/build_verify_20261212_recordswap.log` 两轮 **0 错误**（存量警告 26 / 2，本次改动文件零警告），退出码 0，版本戳 `PRODUCT_VERSION=0.17.4.93.762d934`。exe 仍为 **2,441,216 B**，时间戳 **22:07:18**、内嵌版本已换；`RimeWithWeasel.cpp` 两平台实际重编，PDB 含 `ConsumeSwapChance` / `m_swapAvailable` / `ArmSwap` / `TakeSwapCommit`。编译后服务未自动拉起，已手动启动 `output\WeaselServer.exe`：PID 10272 / 22:10:04，晚于 exe。DLL 仍无需覆盖。

> 编译只能证明代码进了二进制，**功能仍需人工实测**：记事本打重码四码 → 空格选一选 → `Ctrl+Alt+H` 应变二选；`,` 标点一选 → 变「二选+，」；分号二选 → 变一选；四码唯一上屏 → 只撤回；**换完再按、连按 7 次 → 只有第一次动作，之后无反应**；再打一个新词 → 热键恢复一次；空格后打字母／换窗口 → 不乱删不乱插。

**回滚**：`git revert df03c31` 后再 `git revert 3b8a6c9`，重新 `build.bat weasel`、重启服务即可；配置零改动，快照与 `build/` 副本无需刷新。

---

## 附录：本机当前状态（记录于 2026-11-30）

> 本节为 11-30 的历史快照；当前 HEAD、二进制版本与部署状态见 §十二「编译验证」。

| 项 | 值 |
|---|---|
| 源码仓库 | `weasel/`，分支 `develop`，HEAD **`c60aa56`** |
| 提交链（11-24 那轮 + 11-29） | `8280836` → `644dcef` → `33e8863` → `5dffd76` → `49b300b` → `b0eee33` → `7a2b03c` → **`c60aa56`**（撤回先清候选框） |
| 运行时二进制 | `weasel/output/WeaselServer.exe`，内嵌版本 **`0.17.4.68.c60aa56`** |
| 配置快照 | 本目录（`weasel_settings_snapshot.md` + 6 份配置文件 + `换机最小文件集/`），**已同步到 11-30 两轮改动**（源方案、方案 build 副本、换机最小文件集 3 份各刷新两次）；11-29 那轮纯源码、快照无需刷新 |
| 验收工具 | `verify_tools/`：`verify_auto_select.py`（本轮）、`verify_single_ctrl.py`、`verify_undo_candidates.py`、`verify_panel_icon_cli.py`、`verify_panel_icon_hotkey.py`、`probe_rawinput_availability.py`；踩坑反例在 `_obsolete/` |
| 改动前备份 | `config_backup_20261130/`（同日两份：`…120921.bak` 四码上屏前、`…124404.bak` 关闭临时造词前）、`config_backup_20261124/`（4 处配置）、`config_backup_20261123/`（Ctrl+/ 那轮） |
| 未解决问题 | 无（punctuator 合并告警已消除；`Ctrl+Alt+/` 已释放） |
| 本轮说明 | **11-30 两轮均为纯配置改动**：HEAD 与提交链仍停在 `c60aa56`，无新提交；`WeaselServer.exe` 未重编。旧服务已 `/q` 退出，打字时 TSF 拉起的新进程会加载新方案。第二轮（§十一）按用户要求**未运行任何验证** |

> **回滚方法**：配置类改动直接把 `config_backup_20261124/` 里的同名文件覆盖回 `%AppData%\Rime\`（源文件）与 `%AppData%\Rime\build\`（运行时副本），再重启小狼毫；源码类改动 `git revert <commit>` 后重新 `build.bat weasel`。注意 `xiaohe_yinxing.schema.yaml` 的备份分两份：`SOURCE__…bak`（源，LF 行尾）与 `…bak`（build 副本，CRLF）。



