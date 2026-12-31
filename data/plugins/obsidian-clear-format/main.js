function sleepSync(ms) {
  const end = Date.now() + ms;
  while (Date.now() < end) {
    // QuickJS-NG 无 setTimeout，用短时同步等待控制轮询节奏
  }
}

function stripHtmlTags(text) {
  let out = text.replace(/<br\s*\/?>/gi, "\n");
  // 移除常见富文本/颜色/样式包装标签，保留内部文字
  const tagPattern =
    /<\/?(?:span|font|mark|u|b|strong|i|em|s|del|ins|sub|sup|code|kbd|small|big|center|p|div|h[1-6])(?:\s+[^<>]*)?>/gi;
  for (let i = 0; i < 6; i += 1) {
    const next = out.replace(tagPattern, "");
    if (next === out) break;
    out = next;
  }
  return out;
}

function stripInlineMarkdown(line) {
  let out = line;

  for (let pass = 0; pass < 6; pass += 1) {
    const prev = out;

    // 1. 行内代码（支持多反引号）
    out = out.replace(/(`+)([^`\n]+?)\1/g, "$2");

    // 2. 高亮 ==text==
    out = out.replace(/==([^=\n]+?)==/g, "$1");

    // 3. 删除线 ~~text~~
    out = out.replace(/~~([^~\n]+?)~~/g, "$1");

    // 4. 粗斜体 / 粗体 / 斜体（星号）
    out = out.replace(/\*\*\*([^*\n]+?)\*\*\*/g, "$1");
    out = out.replace(/\*\*([^*\n]+?)\*\*/g, "$1");
    out = out.replace(/(^|[^*])\*([^*\n]+?)\*(?!\*)/g, "$1$2");

    // 5. 粗斜体 / 粗体 / 斜体（下划线，避免误伤 snake_case 标识符）
    out = out.replace(/(^|[^\w])___([^_\n]+?)___(?=$|[^\w])/g, "$1$2");
    out = out.replace(/(^|[^\w])__([^_\n]+?)__(?=$|[^\w])/g, "$1$2");
    out = out.replace(/(^|[^\w])_([^_\n]+?)_(?=$|[^\w])/g, "$1$2");

    // 6. Markdown 链接 [text](url)（保留图片 ![alt](url) 不删）
    out = out.replace(/(^|[^!])\[([^\]\n]+)\]\([^)\n]+\)/g, "$1$2");

    // 7. Obsidian 双链 [[page|alias]] / [[page]]（保留嵌入 ![[file]] 不删）
    out = out.replace(/(^|[^!])\[\[([^\]|\n]+)\|([^\]\n]+)\]\]/g, "$1$3");
    out = out.replace(/(^|[^!])\[\[([^\]\n]+)\]\]/g, "$1$2");

    if (out === prev) break;
  }

  return out;
}

function clearMarkdownFormat(raw) {
  const useCrlf = raw.includes("\r\n");
  const text = stripHtmlTags(raw.replace(/\r\n/g, "\n"));

  const lines = text
    .split("\n")
    // 去除代码块围栏行（```lang / ~~~），保留内部代码内容且不残留多余空行
    .filter((line) => !/^[ \t]*(?:```+|~~~+)[^\n]*$/.test(line))
    .map((line) => {
      let cur = line;

      // 去除 Obsidian Callout 头（> [!note] 标题）和引用前缀（> ）
      cur = cur.replace(/^[ \t]*>[ \t]*\[![^\]]+\][+-]?[ \t]*/i, "");
      cur = cur.replace(/^(?:[ \t]*>[ \t]?)+/, "");

      // 去除 Markdown 标题前缀（# ~ ######）及可选尾部 #
      cur = cur.replace(/^[ \t]{0,3}#{1,6}[ \t]+/, "");
      cur = cur.replace(/[ \t]+#+[ \t]*$/, "");

      // 清除行内格式
      cur = stripInlineMarkdown(cur);

      return cur;
    });

  const joined = lines.join("\n");
  return useCrlf ? joined.replace(/\n/g, "\r\n") : joined;
}

export async function run({ context, api }) {
  const prevClipboard =
    typeof context.clipboard === "string"
      ? context.clipboard
      : await api.clipboard.readText();

  const sentinel = `__SNAPKIT_OBSIDIAN_CLEAR_${Date.now()}_${Math.floor(Math.random() * 1e6)}__`;

  try {
    await api.clipboard.writeText(sentinel);
    await api.sendKeys("^c");

    let selected = sentinel;
    for (let i = 0; i < 15; i += 1) {
      sleepSync(20);
      selected = await api.clipboard.readText();
      if (selected !== sentinel) break;
    }

    if (selected === sentinel || !selected) {
      if (prevClipboard) await api.clipboard.writeText(prevClipboard);
      return {
        ok: false,
        message: "未检测到选中文本，请先在 Obsidian 中选中要清除格式的文字"
      };
    }

    const cleaned = clearMarkdownFormat(selected);
    if (cleaned === selected) {
      if (prevClipboard) await api.clipboard.writeText(prevClipboard);
      return {
        ok: true,
        output: {
          type: "toast",
          message: "选中文本没有需要清除的格式"
        }
      };
    }

    await api.pasteText(cleaned);
    return {
      ok: true,
      output: {
        type: "silent"
      }
    };
  } catch (err) {
    try {
      if (prevClipboard) await api.clipboard.writeText(prevClipboard);
    } catch {
      // 忽略恢复剪贴板失败
    }
    const msg =
      err && typeof err.message === "string" && err.message.trim()
        ? err.message.trim()
        : "清除格式失败";
    return { ok: false, message: msg };
  }
}
