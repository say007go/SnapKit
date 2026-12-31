const ARCHIVE_EXTS = [".zip", ".7z", ".rar", ".tar", ".gz", ".tgz", ".bz2", ".xz"];

function dirname(p) {
  const idx = Math.max(p.lastIndexOf("\\"), p.lastIndexOf("/"));
  return idx > 0 ? p.slice(0, idx) : p;
}

function basename(p) {
  const idx = Math.max(p.lastIndexOf("\\"), p.lastIndexOf("/"));
  return idx >= 0 ? p.slice(idx + 1) : p;
}

function stripArchiveExt(name) {
  const lower = name.toLowerCase();
  if (lower.endsWith(".tar.gz")) return name.slice(0, -7);
  if (lower.endsWith(".tar.xz")) return name.slice(0, -7);
  if (lower.endsWith(".tar.bz2")) return name.slice(0, -8);
  const dot = name.lastIndexOf(".");
  return dot > 0 ? name.slice(0, dot) : name;
}

function isArchive(p) {
  const lower = p.toLowerCase();
  return ARCHIVE_EXTS.some((ext) => lower.endsWith(ext));
}

function hasSingleRootFolder(lines) {
  const roots = new Set();
  let hasNested = false;
  for (const raw of lines) {
    let line = raw.trim().replace(/\\/g, "/");
    while (line.startsWith("./")) line = line.slice(2);
    line = line.replace(/^\/+/, "");
    if (!line || line === ".") continue;
    const slash = line.indexOf("/");
    const first = slash >= 0 ? line.slice(0, slash) : line;
    if (!first || first === "." || first === "..") continue;
    roots.add(first);
    if (slash >= 0) hasNested = true;
    if (roots.size > 1) return false;
  }
  return roots.size === 1 && hasNested;
}

function parse7zSltPaths(stdout) {
  const lines = stdout.split(/\r?\n/);
  const paths = [];
  let inEntries = false;
  for (const raw of lines) {
    const line = raw.trim();
    if (!inEntries) {
      if (line === "----------") inEntries = true;
      continue;
    }
    if (line.startsWith("Path = ")) {
      const p = line.slice(7).trim();
      if (p) paths.push(p);
    }
  }
  return paths;
}

async function extractWithTar(archivePath, parentDir, api) {
  const listRes = await api.exec("tar.exe", ["-tf", archivePath]);
  if (listRes.code !== 0) return false;

  const lines = listRes.stdout.split(/\r?\n/);
  const direct = hasSingleRootFolder(lines);

  let targetDir = parentDir;
  if (!direct) {
    const base = stripArchiveExt(basename(archivePath));
    targetDir = `${parentDir}\\${base}`;
    await api.fs.mkdir(targetDir);
  }

  const res = await api.exec("tar.exe", ["-xf", archivePath, "-C", targetDir]);
  return res.code === 0;
}

async function extractWith7z(archivePath, parentDir, api) {
  const listRes = await api.exec("7z.exe", ["l", "-slt", archivePath]);
  if (listRes.code !== 0) return false;

  const entryPaths = parse7zSltPaths(listRes.stdout);
  const direct = hasSingleRootFolder(entryPaths);

  let targetDir = parentDir;
  if (!direct) {
    const base = stripArchiveExt(basename(archivePath));
    targetDir = `${parentDir}\\${base}`;
    await api.fs.mkdir(targetDir);
  }
  const res = await api.exec("7z.exe", ["x", archivePath, `-o${targetDir}`, "-y"]);
  return res.code === 0;
}

export async function run({ context, api }) {
  const archives = (context.files || []).filter(isArchive);
  if (archives.length === 0) {
    return { ok: false, message: "未选中支持的压缩包文件" };
  }

  let okCount = 0;
  for (const archivePath of archives) {
    const parentDir = dirname(archivePath);
    let success = await extractWithTar(archivePath, parentDir, api);
    if (!success) {
      success = await extractWith7z(archivePath, parentDir, api);
    }
    if (success) okCount += 1;
  }

  if (okCount === 0) {
    return { ok: false, message: "解压失败，请确认压缩包未加密且系统支持 tar 或 7z" };
  }

  return {
    ok: true,
    output: {
      type: "toast",
      message: `已解压 ${okCount} 个压缩包`
    }
  };
}
