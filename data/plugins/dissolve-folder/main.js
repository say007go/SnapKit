function dirname(p) {
  const idx = Math.max(p.lastIndexOf("\\"), p.lastIndexOf("/"));
  return idx > 0 ? p.slice(0, idx) : p;
}

function splitNameExt(name, isDir) {
  if (isDir) return { base: name, ext: "" };
  const dot = name.lastIndexOf(".");
  if (dot <= 0) return { base: name, ext: "" };
  return { base: name.slice(0, dot), ext: name.slice(dot) };
}

async function resolveUniquePath(parentDir, name, isDir, api) {
  let candidate = `${parentDir}\\${name}`;
  if (!(await api.fs.exists(candidate))) return candidate;

  const { base, ext } = splitNameExt(name, isDir);
  let seq = 1;
  while (seq < 9999) {
    candidate = `${parentDir}\\${base} (${seq})${ext}`;
    if (!(await api.fs.exists(candidate))) return candidate;
    seq += 1;
  }
  throw new Error(`无法为 ${name} 生成唯一目标文件名`);
}

export async function run({ context, api }) {
  if (!context.files || context.files.length === 0) {
    return { ok: false, message: "请先在资源管理器中选中文件夹" };
  }

  let dissolvedCount = 0;
  let movedItems = 0;

  for (const targetPath of context.files) {
    let entries;
    try {
      entries = await api.fs.listDir(targetPath);
    } catch {
      // 非文件夹项直接跳过
      continue;
    }

    const parentDir = dirname(targetPath);
    for (const item of entries) {
      const destPath = await resolveUniquePath(parentDir, item.name, item.isDir, api);
      await api.fs.move(item.path, destPath);
      movedItems += 1;
    }

    await api.trash(targetPath);
    dissolvedCount += 1;
  }

  if (dissolvedCount === 0) {
    return { ok: false, message: "选中项中没有可解散的文件夹" };
  }

  return {
    ok: true,
    output: {
      type: "toast",
      message: `已解散 ${dissolvedCount} 个文件夹，上移 ${movedItems} 个项目`
    }
  };
}
