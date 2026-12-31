function normalizePath(p) {
  if (!p) return "";
  if (/^[a-zA-Z]:[\\/]+$/.test(p)) return p.slice(0, 2) + "\\";
  return p.replace(/[\\/]+$/, "");
}

function splitPath(rawPath) {
  const p = normalizePath(rawPath);
  const sepIdx = Math.max(p.lastIndexOf("\\"), p.lastIndexOf("/"));
  if (sepIdx < 0) return { dir: "", name: p };
  const dir = sepIdx === 2 && p[1] === ":" ? p.slice(0, 3) : p.slice(0, sepIdx);
  return { dir, name: p.slice(sepIdx + 1) };
}

function stripExtension(name, isDir) {
  if (isDir) return name;
  const dot = name.lastIndexOf(".");
  if (dot <= 0) return name;
  return name.slice(0, dot);
}

async function detectIsDir(fullPath, dir, name, dirCache, api) {
  if (api.fs && typeof api.fs.stat === "function") {
    try {
      const st = await api.fs.stat(fullPath);
      if (st && st.exists) return Boolean(st.isDir);
    } catch {
      // 回退到旧检测路径
    }
  }
  const dirKey = normalizePath(dir).toLowerCase();
  if (dir && !dirCache.has(dirKey)) {
    try {
      const entries = await api.fs.listDir(dir);
      dirCache.set(dirKey, entries);
    } catch {
      dirCache.set(dirKey, null);
    }
  }
  const entries = dirCache.get(dirKey);
  if (Array.isArray(entries)) {
    const targetLower = name.toLowerCase();
    const matched = entries.find((e) => e.name.toLowerCase() === targetLower);
    if (matched) return Boolean(matched.isDir);
  }
  try {
    await api.fs.listDir(fullPath);
    return true;
  } catch {
    return false;
  }
}

export async function run({ context, api }) {
  const explorerDir = context.explorerDir ? normalizePath(context.explorerDir) : "";
  const rawFiles = Array.isArray(context.files) ? context.files : [];
  const files = rawFiles.map(normalizePath).filter(Boolean);

  if (files.length === 0) {
    if (!explorerDir) {
      return { ok: false, message: "未获取到当前资源管理器目录路径" };
    }
    try {
      await api.clipboard.writeText(explorerDir);
    } catch (err) {
      const msg =
        err && typeof err.message === "string" && err.message.trim()
          ? err.message.trim()
          : "写入剪贴板失败";
      return { ok: false, message: msg };
    }
    return {
      ok: true,
      output: {
        type: "toast",
        message: `未选中文件，已复制当前目录：${explorerDir}`
      }
    };
  }

  const dirCache = new Map();
  const names = [];
  const stems = [];

  for (const fullPath of files) {
    const { dir, name } = splitPath(fullPath);
    const displayName = name || fullPath;
    const isDir = await detectIsDir(fullPath, dir, displayName, dirCache, api);
    names.push(displayName);
    stems.push(stripExtension(displayName, isDir));
  }

  const pathsText = files.join("\n");
  const namesText = names.join("\n");
  const stemsText = stems.join("\n");

  try {
    await api.clipboard.writeText(pathsText);
  } catch (err) {
    const msg =
      err && typeof err.message === "string" && err.message.trim()
        ? err.message.trim()
        : "写入剪贴板失败";
    return { ok: false, message: msg };
  }

  const items = [
    { label: "绝对路径（已复制）", value: pathsText, copyable: true },
    { label: "文件名", value: namesText, copyable: true },
    { label: "文件名（不含后缀）", value: stemsText, copyable: true }
  ];

  if (explorerDir) {
    items.push({ label: "当前目录", value: explorerDir, copyable: true });
  }

  return {
    ok: true,
    output: {
      type: "view_kv",
      title:
        files.length === 1
          ? "已复制绝对路径"
          : `已复制 ${files.length} 项绝对路径`,
      items
    }
  };
}
