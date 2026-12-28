# SnapKit

极简、轻量、纯绿色便携的 Windows 11 快捷工具面板（类 Quicker 体验）。

基于 **AutoHotkey v2 + WebView2 + 零构建原生 ES Modules** 构建：无 `node_modules`、无 Electron 体积负担、不写注册表，单文件 `SnapKit.exe` 仅约 **1.4 MB**；同时提供严格的 **Host-Owned UI** 插件规范，让人工或 AI 编写的每个新工具都能保持一致的 Windows 11 原生视觉体验。

## 核心特性

- **原生 Windows 11 Fluent 体验**
  - 通过 Win32 DWM 启用原生 Acrylic 亚克力毛玻璃与圆角、无边框八向自由缩放。
  - 遵循 [Windows 11 设计原则](https://learn.microsoft.com/zh-cn/windows/apps/design/design-principles)，内置等高 `SettingsCard` 设置页与 70 枚官方 [Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons)（20px Regular）。
- **极致轻量与零构建**
  - 直接复用系统自带的 WebView2 运行时，界面采用原生 HTML / CSS / ES Modules。
  - 修改 `ui/` 或 `tools/` 无需重新编译，刷新即可生效；缓存与日志统一存放在 `%LOCALAPPDATA%\SnapKit`，程序目录始终干净。
- **开箱即用的呼出与窗口控制**
  - 支持实时录制全局快捷键（免重启生效）、鼠标中键/侧键 250ms 长按防误触、全屏游戏/视频免打扰。
  - 支持跟随鼠标 / 屏幕居中 / 记住上次位置、窗口尺寸记忆、3/4 列切换、浅色/深色/跟随系统主题、顶栏图钉固定，以及不写注册表的绿色开机自启（仅写入用户启动目录快捷方式）。
- **本体管 UI，插件管逻辑（Host-Owned UI）**
  - 宿主统一负责界面渲染、控件样式与系统交互；插件仅由 `tool.json` + `main.js` 组成，放入 `tools/` 点击刷新即生效，避免插件风格割裂。

## 内置工具（`tools/`）

| 工具 | 作用域 | 模式 | 说明 |
| :--- | :--- | :--- | :--- |
| **取色** | 全局 | `view` | 屏幕吸管取色，自动复制 HEX 并展示 RGB / HSL |
| **浏览安装目录** | 全局 | `action` | 获取当前活动窗口 `.exe` 路径并在资源管理器中定位选中 |
| **解散文件夹** | 资源管理器 | `action` | 将选中文件夹内容上移至父目录，原空文件夹移入回收站 |
| **快速解压** | 资源管理器 | `action` | 智能解压压缩包（单根目录直解，多散文件自动建同名文件夹） |
| **筛选文件** | 资源管理器 | `form` | 按关键词或正则，在当前资源管理器窗口中批量高亮选中匹配项 |

## 快速开始

### 方式一：直接运行（推荐）

1. 前往本仓库 **Releases** 页面下载最新压缩包并解压到任意目录。
2. 双击 `SnapKit.exe` 启动（系统托盘会出现 SnapKit 图标）。
3. 按默认快捷键 **`Alt + Space`** 呼出面板；点击右上角齿轮图标可配置快捷键、鼠标触发、主题与开机自启。

### 方式二：从源码运行或自行打包

仓库默认不包含第三方二进制运行库。如需从源码编译 `SnapKit.exe`，请先下载以下 3 个官方文件并放入对应路径：

| 文件 | 来源 | 放置路径 |
| :--- | :--- | :--- |
| `AutoHotkey64.exe` | [AutoHotkey v2](https://www.autohotkey.com/v2/)（64 位） | `host/vendor/AutoHotkey64.exe` |
| `Ahk2Exe.exe` | [Ahk2Exe Releases](https://github.com/AutoHotkey/Ahk2Exe/releases) | `host/vendor/Compiler/Ahk2Exe.exe` |
| `WebView2Loader.dll` | [thqby/ahk2_lib](https://github.com/thqby/ahk2_lib)（64 位） | `host/vendor/WebView2/64bit/WebView2Loader.dll` |

放置完成后，双击 `host\打包SnapKit.bat`，约 2 秒即可生成带内嵌图标和 DLL 的独立 `SnapKit.exe`。

## 扩展新插件

- **方式一：面板内一键引导 AI 生成（推荐）**
  - 点击面板顶部栏的 **`+`（AI 创建插件）** 按钮，输入你的工具需求，选择「本地 AI 助手」或「网页聊天 AI」，一键复制规范化提示词发给任意 AI 即可生成插件。
- **方式二：手动编写**
  - 先阅读 [`PLUGIN_SPEC.md`](./PLUGIN_SPEC.md)，参考 `_templates/` 中的标准模板（`01-action` / `02-form` / `03-view`），在 `tools/<plugin-id>/` 下创建 `tool.json` 和 `main.js`。
- **热更新与排错**
  - 新增或修改 `tools/`、`ui/` 无需重新打包 `SnapKit.exe`，点击面板右上角刷新按钮即可生效。
  - 若新插件未显示，可查看 `%LOCALAPPDATA%\SnapKit\plugin-errors.log` 定位具体校验报错。

## 目录结构

```text
snapkit/
├── SnapKit.exe             # 独立可执行主程序（通过 Releases 分发）
├── config.example.json     # 默认配置模板（首次运行自动生成 config.json）
├── PLUGIN_SPEC.md          # 插件开发规范（供人工与 AI 共同遵守）
├── LICENSE                 # MIT 开源协议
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

## 致谢与协议

- [AutoHotkey v2](https://www.autohotkey.com/v2/) & [Ahk2Exe](https://github.com/AutoHotkey/Ahk2Exe)
- [thqby/ahk2_lib (WebView2.ahk)](https://github.com/thqby/ahk2_lib)
- [Microsoft Fluent UI System Icons](https://github.com/microsoft/fluentui-system-icons)

本项目基于 [MIT License](./LICENSE) 开源。
