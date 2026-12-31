<p align="center">
  <img src="assets/icon-256.png" width="96" height="96" alt="SnapKit Icon" />
</p>

<h1 align="center">SnapKit</h1>

<p align="center">
  极简、超轻量、纯绿色便携的 Windows 11 快捷工具面板（类 Quicker 体验）<br/>
  C++17 + Direct2D / DirectWrite + QuickJS-NG · 零 WebView2 · 单文件 1.75 MB · 为 AI 生成插件而生
</p>

<p align="center">
  <a href="https://github.com/say007go/SnapKit">GitHub 仓库</a> ·
  <a href="#ai-生成插件核心亮点">AI 生成插件</a> ·
  <a href="#核心特性">核心特性</a> ·
  <a href="#内置插件">内置插件</a> ·
  <a href="#快速开始">快速开始</a> ·
  <a href="#从源码构建">从源码构建</a>
</p>

---

## AI 生成插件（核心亮点）

传统效率工具的插件往往门槛高、界面风格五花八门。SnapKit 从底层架构上专门为 **AI 协作扩展** 而设计，让你用**一句话描述需求**，就能让任意 AI 稳定生成与系统 100% 风格统一的新插件：

### 1. 为什么 AI 写 SnapKit 插件不容易“写歪”？
- **本体垄断 UI（Host-Owned UI）**：插件**严禁**写任何 HTML、CSS 或操作 DOM，所有按钮、表单、结果卡片、表格与提示弹窗均由 SnapKit 原生 Direct2D 引擎按 Windows 11 Fluent 规范统一渲染，彻底告别 AI 乱写样式导致的审美割裂。
- **极简双文件契约**：每个插件只需 `data/plugins/<plugin-id>/plugin.json` + `main.js` 两个文件，内嵌 **QuickJS-NG** 引擎直接执行标准 ES Modules，零 `node_modules`、零构建、零外部运行环境假设，放入即生效。
- **强约束白名单与清晰排错**：内置 72 枚编译期矢量化的官方 Fluent 图标（70 枚插件白名单 + 面板控制图标）、声明式权限校验（`clipboard` / `fs` / `trash` / `reveal` / `explorer` / `color` / `exec` / `url` / `keys` / `http`）与强制回收站安全删除铁律；若插件不合规，宿主的 `%LOCALAPPDATA%\SnapKit\plugin-errors.log` 会直接给出中文报错原因。

### 2. 面板内置「+ AI 创建插件」一键引导
点击「插件」页顶部栏的 **`+`** 按钮，输入你想做的插件（例如*“把选中的 PNG 批量转为 JPG”*、*“格式化剪贴板 JSON”*、*“一键复制选中文件的路径”*），按你的使用习惯选择两种模式之一：

| 模式 | 适用工具 | 工作流 |
| :--- | :--- | :--- |
| **本地 AI 助手** | Claude Code / Cursor / Antigravity / Gemini CLI 等 | 自动注入本机真实目录、插件路径、现有 ID 及规范文件位置；粘贴给 AI 后自动写文件，点「刷新插件」立即可用 |
| **网页聊天 AI** | Gemini / ChatGPT / DeepSeek 等网页对话 | 提示词自包含完整 `plugin.json`、`inputs`、`api`、`output` 精确契约；AI 直接输出代码 + **UTF-8 无 BOM 一键 PowerShell 落盘命令**，复制运行即可安装 |

> 也可以手动开发：阅读 [`PLUGIN_SPEC.md`](./PLUGIN_SPEC.md)，参考 `_templates/` 中的 3 套标准模板（`01-action` / `02-form` / `03-view`）在 `data/plugins/` 下创建插件，修改 `data/plugins/` 无需重新编译 `SnapKit.exe`。

---

## 核心特性

- **极致轻量与零 WebView2 依赖（v2 原生重构）**
  - 纯 **C++17 + Win32 + Direct2D / DirectWrite + QuickJS-NG** 静态编译，单文件 `SnapKit.exe` 仅 **1.75 MB**，**单进程、0 子进程**。
  - **实测内存占用**（相比 v1 WebView2 时代 176 MB 私有内存压降 **93%–98%**）：
    - 冷启动常驻托盘：**~2.0 MB** 私有内存（工作集 **< 0.1 MB**）
    - 面板展开渲染中：**~12 MB** 私有内存（采用软件 Direct2D 目标避免加载 40 MB 独立显卡驱动）
    - 隐藏面板后自动释放渲染目标并裁剪工作集：工作集回落至 **~1.4 MB**，再次呼出瞬开无延迟。
  - 运行错误日志隔离在 `%LOCALAPPDATA%\SnapKit`，程序目录始终干净。
- **原生 Windows 11 Fluent 质感**
  - 通过 Win32 DWM 启用原生 Acrylic 亚克力毛玻璃、圆角与无边框八向自由缩放；内置等高 44px `SettingsCard` 设置页、轻量化 Fluent 覆盖滚动条、深浅色同步的弹出/托盘菜单与官方 [Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons)（20px 矢量路径）。
  - 表单与快捷方式搜索使用原生 Win32 `EDIT` 控件，支持多字段 `Tab` 切换、中文输入法（IME）面板内跟随与深浅色主题同步；快捷方式图标采用高 DPI 预乘 Alpha 缓存，暗色毛玻璃下清晰无毛边。
- **顺手的呼出、稳定与场景适配**
  - **多种呼出与低干扰架构**：支持实时录制全局组合键、**单按 / 双击修饰键**（`Ctrl` / `Alt` / `Shift`，自动防 `Ctrl+C`/`Alt+Tab`/`Shift+Ctrl` 误触）以及鼠标中键 / 侧键 250ms 长按触发；独立钩子线程并按需挂载鼠标钩子，插件在工作线程异步执行不卡顿系统输入，全屏游戏/视频免打扰直接放行按键与侧键。
  - **上下文智能排序与实用细节**：全局插件固定置顶保持肌肉记忆，下方仅显示匹配当前前景应用的专属插件，插件卡片支持组内左键拖拽排序（置灰插件也可排序，顺序保存在 `data/config.json`）；支持跟随鼠标 / 居中 / 记住上次位置（跨多屏不同 DPI 自动适配、断屏防越界）、窗口尺寸记忆、自动 / 3–6 列切换（窄窗口软保底防挤爆）、浅色/深色/跟随系统主题、顶栏图钉固定、重复启动自动唤出已有面板，以及不写注册表的绿色开机自启。
  - **原生适配 Arke 文件管理器**：除 Windows 原生资源管理器（含 Win11 多标签与桌面）外，已通过 Arke 官方 `WM_COPYDATA` JSON 协议原生适配 [Arke](https://github.com/Koimsurai/Arke)（含多窗口、多标签、双栏视图与搜索结果）；所有声明 `apps: ["explorer.exe"]` 的文件管理器插件（含「筛选文件」多选与「互换文件名」回选）开箱即用，且「浏览安装目录 / 打开所在位置 / 打开插件目录」在检测到运行中的 Arke 时自动在新标签页打开，未使用 Arke 时零额外开销、完全回退系统资源管理器。

---

## 面板切换

在「设置 → 面板与外观 → 默认面板」中选择每次唤出时显示「插件」或「快捷」。未设置时显示「插件」。

在标题栏滚动鼠标滚轮、在面板上双指横滑，或右键单击正文空白处（触控板双指轻点），都能切换面板。正文纵向滚动仍用于浏览内容。触控板手势取决于系统的横向滚动和辅助点击设置。

## 快捷方式

切换到「快捷」页，点击右上角的 **+** 选择文件、程序或文件夹，也可以直接从资源管理器拖入多个项目。单击打开，拖到另一个图标上排序。直接输入名称片段即可搜索，Enter 打开首个匹配项，Esc 清空搜索。右键可重命名、打开所在位置、复制绝对路径、移动分组或移除。目标为有效 .exe 的快捷方式还可选择「以管理员身份运行」，仅本次请求授权。取消授权后不执行其他操作。只有打开时发现目标不存在，才会提示重新定位、移除快捷方式或取消。移除会删除快捷方式目录中对应的 .lnk，目标文件保留。

文件、文件夹和程序会在 `data/shortcuts/` 下生成 Windows 原生快捷方式。拖入已有 .lnk 时复制原文件，保留参数和自定义图标。可在资源管理器中修改快捷方式属性、重命名或增删文件。排序由同目录的 order.json 记录。

### 快捷方式分组

右键标题文字可在对应分组中添加文件、程序或文件夹，也可打开该分组的目录。右键标题右侧空白仍切换面板。顶部「+」和外部拖入默认添加到「常用」。新建文件夹后请先刷新。

右键单击快捷页的刷新按钮，打开 data/shortcuts。在这里建一级文件夹，把 .lnk 移进去，再左键刷新。根目录的快捷方式显示在置顶的「常用」中。没有快捷方式的分组自动隐藏，二级及更深目录不参与展示。

悬停分组标题并上下拖动可排序，移到面板上下边缘可自动滚动。新文件夹按名称追加，清空文件夹仍保留原顺序。组内拖动图标可排序，右键快捷方式，选择「移动到」可移到常用或其他一级文件夹，空文件夹也可选。同名文件会自动编号。搜索覆盖所有分组，搜索时暂停排序。

## 数据目录与升级

便携版由 SnapKit.exe 和 data 组成。设置中的「打开数据目录」可直接定位到 data。两页的刷新按钮均支持左键重新加载、右键打开对应目录。

- data/config.json 保存面板设置。
- data/plugins/ 下每个插件包含 plugin.json 和 main.js。
- data/shortcuts/ 存放个人快捷方式。跨电脑迁移后，目标丢失时可点击快捷方式重新定位。自定义图标路径请在 Windows 快捷方式属性中修改。

升级前退出旧版并备份整个目录。在原目录启动新版，程序会复制旧配置、转换 tools 下的插件清单并导入 shortcuts.json。已有同名插件优先保留。旧文件仍可用于回退，导入标记避免重复迁移。仅替换程序时请保留 data，分享软件请使用不含个人数据的发行包。

## 内置插件

| 插件 | 作用域 | 模式 | 说明 |
| :--- | :--- | :--- | :--- |
| **取色** | 全局 | `view` | 原生屏幕取色吸管，自动复制 HEX 并展示 RGB / HSL |
| **浏览安装目录** | 全局 | `action` | 获取当前活动窗口 `.exe` 路径并在资源管理器中定位选中 |
| **解散文件夹** | 资源管理器 | `action` | 将选中文件夹内容上移至父目录，原空文件夹安全移入回收站 |
| **快速解压** | 资源管理器 | `action` | 智能解压压缩包（单根目录直解，多散文件自动建同名文件夹） |
| **文档图压缩** | 资源管理器 | `form` | 将选中 Word / PPT 内嵌图片压缩至目标 PPI（支持 `.docx`/`.pptx`/`.doc`/`.ppt`，Python+Pillow 优先，无环境自动回退 Windows 原生） |
| **筛选文件** | 资源管理器 | `form` | 按关键词或正则表达式，在当前资源管理器窗口中批量高亮选中匹配项 |
| **文件路径** | 资源管理器 | `view` | 复制选中项的绝对路径，并可一键复制文件名、主名或当前目录 |
| **互换文件名** | 资源管理器 | `action` | 互换选中的两个文件主名（保留后缀）或两个文件夹名称 |
| **清除格式** | Obsidian | `action` | 清除 Obsidian 中选中文字的标题、加粗、高亮、HTML 样式与代码格式 |

---

## 快速开始

1. 前往本仓库 **Releases** 页面下载最新压缩包并解压到任意可写目录（或按下方步骤从源码编译）。
2. 双击 `SnapKit.exe` 启动，系统托盘会出现 SnapKit 图标。
3. 按默认快捷键 **`Alt + Space`** 呼出面板；点击右上角齿轮图标可自由修改快捷键（支持双击 `Ctrl`）、鼠标触发、主题与开机自启。
4. 点击「插件」页顶栏 **`+`** 按钮即可开始用 AI 扩展你的专属快捷工具。

---

## 从源码构建

需要 **LLVM-MinGW (UCRT x86_64)** 工具链（`clang` / `clang++` / `windres` / `llvm-ar`）：

```powershell
# 将 LLVM-MinGW 的 bin 目录加入 PATH，或设置环境变量 $env:LLVM_MINGW_BIN
pwsh -ExecutionPolicy Bypass -File build.ps1
```

脚本会自动编译并缓存 `build_cache/libquickjs.a`，链接生成根目录 `SnapKit.exe`（约 1.74 MB），并自动运行 `--test`（插件加载、QuickJS ES Module 异步执行、权限隔离与热键解析测试）和 `--smoke`（Direct2D 渲染冒烟测试）。

---

## 目录结构

```text
snapkit/
├── SnapKit.exe             # 单文件原生可执行主程序（通过 Releases 分发）
├── build.ps1               # 一键编译与自测脚本（LLVM-MinGW C++17）
├── config.example.json     # 默认配置模板（首次运行自动生成 data/config.json）
├── PLUGIN_SPEC.md          # 插件开发规范（供人工与 AI 共同遵守）
├── LICENSE                 # MIT 开源协议
├── assets/
│   └── icon-256.png        # 应用图标展示素材
├── schemas/
│   └── plugin.schema.json    # plugin.json 校验 Schema
├── _templates/             # 3 种标准插件模板（01-action / 02-form / 03-view）
├── data/plugins/           # 正式插件目录（放入即生效，无需重新编译）
└── src/
    ├── app.cpp             # WinMain、托盘、全局键盘/鼠标钩子、Acrylic 窗口与 --test/--smoke
    ├── core.hpp            # UTF-8/16、零依赖 JSON、Config、插件扫描与校验
    ├── sys.hpp             # 剪贴板、文件系统、回收站、Shell COM、WinHTTP、原生取色吸管
    ├── js_engine.hpp       # QuickJS-NG ES Module 运行时与声明式权限 API 绑定
    ├── migration.hpp       # 旧版配置、插件和快捷方式迁移
    ├── shortcuts.hpp       # Windows 原生快捷方式和排序
    ├── shortcut_panel.inc  # 快捷方式交互与绘制
    ├── d2d.hpp             # Direct2D / DirectWrite 渲染器、Fluent 2 主题与矢量图标缓存
    ├── ui.hpp              # 面板 UI（网格 / 表单 / 4种结果视图 / 设置页 / AI 创建插件引导）
    ├── icons.inc           # 72 枚编译期矢量化的官方 Fluent 图标数据
    ├── app.rc / app.manifest / snapkit.ico
    └── vendor/quickjs/     # QuickJS-NG v0.9.0 源码（MIT）
```

---

## 开源许可与致谢

- 本项目采用 [MIT License](./LICENSE) 开源。
- [QuickJS-NG](https://github.com/quickjs-ng/quickjs) (MIT)
- [Microsoft Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons) (MIT)

---

## 开发者信息

- **开发者**：圣婴
- **微信**：`say007go`
- **项目地址**：https://github.com/say007go/SnapKit
