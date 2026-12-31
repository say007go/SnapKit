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

function joinPath(dir, name) {
  if (!dir) return name;
  if (dir.endsWith("\\") || dir.endsWith("/")) return dir + name;
  return `${dir}\\${name}`;
}

function samePath(a, b) {
  return normalizePath(a).toLowerCase() === normalizePath(b).toLowerCase();
}

function splitNameExt(name, isDir) {
  if (isDir) return { base: name, ext: "" };
  const dot = name.lastIndexOf(".");
  if (dot <= 0) return { base: name, ext: "" };
  return { base: name.slice(0, dot), ext: name.slice(dot) };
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

async function makeTempPath(dir, api) {
  for (let i = 0; i < 64; i += 1) {
    const token = `${Date.now()}_${Math.floor(Math.random() * 1e6)}_${i}`;
    const candidate = joinPath(dir, `.__snapkit_swap_${token}.tmp`);
    if (!(await api.fs.exists(candidate))) return candidate;
  }
  throw new Error("无法生成临时交换文件名");
}

function errorMessage(err, fallback) {
  if (err && typeof err.message === "string" && err.message.trim()) {
    return err.message.trim();
  }
  if (typeof err === "string" && err.trim()) return err.trim();
  return fallback;
}

export async function run({ context, api }) {
  const files = Array.isArray(context.files) ? context.files : [];
  if (files.length !== 2) {
    return { ok: false, message: "请在资源管理器中正好选中 2 个文件或文件夹" };
  }

  const pathA = normalizePath(files[0]);
  const pathB = normalizePath(files[1]);
  if (!pathA || !pathB || samePath(pathA, pathB)) {
    return { ok: false, message: "选中的两个项目无效或相同" };
  }

  const infoA = splitPath(pathA);
  const infoB = splitPath(pathB);
  if (!infoA.name || !infoB.name) {
    return { ok: false, message: "无法解析选中项目的名称" };
  }

  const dirCache = new Map();
  const isDirA = await detectIsDir(pathA, infoA.dir, infoA.name, dirCache, api);
  const isDirB = await detectIsDir(pathB, infoB.dir, infoB.name, dirCache, api);

  if (isDirA !== isDirB) {
    return { ok: false, message: "不支持在文件和文件夹之间互换名称，请选中同类型项目" };
  }

  const partsA = splitNameExt(infoA.name, isDirA);
  const partsB = splitNameExt(infoB.name, isDirB);

  const newNameA = partsB.base + partsA.ext;
  const newNameB = partsA.base + partsB.ext;

  if (newNameA === infoA.name && newNameB === infoB.name) {
    return {
      ok: true,
      output: {
        type: "toast",
        message: "两个项目主名相同，无需互换"
      }
    };
  }

  const targetA = joinPath(infoA.dir, newNameA);
  const targetB = joinPath(infoB.dir, newNameB);

  if (!samePath(targetA, pathA) && !samePath(targetA, pathB)) {
    if (await api.fs.exists(targetA)) {
      return { ok: false, message: `目标名称已存在，已取消互换：${newNameA}` };
    }
  }
  if (!samePath(targetB, pathA) && !samePath(targetB, pathB)) {
    if (await api.fs.exists(targetB)) {
      return { ok: false, message: `目标名称已存在，已取消互换：${newNameB}` };
    }
  }

  let tempPath;
  try {
    tempPath = await makeTempPath(infoA.dir, api);
  } catch (err) {
    return { ok: false, message: errorMessage(err, "创建临时文件名失败") };
  }

  let movedAToTemp = false;
  let movedBToTarget = false;

  try {
    await api.fs.move(pathA, tempPath);
    movedAToTemp = true;

    await api.fs.move(pathB, targetB);
    movedBToTarget = true;

    await api.fs.move(tempPath, targetA);
  } catch (err) {
    if (movedBToTarget) {
      try {
        await api.fs.move(targetB, pathB);
      } catch {
        // 忽略回滚失败，避免覆盖原始错误
      }
    }
    if (movedAToTemp) {
      try {
        await api.fs.move(tempPath, pathA);
      } catch {
        // 忽略回滚失败，避免覆盖原始错误
      }
    }
    return {
      ok: false,
      message: `互换失败（文件可能正被占用）：${errorMessage(err, "重命名失败")}`
    };
  }

  if (
    context.explorerDir &&
    samePath(infoA.dir, context.explorerDir) &&
    samePath(infoB.dir, context.explorerDir)
  ) {
    try {
      await api.explorer.select([newNameA, newNameB]);
    } catch {
      // 选中刷新失败不影响已完成的文件互换
    }
  }

  return {
    ok: true,
    output: {
      type: "toast",
      message: `已互换名称：${newNameA} 与 ${newNameB}`
    }
  };
}
