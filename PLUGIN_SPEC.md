# SnapKit 插件开发规范（PLUGIN_SPEC）

> **致开发者与 AI Agent**：本规范是 SnapKit 插件系统的唯一权威契约。任何新增或修改的插件必须严格遵守本文件与 `schemas/plugin.schema.json`，不符合规范的插件将被软件本体拒绝加载。

## 1. 核心铁律（不可违反）

1. **本体垄断 UI（Host-Owned UI）**
   * **禁止**插件包含任何 `.html`、`.css` 文件或自行创建窗口、操作 DOM、注入样式。
   * 所有按钮、表单、结果视图、错误提示与通知均由 SnapKit 本体按 Windows 11 Fluent 规范统一渲染。
2. **纯 JS 单文件运行时**
   * 每个插件目录只包含 `plugin.json` 与 `main.js`（由本体内置 **QuickJS-NG** ES Module 运行时单文件加载，不支持相对路径 `import` 同级 `.js` 文件；为纯 ES2023 环境，无浏览器 `window`/`document`/`fetch` 或 Node.js 内置模块，网络请求请统一使用 `api.http.fetch`）。
   * **禁止**引入外部 npm 依赖或 `node_modules`，**禁止**假设用户安装了 Python / Node 等外部环境。
   * 如确需调用本机命令行工具（如 `tar.exe`、`7z.exe`、`ffmpeg.exe`），必须通过受控的 `api.exec()` 调用，并在 `plugin.json` 中显式声明 `"exec"` 权限。
3. **安全删除原则**
   * 任何涉及删除用户文件或文件夹的逻辑，**必须**调用 `api.trash(path)` 将目标移入系统回收站，**严禁**执行不可恢复的永久删除。
4. **图标与文案克制**
   * `icon` 字段**只能**填写第 6 节白名单中的 Fluent UI System Icons 名称；**禁止**使用 Emoji、图片路径或自定义颜色。
   * 文案遵循 Win11 “冷静、简洁”原则：按钮名简洁直观，提示语不带 Emoji、不堆砌感叹号。

## 2. 目录结构与命名

插件放置在运行目录下的 `data/plugins/` 中，**一个子文件夹即一个独立插件**，支持热重载：

```text
data/plugins/
  <plugin-id>/
    plugin.json     # 必填：插件清单、交互模式、表单定义与权限声明
    main.js       # 必填：导出 run() 函数
```

* `<plugin-id>` 必须使用小写 `kebab-case`（如 `color-picker`、`dissolve-folder`），且与 `plugin.json` 中的 `id` 完全一致。

## 3. `plugin.json` 清单规范

完整机器校验定义见 [`schemas/plugin.schema.json`](./schemas/plugin.schema.json)。

| 字段 | 类型 | 必填 | 说明 |
| :--- | :--- | :--- | :--- |
| `id` | `string` | 是 | 唯一标识，小写字母、数字和连字符（`^[a-z0-9]+(-[a-z0-9]+)*$`），须与目录名一致 |
| `name` | `string` | 是 | 显示在面板上的工具名。建议 **2–6 个汉字**（或 ≤ 14 英文字符），采用“动词+名词”结构 |
| `description` | `string` | 否 | 一句话用途说明，用于鼠标悬停 Plugintip（≤ 40 字符） |
| `icon` | `string` | 是 | 必须在第 6 节内置 Fluent 图标白名单中 |
| `category` | `string` | 否 | 分组标签，如 `"全局"`、`"文件"`、`"文本"`、`"开发"` |
| `apps` | `string[]` | 是 | 生效的进程名列表。`["*"]` 表示全局显示；`["explorer.exe"]` 表示文件管理器场景（自动兼容 Windows 资源管理器与 Arke）；也可显式指定如 `["arke.exe"]` 仅在单一进程生效（不区分大小写） |
| `require` | `string[]` | 否 | 触发前置条件，可选值：`"clipboard"`、`"files"`、`"folders"`、`"explorer_dir"`（`"selection"` 暂未自动采集，请勿使用）。不满足时按钮置灰并提示原因 |
| `mode` | `string` | 是 | 交互模式，仅允许 `"action"`、`"form"`、`"view"` 三种 |
| `inputs` | `object[]` | `form` 时必填 | 声明式表单项列表（最多 5 项），由本体自动渲染为 Win11 风格表单 |
| `permissions` | `string[]` | 否 | 所需能力权限声明：`clipboard`、`fs`、`trash`、`reveal`、`explorer`、`color`、`exec`、`http`、`keys`、`url` |

### `inputs` 表单项允许的控件类型

仅允许以下 6 种标准控件：

* `text`：单行文本输入（支持 `placeholder`、`default`、`required`）
* `textarea`：多行文本输入（支持 `placeholder`、`default`、`required`）
* `number`：数字输入（支持 `min`、`max`、`step`、`default`、`required`）
* `select`：下拉单选（必填 `options: [{ value, label }]`，支持 `default`）
* `toggle`：开关（`default: true | false`）
* `path`：文件或文件夹路径选择（支持 `pathKind: "file" | "folder"`、`required`）

## 4. Windows 11 Fluent 设计与文案约束

虽然 UI 由本体统一渲染，但插件提供的文字与数据仍须符合 Win11 视觉基调：

* **按钮文案**：简洁明确，如 `取色`、`浏览安装目录`、`解散文件夹`、`快速解压`、`筛选文件`。
* **表单克制**：单个 `form` 插件不超过 **5 个输入项**；最常用的字段排第一并支持回车直接提交。
* **图标规范**：本体固定使用 `20px` Regular 风格单色图标（`currentColor`），悬停或激活态可切换为 Filled 风格；插件不得指定图标颜色。
* **反馈语气**：Toast 和错误文案直接说明结果或原因，例如 `"已复制 #0078D4"`、`"未选中任何文件夹"`，不使用 Emoji 或夸张措辞。

## 5. `main.js` 运行时契约

每个 `main.js` 必须且只需导出一个异步函数 `run`：

```js
/**
 * @param {object} params
 * @param {SnapContext} params.context - 唤起瞬间采集的系统上下文
 * @param {Record<string, any>} params.inputs - form 模式下用户填写的表单值（非 form 模式为空对象）
 * @param {SnapApi} params.api - 本体注入的受控能力 SDK
 * @returns {Promise<SnapResult>}
 */
export async function run({ context, inputs, api }) {
  // ...
}
```

### 5.1 `context` 上下文对象（只读）

| 属性 | 类型 | 说明 |
| :--- | :--- | :--- |
| `appName` | `string` | 唤起前活动窗口的进程名（如 `"explorer.exe"`、`"Code.exe"`） |
| `appPath` | `string \| null` | 唤起前活动窗口的可执行文件完整路径 |
| `windowTitle` | `string` | 唤起前活动窗口标题 |
| `explorerDir` | `string \| null` | 若活动窗口为受支持的文件管理器（Windows 资源管理器或 Arke 文件夹视图），当前激活标签页/分栏所在的目录路径 |
| `files` | `string[]` | 文件管理器中当前选中的文件/文件夹完整路径数组 |
| `selection` | `string` | 预留字段（当前版本暂未自动采集，默认为空字符串；请勿在 `require` 中依赖它） |
| `clipboard` | `string` | 当前剪贴板纯文本内容 |

### 5.2 `api` 宿主能力 SDK

调用某类能力前，须在 `plugin.json` 的 `permissions` 中声明对应权限：

* `api.clipboard.readText()` / `api.clipboard.writeText(text)`（权限：`clipboard`）
* `api.fs.listDir(dirPath)` -> `Promise<Array<{ name, path, isDir, size }>>`（权限：`fs`）
* `api.fs.stat(path)` -> `Promise<{ exists, isDir, size }>`（权限：`fs`）
* `api.fs.move(srcPath, destPath)` / `api.fs.mkdir(dirPath)` / `api.fs.exists(path)`（权限：`fs`）
* `api.fs.readText(path)` / `api.fs.writeText(path, content)`（权限：`fs`）
* `api.trash(path)` -> 将文件或文件夹安全移入回收站（权限：`trash`）
* `api.reveal(path)` -> 打开资源管理器并高亮定位目标文件（权限：`reveal`）
* `api.explorer.select(fileNames)` -> 在当前活动资源管理器标签页中批量选中指定文件名（权限：`explorer`）
* `api.pickColor()` -> 启动屏幕吸管取色，返回 `{ hex, rgb, hsl } | null`（权限：`color`）
* `api.exec(command, args, options?)` -> 静默无黑框执行外部命令，返回 `{ code, stdout, stderr }`；`options` 支持 `{ cwd?, timeoutMs? }`（默认 60000ms，上限 300000ms）（权限：`exec`）
* `api.openUrl(url)` -> 使用系统默认浏览器打开 `http://` 或 `https://` 链接（权限：`url`）
* `api.sendKeys(shortcut)` / `api.pasteText(text)` -> 向原窗口发送快捷键或粘贴文本（权限：`keys`）
* `api.http.fetch(url, options?)` -> 发起网络请求，返回 `Promise<{ ok, status, text(), json() }>`（权限：`http`）

### 5.3 标准返回值 `SnapResult`

执行失败统一返回：

```js
return { ok: false, message: "具体且可操作的错误原因" };
```

执行成功统一返回 `{ ok: true, output }`，`output.type` 仅允许以下标准渲染类型：

| `output.type` | 适用场景 | 必填字段 |
| :--- | :--- | :--- |
| `silent` | 已完成系统动作（如打开目录、选中文件），无需额外弹窗 | 无（可选 `message`） |
| `toast` | 弹出轻量 Win11 风格短提示后自动消失 | `message: string` |
| `copy` | 静默写入剪贴板 | `text: string` |
| `copy_and_toast` | 写入剪贴板并弹短提示 | `text: string`, `message: string` |
| `paste` | 切回原活动窗口并自动粘贴文本 | `text: string` |
| `view_text` | 在标准结果视图中展示纯文本或代码块（自带复制按钮） | `title: string`, `text: string`, 可选 `monospace: boolean` |
| `view_kv` | 展示键值对信息卡片（如取色结果 HEX/RGB/HSL，每行自带一键复制） | `title: string`, `items: [{ label, value, copyable? }]`, 可选 `swatch?: string` |
| `view_list` | 展示标准列表（支持点击复制或执行回调） | `title: string`, `items: [{ title, subtitle?, value? }]` |
| `view_table` | 展示轻量数据表 | `title: string`, `columns: string[]`, `rows: string[][]` |

## 6. 内置 Fluent UI System Icons 白名单

所有图标均来自 `microsoft/fluentui-system-icons`（20px Regular），已预烘焙为矢量路径打包在本体中。插件 `plugin.json` 的 `icon` 字段**只能**从以下白名单中选择（新增图标需先同步更新本体矢量图标库与 `schemas/plugin.schema.json`）：

* **通用与效率**：`apps`, `flash`, `sparkle`, `search`, `filter`, `settings`, `wrench`, `pin`, `star`, `history`, `clock`, `calculator`, `translate`, `info`, `checkmark-circle`, `dismiss-circle`
* **文件与资源管理器**：`folder`, `folder-open`, `folder-add`, `folder-arrow-up`, `folder-arrow-right`, `folder-zip`, `archive`, `document`, `document-text`, `document-copy`, `document-search`, `arrow-export`, `arrow-import`, `delete`, `rename`, `open`
* **剪贴板与文本**：`clipboard`, `clipboard-paste`, `clipboard-text`, `copy`, `cut`, `text-case-title`, `text-align-left`, `text-bullet-list`, `code-text`, `braces`, `number-symbol`, `broom`
* **取色、图像与媒体**：`color`, `eyedropper`, `image`, `image-edit`, `screenshot`, `crop`, `resize-image`, `camera`, `play`, `speaker`
* **系统、窗口与开发**：`window`, `window-apps`, `window-dev-tools`, `desktop`, `terminal`, `code`, `bug`, `globe`, `link`, `qr-code`, `lock-closed`, `key`, `arrow-sync`, `power`

## 7. AI Agent 创建插件检查清单

每次编写完新插件后，请逐项自查：

1. 目录名与 `plugin.json` 的 `id` 是否完全一致且为小写 `kebab-case`？
2. 是否没有创建任何 `.html` / `.css` 文件或引入第三方依赖？
3. `icon` 是否严格命中第 6 节白名单？
4. `permissions` 是否完整覆盖了 `main.js` 中调用的所有 `api.*`？
5. 涉及删除操作是否全部使用 `api.trash()`？
6. `plugin.json` 是否符合 `schemas/plugin.schema.json`？
7. 异常分支是否均返回 `{ ok: false, message }` 而非未捕获异常？
