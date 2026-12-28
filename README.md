<p align="center">
  <img src="assets/icon-256.png" width="96" height="96" alt="SnapKit Icon" />
</p>

<h1 align="center">SnapKit</h1>

<p align="center">
  极简、轻量、纯绿色便携的 Windows 11 快捷工具面板（类 Quicker 体验）<br/>
  AutoHotkey v2 + WebView2 + 零构建原生 ES Modules · 单文件 ~1.4 MB · 为 AI 生成插件而生
</p>

<p align="center">
  <a href="https://github.com/say007go/SnapKit">GitHub 仓库</a> ·
  <a href="#ai-生成插件核心亮点">AI 生成插件</a> ·
  <a href="#核心特性">核心特性</a> ·
  <a href="#内置工具">内置工具</a> ·
  <a href="#快速开始">快速开始</a> ·
  <a href="#从源码构建">从源码构建</a>
</p>

---

## AI 生成插件（核心亮点）

传统效率工具的插件往往门槛高、界面风格五花八门。SnapKit 从底层架构上专门为 **AI 协作扩展** 而设计，让你用**一句话描述需求**，就能让任意 AI 稳定生成与系统 100% 风格统一的新工具：

### 1. 为什么 AI 写 SnapKit 插件不容易“写歪”？
- **本体垄断 UI（Host-Owned UI）**：插件**严禁**写任何 HTML、CSS 或操作 DOM，所有按钮、表单、结果卡片、表格与提示弹窗均由 SnapKit 本体按 Windows 11 Fluent 规范统一渲染，彻底告别 AI 乱写样式导致的审美割裂。
- **极简双文件契约**：每个插件只需 `tools/<plugin-id>/tool.json` + `main.js` 两个文件，零 `node_modules`、零构建、零外部运行环境假设，放入即生效。
- **强约束白名单与清晰排错**：内置 70 枚官方 Fluent 图标白名单、声明式权限校验（`clipboard` / `fs` / `trash` / `reveal` / `explorer` / `color` / `exec` / `url` / `keys` / `http`）与强制回收站安全删除铁律；若插件不合规，宿主的 `%LOCALAPPDATA%\SnapKit\plugin-errors.log` 会直接给出中文报错原因。

### 2. 面板内置「+ AI 创建插件」一键引导
点击面板顶部栏的 **`+`** 按钮，输入你想做的小工具（例如*“把选中的 PNG 批量转为 JPG”*、*“格式化剪贴板 JSON”*、*“一键复制选中文件的路径”*），按你的使用习惯选择两种模式之一：

| 模式 | 适用工具 | 工作流 |
| :--- | :--- | :--- |
| **本地 AI 助手** | Claude Code / Cursor / Antigravity / Gemini CLI 等 | 自动注入本机真实目录、插件路径、现有 ID 及规范文件位置；粘贴给 AI 后自动写文件并做语法自检，点「刷新插件」立即可用 |
| **网页聊天 AI** | Gemini / ChatGPT / DeepSeek 等网页对话 | 提示词自包含完整 `tool.json`、`inputs`、`api`、`output` 精确契约；AI 直接输出代码 + **UTF-8 无 BOM 一键 PowerShell 落盘命令**，复制运行即可安装 |

> 也可以手动开发：阅读 [`PLUGIN_SPEC.md`](./PLUGIN_SPEC.md)，参考 `_templates/` 中的 3 套标准模板（`01-action` / `02-form` / `03-view`）在 `tools/` 下创建插件，修改 `tools/` 无需重新打包 `SnapKit.exe`。

---

## 核心特性

- **原生 Windows 11 Fluent 质感**
  - 通过 Win32 DWM 启用原生 Acrylic 亚克力毛玻璃与圆角、无边框八向自由缩放。
  - 遵循 [Windows 11 设计原则](https://learn.microsoft.com/zh-cn/windows/apps/design/design-principles)，内置等高 44px `SettingsCard` 设置页与官方 [Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons)（20px Regular / Filled）。
- **极致轻量与零构建便携**
  - 复用系统自带的 WebView2 运行时，界面为原生 HTML / CSS / ES Modules，单文件 `SnapKit.exe` 约 **1.4 MB**。
  - **三级内存压缩机制**：冷启动零 WebView2 进程（常驻仅 **~6 MB** 私有内存）；呼出时按需启动精简内核（禁用独立 GPU 渲染与冗余后台服务，活跃内存近乎腰斩）；隐藏 3 秒自动挂起降载，闲置 5 分钟自动释放 WebView2 进程树回归 ~6 MB。
  - 修改 `ui/` 或 `tools/` 无需编译，刷新即可生效；运行缓存与错误日志隔离在 `%LOCALAPPDATA%\SnapKit`，程序目录始终干净。
- **顺手的呼出与场景适配**
  - **多种呼出方式**：支持实时录制全局组合键、**双击修饰键**（双击 `Ctrl` / `Alt` / `Shift`，自动防 `Ctrl+C`/`Alt+Tab` 误触），以及鼠标中键 / 侧键 250ms 长按触发。
  - **上下文智能排序**：全局工具固定置顶保持肌肉记忆，下方仅显示匹配当前前景应用的专属工具，不匹配进程的插件自动隐藏。
  - **实用细节完备**：多显示器全屏游戏/视频免打扰、跟随鼠标 / 居中 / 记住上次位置（断开外接屏自动回主屏防越界）、窗口尺寸记忆、3/4 列切换、浅色/深色/跟随系统主题、顶栏图钉固定（切换实心高亮态），以及不写注册表的绿色开机自启。

---

## 内置工具

| 工具 | 作用域 | 模式 | 说明 |
| :--- | :--- | :--- | :--- |
| **取色** | 全局 | `view` | 屏幕吸管取色，自动复制 HEX 并展示 RGB / HSL |
| **浏览安装目录** | 全局 | `action` | 获取当前活动窗口 `.exe` 路径并在资源管理器中定位选中 |
| **解散文件夹** | 资源管理器 | `action` | 将选中文件夹内容上移至父目录，原空文件夹安全移入回收站 |
| **快速解压** | 资源管理器 | `action` | 智能解压压缩包（单根目录直解，多散文件自动建同名文件夹） |
| **筛选文件** | 资源管理器 | `form` | 按关键词或正则表达式，在当前资源管理器窗口中批量高亮选中匹配项 |

---

## 快速开始

1. 前往本仓库 **Releases** 页面下载最新压缩包并解压到任意可写目录（或按下方步骤从源码打包）。
2. 双击 `SnapKit.exe` 启动，系统托盘会出现 SnapKit 图标。
3. 按默认快捷键 **`Alt + Space`** 呼出面板；点击右上角齿轮图标可自由修改快捷键（支持双击 `Ctrl`）、鼠标触发、主题与开机自启。
4. 点击顶栏 **`+`** 按钮即可开始用 AI 扩展你的专属快捷工具。

---

## 从源码构建

仓库默认不包含第三方二进制运行库。如需修改宿主程序或自行编译 `SnapKit.exe`，请先准备以下 3 个官方文件放入对应路径：

| 文件 | 来源 | 放置路径 |
| :--- | :--- | :--- |
| `AutoHotkey64.exe` | [AutoHotkey v2](https://www.autohotkey.com/v2/)（64 位） | `host/vendor/AutoHotkey64.exe` |
| `Ahk2Exe.exe` | [Ahk2Exe Releases](https://github.com/AutoHotkey/Ahk2Exe/releases) | `host/vendor/Compiler/Ahk2Exe.exe` |
| `WebView2Loader.dll` | [thqby/ahk2_lib](https://github.com/thqby/ahk2_lib)（64 位） | `host/vendor/WebView2/64bit/WebView2Loader.dll` |

放置完成后，双击 `host\打包SnapKit.bat`，约 2 秒即可在项目根目录生成带内嵌图标和 DLL 的独立 `SnapKit.exe`。

---

## 目录结构

```text
snapkit/
├── SnapKit.exe             # 独立可执行主程序（通过 Releases 分发）
├── config.example.json     # 默认配置模板（首次运行自动生成 config.json）
├── PLUGIN_SPEC.md          # 插件开发规范（供人工与 AI 共同遵守）
├── LICENSE                 # MIT 开源协议
├── assets/
│   └── icon-256.png        # 应用图标展示素材
├── schemas/
│   └── tool.schema.json    # tool.json 校验 Schema
├── _templates/             # 3 种标准插件模板（01-action / 02-form / 03-view）
├── tools/                  # 正式插件目录（放入即生效，无需重打包）
├── ui/                     # 零构建 Win11 Fluent 界面（HTML / CSS / ES Modules / 官方图标）
└── host/
    ├── SnapKit.ahk         # AutoHotkey v2 + WebView2 宿主主程序
    ├── 打包SnapKit.bat     # 一键编译脚本（修改 host/ 后重新生成根目录 SnapKit.exe）
    ├── snapkit.ico         # 多尺寸透明应用图标
    ├── lib/Json.ahk        # 零依赖 JSON 解析器
    └── vendor/             # WebView2 AHK 桥接库（源码构建时需放入运行库与编译器）
```

---

## 开源许可与致谢

- 本项目采用 [MIT License](./LICENSE) 开源。
- [AutoHotkey v2](https://www.autohotkey.com/v2/) & [Ahk2Exe](https://github.com/AutoHotkey/Ahk2Exe)
- [thqby/ahk2_lib (WebView2.ahk)](https://github.com/thqby/ahk2_lib)
- [Microsoft Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons)

---

## 开发者信息

- **开发者**：圣婴
- **微信**：`say007go`
- **项目地址**：https://github.com/say007go/SnapKit
