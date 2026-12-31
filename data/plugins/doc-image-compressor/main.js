const MODERN_EXTS = [".docx", ".pptx"];
const LEGACY_EXTS = [".doc", ".ppt"];

function splitPath(p) {
  const norm = p.replace(/[\\/]+$/, "");
  const sep = Math.max(norm.lastIndexOf("\\"), norm.lastIndexOf("/"));
  const dir = sep > 0 ? (sep === 2 && norm[1] === ":" ? norm.slice(0, 3) : norm.slice(0, sep)) : "";
  const name = sep >= 0 ? norm.slice(sep + 1) : norm;
  const dot = name.lastIndexOf(".");
  const stem = dot > 0 ? name.slice(0, dot) : name;
  const ext = dot > 0 ? name.slice(dot).toLowerCase() : "";
  return { dir, name, stem, ext };
}

function joinPath(dir, name) {
  if (!dir) return name;
  if (dir.endsWith("\\") || dir.endsWith("/")) return dir + name;
  return `${dir}\\${name}`;
}

function formatBytes(n) {
  if (!Number.isFinite(n) || n <= 0) return "0 B";
  if (n < 1024) return `${n} B`;
  if (n < 1024 * 1024) return `${(n / 1024).toFixed(1)} KB`;
  return `${(n / (1024 * 1024)).toFixed(2)} MB`;
}

function utf8ToBase64(str) {
  const bytes = [];
  for (let i = 0; i < str.length; i += 1) {
    let cp = str.codePointAt(i);
    if (cp > 0xffff) i += 1;
    if (cp < 0x80) {
      bytes.push(cp);
    } else if (cp < 0x800) {
      bytes.push(0xc0 | (cp >> 6), 0x80 | (cp & 0x3f));
    } else if (cp < 0x10000) {
      bytes.push(0xe0 | (cp >> 12), 0x80 | ((cp >> 6) & 0x3f), 0x80 | (cp & 0x3f));
    } else {
      bytes.push(
        0xf0 | (cp >> 18),
        0x80 | ((cp >> 12) & 0x3f),
        0x80 | ((cp >> 6) & 0x3f),
        0x80 | (cp & 0x3f)
      );
    }
  }
  const table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  let out = "";
  for (let i = 0; i < bytes.length; i += 3) {
    const a = bytes[i];
    const b = i + 1 < bytes.length ? bytes[i + 1] : 0;
    const c = i + 2 < bytes.length ? bytes[i + 2] : 0;
    out += table[a >> 2];
    out += table[((a & 3) << 4) | (b >> 4)];
    out += i + 1 < bytes.length ? table[((b & 15) << 2) | (c >> 6)] : "=";
    out += i + 2 < bytes.length ? table[c & 63] : "=";
  }
  return out;
}

function extractMarkerJson(stdout) {
  const lines = String(stdout || "").split(/\r?\n/);
  for (let i = lines.length - 1; i >= 0; i -= 1) {
    const idx = lines[i].indexOf("SNAPKIT_JSON:");
    if (idx >= 0) {
      try {
        return JSON.parse(lines[i].slice(idx + 13));
      } catch {
        return null;
      }
    }
  }
  return null;
}

async function resolveUniqueTarget(dir, stem, ext, api) {
  let candidate = joinPath(dir, `${stem}${ext}`);
  if (!(await api.fs.exists(candidate))) return candidate;
  for (let i = 2; i < 9999; i += 1) {
    candidate = joinPath(dir, `${stem} (${i})${ext}`);
    if (!(await api.fs.exists(candidate))) return candidate;
  }
  throw new Error(`无法为 ${stem}${ext} 生成唯一输出文件名`);
}

async function detectPythonPillow(api) {
  const candidates = [
    { cmd: "C:\\Program Files\\Python313\\python.exe", prefix: [], checkExists: true },
    { cmd: "C:\\Program Files\\Python312\\python.exe", prefix: [], checkExists: true },
    { cmd: "C:\\Program Files\\Python311\\python.exe", prefix: [], checkExists: true },
    { cmd: "python", prefix: [], checkExists: false },
    { cmd: "py", prefix: ["-3"], checkExists: false }
  ];
  for (const item of candidates) {
    if (item.checkExists && !(await api.fs.exists(item.cmd))) continue;
    const res = await api.exec(item.cmd, [...item.prefix, "-c", "import PIL; print('PIL_OK')"], {
      timeoutMs: 10000
    });
    if (res.code === 0 && res.stdout.includes("PIL_OK")) {
      return { cmd: item.cmd, prefix: item.prefix };
    }
  }
  return null;
}

async function detectLibreOffice(api) {
  const fixed = [
    "C:\\Program Files\\LibreOffice\\program\\soffice.com",
    "C:\\Program Files (x86)\\LibreOffice\\program\\soffice.com"
  ];
  for (const p of fixed) {
    if (await api.fs.exists(p)) return p;
  }
  const probe = await api.exec("soffice", ["--version"], { timeoutMs: 8000 });
  if (probe.code === 0) return "soffice";
  return null;
}

const PY_COMPRESS_SCRIPT = String.raw`
import io, json, os, posixpath, re, sys, zipfile
import xml.etree.ElementTree as ET
from PIL import Image, ImageOps

sys.stdout.reconfigure(encoding="utf-8", errors="replace")
src_path, dst_path, ppi_str, png2jpg_str = sys.argv[1:5]
target_ppi = max(72, min(300, int(ppi_str)))
png_to_jpg = (png2jpg_str == "1")
jpeg_quality = 85

def norm_zip_path(base_part, rel_target):
    if not rel_target or "://" in rel_target or rel_target.startswith("#"):
        return None
    if rel_target.startswith("/"):
        return rel_target.lstrip("/")
    d = posixpath.dirname(base_part)
    return posixpath.normpath(posixpath.join(d, rel_target)).lstrip("/")

def local_tag(el):
    return el.tag.split("}")[-1]

def find_child(el, name):
    for ch in el:
        if local_tag(ch) == name:
            return ch
    return None

def read_xfrm_ext(prop_el):
    if prop_el is None:
        return (0, 0), (0, 0)
    xfrm = find_child(prop_el, "xfrm")
    if xfrm is None:
        return (0, 0), (0, 0)
    ext = find_child(xfrm, "ext")
    chext = find_child(xfrm, "chExt")
    ex = (int(ext.attrib.get("cx", 0)), int(ext.attrib.get("cy", 0))) if ext is not None else (0, 0)
    cex = (int(chext.attrib.get("cx", 0)), int(chext.attrib.get("cy", 0))) if chext is not None else (0, 0)
    return ex, cex

def collect_media_emu(zf):
    names = zf.namelist()
    is_ppt = any(n.startswith("ppt/") for n in names)
    prefix = "ppt/" if is_ppt else "word/"
    slide_cx, slide_cy = (12192000, 6858000) if is_ppt else (0, 0)
    if is_ppt and "ppt/presentation.xml" in names:
        try:
            pres = ET.fromstring(zf.read("ppt/presentation.xml"))
            for el in pres.iter():
                if local_tag(el) == "sldSz":
                    scx = int(el.attrib.get("cx", 0))
                    scy = int(el.attrib.get("cy", 0))
                    if scx > 0 and scy > 0:
                        slide_cx, slide_cy = scx, scy
                    break
        except Exception:
            pass

    rel_maps = {}
    for name in names:
        if name.startswith(prefix) and name.endswith(".rels") and "/_rels/" in name:
            part_dir = name.split("/_rels/")[0]
            part_file = name.split("/_rels/")[1][:-5]
            owner = f"{part_dir}/{part_file}" if part_dir else part_file
            try:
                root = ET.fromstring(zf.read(name))
            except Exception:
                continue
            rmap = {}
            for rel in root:
                rid = rel.attrib.get("Id")
                tgt = rel.attrib.get("Target", "")
                mode = rel.attrib.get("TargetMode", "")
                if rid and mode != "External":
                    np = norm_zip_path(owner, tgt)
                    if np and "/media/" in np.lower():
                        rmap[rid] = np
            rel_maps[owner] = rmap

    media_emu = {}
    def record(mp, cx, cy):
        if not mp or cx <= 0 or cy <= 0:
            return
        key = mp.lower()
        old = media_emu.get(key)
        if not old:
            media_emu[key] = [cx, cy]
        else:
            if cx > old[0]: old[0] = cx
            if cy > old[1]: old[1] = cy

    def extract_blips_and_crop(container):
        rids = []
        cl = cr = ct = cb = 0
        for sub in container.iter():
            st = local_tag(sub)
            if st == "srcRect":
                try:
                    cl = int(sub.attrib.get("l", 0))
                    cr = int(sub.attrib.get("r", 0))
                    ct = int(sub.attrib.get("t", 0))
                    cb = int(sub.attrib.get("b", 0))
                except Exception:
                    pass
            elif st == "blip":
                for k, v in sub.attrib.items():
                    if k.endswith("}embed") or k == "embed":
                        rids.append(v)
        vis_x = max(0.05, min(1.0, (100000 - cl - cr) / 100000.0))
        vis_y = max(0.05, min(1.0, (100000 - ct - cb) / 100000.0))
        return rids, vis_x, vis_y

    def walk(el, rmap, sx, sy):
        tag = local_tag(el)
        if tag in ("grpSp", "wgp"):
            gprop = find_child(el, "grpSpPr")
            (gx, gy), (cx, cy) = read_xfrm_ext(gprop)
            nsx = sx * (gx / float(cx)) if (gx > 0 and cx > 0) else sx
            nsy = sy * (gy / float(cy)) if (gy > 0 and cy > 0) else sy
            for ch in el:
                walk(ch, rmap, nsx, nsy)
            return
        if tag in ("pic", "sp"):
            sp_pr = find_child(el, "spPr")
            (ex, ey), _ = read_xfrm_ext(sp_pr)
            if ex > 0 and ey > 0:
                rids, vis_x, vis_y = extract_blips_and_crop(el)
                if rids:
                    eff_cx = int(round((ex * sx) / vis_x))
                    eff_cy = int(round((ey * sy) / vis_y))
                    for rid in rids:
                        mp = rmap.get(rid)
                        if mp:
                            record(mp, eff_cx, eff_cy)
                    return
        if tag in ("inline", "anchor"):
            ext = find_child(el, "extent")
            ex = int(ext.attrib.get("cx", 0)) if ext is not None else 0
            ey = int(ext.attrib.get("cy", 0)) if ext is not None else 0
            if ex <= 0 or ey <= 0:
                for sub in el.iter():
                    if local_tag(sub) in ("extent", "ext") and "cx" in sub.attrib and "cy" in sub.attrib:
                        try:
                            ex = max(ex, int(sub.attrib["cx"]))
                            ey = max(ey, int(sub.attrib["cy"]))
                        except Exception:
                            pass
            if ex > 0 and ey > 0:
                rids, vis_x, vis_y = extract_blips_and_crop(el)
                eff_cx = int(round(ex / vis_x))
                eff_cy = int(round(ey / vis_y))
                for rid in rids:
                    mp = rmap.get(rid)
                    if mp:
                        record(mp, eff_cx, eff_cy)
                return
        if tag == "bgPr" and slide_cx > 0 and slide_cy > 0:
            rids, vis_x, vis_y = extract_blips_and_crop(el)
            for rid in rids:
                mp = rmap.get(rid)
                if mp:
                    record(mp, int(round(slide_cx / vis_x)), int(round(slide_cy / vis_y)))
            return
        for ch in el:
            walk(ch, rmap, sx, sy)

    for owner, rmap in rel_maps.items():
        if not rmap or owner not in names:
            continue
        try:
            root = ET.fromstring(zf.read(owner))
        except Exception:
            continue
        walk(root, rmap, 1.0, 1.0)
    return media_emu, is_ppt, max(slide_cx, slide_cy)

def has_real_alpha(img):
    if img.mode == "P" and "transparency" in img.info:
        img = img.convert("RGBA")
    if img.mode in ("RGBA", "LA"):
        alpha = img.getchannel("A")
        mn, _ = alpha.getextrema()
        return mn < 250
    return False

def flatten_white(img):
    if img.mode == "P" and "transparency" in img.info:
        img = img.convert("RGBA")
    if img.mode in ("RGBA", "LA"):
        bg = Image.new("RGB", img.size, (255, 255, 255))
        rgba = img.convert("RGBA")
        bg.paste(rgba, mask=rgba.getchannel("A"))
        return bg
    if img.mode != "RGB":
        return img.convert("RGB")
    return img

def calc_target_size(orig_w, orig_h, emu, fallback_max_px):
    if emu and emu[0] > 0 and emu[1] > 0:
        req_w = max(64, int(round(emu[0] / 914400.0 * target_ppi)))
        req_h = max(64, int(round(emu[1] / 914400.0 * target_ppi)))
        if orig_w <= req_w * 1.05 and orig_h <= req_h * 1.05:
            return orig_w, orig_h, False
        # Cover-fit: ensure BOTH axes meet at least target_ppi
        ratio = min(max(req_w / float(orig_w), req_h / float(orig_h)), 1.0)
        if ratio >= 0.95:
            return orig_w, orig_h, False
        nw = max(1, int(round(orig_w * ratio)))
        nh = max(1, int(round(orig_h * ratio)))
        return nw, nh, (nw < orig_w or nh < orig_h)
    longest = max(orig_w, orig_h)
    if longest <= fallback_max_px * 1.05:
        return orig_w, orig_h, False
    ratio = fallback_max_px / float(longest)
    nw = max(1, int(round(orig_w * ratio)))
    nh = max(1, int(round(orig_h * ratio)))
    return nw, nh, (nw < orig_w or nh < orig_h)

orig_size = os.path.getsize(src_path)
compressed_imgs = 0
png_converted = 0
total_imgs = 0
renames = {}

with zipfile.ZipFile(src_path, "r") as zin:
    names = zin.namelist()
    if any(n.lower().startswith("_xmlsignatures/") for n in names):
        print("SNAPKIT_JSON:" + json.dumps({"ok": False, "message": "文档包含数字签名，已跳过以免破坏签名"}, ensure_ascii=False))
        sys.exit(0)
    existing_set = set(names)
    media_emu, is_ppt, slide_max_emu = collect_media_emu(zin)
    if is_ppt and slide_max_emu > 0:
        fallback_max_px = max(1240, int(round(slide_max_emu / 914400.0 * target_ppi)))
    else:
        fallback_max_px = max(960, int(round(1400 * target_ppi / 150.0)))
    media_prefix = "ppt/media/" if is_ppt else "word/media/"
    out_blobs = {}

    for name in names:
        raw = zin.read(name)
        if not name.startswith(media_prefix) or name.endswith("/"):
            out_blobs[name] = raw
            continue
        ext = posixpath.splitext(name)[1].lower()
        if ext in (".emf", ".wmf", ".svg", ".gif", ".wdp"):
            out_blobs[name] = raw
            continue
        if ext not in (".jpg", ".jpeg", ".png", ".bmp", ".tif", ".tiff", ".webp"):
            out_blobs[name] = raw
            continue

        total_imgs += 1
        try:
            img = Image.open(io.BytesIO(raw))
            img.load()
            if ext in (".jpg", ".jpeg"):
                img = ImageOps.exif_transpose(img)
        except Exception:
            out_blobs[name] = raw
            continue

        ow, oh = img.size
        nw, nh, resized = calc_target_size(ow, oh, media_emu.get(name.lower()), fallback_max_px)
        work = img.resize((nw, nh), Image.Resampling.LANCZOS) if resized else img

        new_bytes = None
        new_ext = ext
        converted_fake_png = False

        if ext == ".png":
            real_alpha = has_real_alpha(work)
            buf_p = io.BytesIO()
            pimg = work
            if pimg.mode not in ("RGBA", "RGB", "LA", "L", "P"):
                pimg = pimg.convert("RGBA" if real_alpha else "RGB")
            pimg.save(buf_p, format="PNG", optimize=True, compress_level=9)
            pb = buf_p.getvalue()
            best_png = pb if len(pb) < len(raw) else raw

            if not real_alpha and png_to_jpg and (len(raw) >= 51200 or resized):
                buf_j = io.BytesIO()
                flatten_white(work).save(buf_j, format="JPEG", quality=jpeg_quality, optimize=True, progressive=True)
                jb = buf_j.getvalue()
                if len(jb) < len(raw) and len(jb) <= len(best_png) * 0.70:
                    new_bytes = jb
                    new_ext = ".jpg"
                    converted_fake_png = True
            if new_bytes is None and len(pb) < len(raw):
                new_bytes = pb
        elif ext in (".bmp", ".tif", ".tiff"):
            buf = io.BytesIO()
            flatten_white(work).save(buf, format="JPEG", quality=jpeg_quality, optimize=True, progressive=True)
            jb = buf.getvalue()
            if len(jb) < len(raw):
                new_bytes = jb
                new_ext = ".jpg"
        elif ext == ".webp":
            real_alpha = has_real_alpha(work)
            buf = io.BytesIO()
            if real_alpha:
                work.save(buf, format="WEBP", quality=jpeg_quality, method=4)
                wb = buf.getvalue()
                if len(wb) < len(raw):
                    new_bytes = wb
            else:
                flatten_white(work).save(buf, format="JPEG", quality=jpeg_quality, optimize=True, progressive=True)
                jb = buf.getvalue()
                if len(jb) < len(raw):
                    new_bytes = jb
                    new_ext = ".jpg"
        else:
            buf = io.BytesIO()
            flatten_white(work).save(buf, format="JPEG", quality=jpeg_quality, optimize=True, progressive=True)
            jb = buf.getvalue()
            if len(jb) < len(raw):
                new_bytes = jb

        if new_bytes is not None and len(new_bytes) < len(raw):
            target_name = name
            if new_ext != ext:
                stem = posixpath.splitext(name)[0]
                cand = stem + new_ext
                idx = 1
                while cand in existing_set or cand in out_blobs:
                    cand = f"{stem}_c{idx}{new_ext}"
                    idx += 1
                target_name = cand
                renames[posixpath.basename(name)] = posixpath.basename(target_name)
                existing_set.add(target_name)
            out_blobs[target_name] = new_bytes
            compressed_imgs += 1
            if converted_fake_png:
                png_converted += 1
        else:
            out_blobs[name] = raw

    if renames:
        for k in list(out_blobs.keys()):
            if k.endswith(".rels"):
                try:
                    txt = out_blobs[k].decode("utf-8")
                    changed = False
                    for old_bn, new_bn in renames.items():
                        new_txt = re.sub(
                            r'(Target="(?:[^"]*/)?)' + re.escape(old_bn) + r'"',
                            lambda m: m.group(1) + new_bn + '"',
                            txt,
                            flags=re.I
                        )
                        if new_txt != txt:
                            txt = new_txt
                            changed = True
                    if changed:
                        out_blobs[k] = txt.encode("utf-8")
                except Exception:
                    pass
        if "[Content_Types].xml" in out_blobs:
            ct = out_blobs["[Content_Types].xml"].decode("utf-8")
            for old_bn in renames.keys():
                ct = re.sub(
                    r'<Override\b[^>]*PartName=["\'][^"\']*/' + re.escape(old_bn) + r'["\'][^>]*/>',
                    "",
                    ct,
                    flags=re.I
                )
            if not re.search(r'Extension=["\']jpg["\']', ct, re.I):
                ct = ct.replace("</Types>", '<Default Extension="jpg" ContentType="image/jpeg"/></Types>')
            out_blobs["[Content_Types].xml"] = ct.encode("utf-8")

    with zipfile.ZipFile(dst_path, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as zout:
        for k, data in out_blobs.items():
            ext_k = posixpath.splitext(k)[1].lower()
            comp = zipfile.ZIP_STORED if ext_k in (".jpg", ".jpeg", ".png", ".webp") else zipfile.ZIP_DEFLATED
            zout.writestr(k, data, compress_type=comp)

# Integrity check
with zipfile.ZipFile(dst_path, "r") as zchk:
    if zchk.testzip() is not None:
        raise RuntimeError("压缩后文档 ZIP 校验失败")
    ET.fromstring(zchk.read("[Content_Types].xml"))
    main_xml = "ppt/presentation.xml" if is_ppt else "word/document.xml"
    if main_xml in zchk.namelist():
        ET.fromstring(zchk.read(main_xml))

new_size = os.path.getsize(dst_path)
print("SNAPKIT_JSON:" + json.dumps({
    "ok": True,
    "engine": "Python + Pillow",
    "origSize": orig_size,
    "newSize": new_size,
    "totalImgs": total_imgs,
    "compressedImgs": compressed_imgs,
    "pngConverted": png_converted
}, ensure_ascii=False))
`;

const PS_COMPRESS_TEMPLATE = String.raw`
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
Add-Type -AssemblyName System.IO.Compression
Add-Type -AssemblyName System.IO.Compression.FileSystem
Add-Type -AssemblyName System.Drawing

$cfg = [System.Text.Encoding]::UTF8.GetString([Convert]::FromBase64String('__CFG_B64__')) | ConvertFrom-Json
$srcPath = $cfg.srcPath
$dstPath = $cfg.dstPath
$targetPpi = [Math]::Max(72, [Math]::Min(300, [int]$cfg.ppi))
$pngToJpg = [bool]$cfg.pngToJpg
$fallbackMaxPx = [Math]::Max(960, [int][Math]::Round(1400.0 * $targetPpi / 150.0))

$jpegCodec = [System.Drawing.Imaging.ImageCodecInfo]::GetImageEncoders() | Where-Object { $_.MimeType -eq 'image/jpeg' } | Select-Object -First 1
$encParams = New-Object System.Drawing.Imaging.EncoderParameters(1)
$encParams.Param[0] = New-Object System.Drawing.Imaging.EncoderParameter([System.Drawing.Imaging.Encoder]::Quality, [long]85)

function Norm-ZipPath([string]$owner, [string]$target) {
  if ([string]::IsNullOrEmpty($target) -or $target.Contains('://') -or $target.StartsWith('#')) { return $null }
  if ($target.StartsWith('/')) { return $target.TrimStart('/') }
  $dir = ''
  $idx = $owner.LastIndexOf('/')
  if ($idx -gt 0) { $dir = $owner.Substring(0, $idx) }
  $parts = New-Object System.Collections.Generic.List[string]
  foreach ($seg in (($dir + '/' + $target) -split '/')) {
    if ($seg -eq '' -or $seg -eq '.') { continue }
    if ($seg -eq '..') { if ($parts.Count -gt 0) { $parts.RemoveAt($parts.Count - 1) } }
    else { $parts.Add($seg) }
  }
  return ($parts -join '/')
}

function Has-RealAlpha([System.Drawing.Bitmap]$bmp) {
  if (-not [System.Drawing.Image]::IsAlphaPixelFormat($bmp.PixelFormat)) { return $false }
  $rect = New-Object System.Drawing.Rectangle(0, 0, $bmp.Width, $bmp.Height)
  $tmp = New-Object System.Drawing.Bitmap($bmp.Width, $bmp.Height, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
  try {
    $g = [System.Drawing.Graphics]::FromImage($tmp)
    try { $g.DrawImage($bmp, $rect) } finally { $g.Dispose() }
    $bd = $tmp.LockBits($rect, [System.Drawing.Imaging.ImageLockMode]::ReadOnly, [System.Drawing.Imaging.PixelFormat]::Format32bppArgb)
    try {
      $len = [Math]::Abs($bd.Stride) * $tmp.Height
      $bytes = New-Object byte[] $len
      [System.Runtime.InteropServices.Marshal]::Copy($bd.Scan0, $bytes, 0, $len)
      for ($i = 3; $i -lt $len; $i += 4) {
        if ($bytes[$i] -lt 250) { return $true }
      }
      return $false
    } finally { $tmp.UnlockBits($bd) }
  } finally { $tmp.Dispose() }
}

function Resize-Bitmap([System.Drawing.Bitmap]$bmp, [int]$nw, [int]$nh, [bool]$whiteBg) {
  $pf = if ($whiteBg) { [System.Drawing.Imaging.PixelFormat]::Format24bppRgb } else { [System.Drawing.Imaging.PixelFormat]::Format32bppArgb }
  $dst = New-Object System.Drawing.Bitmap($nw, $nh, $pf)
  $g = [System.Drawing.Graphics]::FromImage($dst)
  try {
    $g.InterpolationMode = [System.Drawing.Drawing2D.InterpolationMode]::HighQualityBicubic
    $g.SmoothingMode = [System.Drawing.Drawing2D.SmoothingMode]::HighQuality
    $g.PixelOffsetMode = [System.Drawing.Drawing2D.PixelOffsetMode]::HighQuality
    $g.CompositingQuality = [System.Drawing.Drawing2D.CompositingQuality]::HighQuality
    if ($whiteBg) { $g.Clear([System.Drawing.Color]::White) }
    $g.DrawImage($bmp, 0, 0, $nw, $nh)
  } finally { $g.Dispose() }
  return $dst
}

$origSize = (Get-Item -LiteralPath $srcPath).Length
$zin = [System.IO.Compression.ZipFile]::OpenRead($srcPath)
$outBlobs = [ordered]@{}
$existingSet = New-Object 'System.Collections.Generic.HashSet[string]'
$renames = @{}
$totalImgs = 0
$compressedImgs = 0
$pngConverted = 0
$isPpt = $false

try {
  foreach ($e in $zin.Entries) {
    if ($e.FullName.ToLowerInvariant().StartsWith('_xmlsignatures/')) {
      Write-Output ('SNAPKIT_JSON:' + (@{ ok = $false; message = 'signed_doc' } | ConvertTo-Json -Compress))
      exit 0
    }
    [void]$existingSet.Add($e.FullName)
    if ($e.FullName.StartsWith('ppt/')) { $isPpt = $true }
  }
  $prefix = if ($isPpt) { 'ppt/' } else { 'word/' }
  $mediaPrefix = if ($isPpt) { 'ppt/media/' } else { 'word/media/' }
  $slideCx = if ($isPpt) { [long]12192000 } else { [long]0 }
  $slideCy = if ($isPpt) { [long]6858000 } else { [long]0 }
  if ($isPpt) {
    $pEntry = $zin.GetEntry('ppt/presentation.xml')
    if ($pEntry) {
      try {
        $psr = New-Object System.IO.StreamReader($pEntry.Open()); $pxml = [xml]$psr.ReadToEnd(); $psr.Dispose()
        $szNode = $pxml.SelectSingleNode("//*[local-name()='sldSz']")
        if ($szNode -and $szNode.Attributes['cx'] -and $szNode.Attributes['cy']) {
          $slideCx = [long]$szNode.Attributes['cx'].Value
          $slideCy = [long]$szNode.Attributes['cy'].Value
        }
      } catch {}
    }
    $fallbackMaxPx = [Math]::Max(1240, [int][Math]::Round([Math]::Max($slideCx, $slideCy) / 914400.0 * $targetPpi))
  }

  function Record-Emu([hashtable]$map, [string]$mp, [long]$cx, [long]$cy) {
    if ([string]::IsNullOrEmpty($mp) -or $cx -le 0 -or $cy -le 0) { return }
    $k = $mp.ToLowerInvariant()
    if (-not $map.ContainsKey($k)) { $map[$k] = @($cx, $cy) }
    else {
      if ($cx -gt $map[$k][0]) { $map[$k][0] = $cx }
      if ($cy -gt $map[$k][1]) { $map[$k][1] = $cy }
    }
  }

  function Get-XfrmExt($propNode) {
    $ex = [long]0; $ey = [long]0; $cex = [long]0; $cey = [long]0
    if ($propNode) {
      $xf = $propNode.SelectSingleNode("./*[local-name()='xfrm']")
      if ($xf) {
        $en = $xf.SelectSingleNode("./*[local-name()='ext']")
        $cn = $xf.SelectSingleNode("./*[local-name()='chExt']")
        if ($en -and $en.Attributes['cx'] -and $en.Attributes['cy']) { $ex = [long]$en.Attributes['cx'].Value; $ey = [long]$en.Attributes['cy'].Value }
        if ($cn -and $cn.Attributes['cx'] -and $cn.Attributes['cy']) { $cex = [long]$cn.Attributes['cx'].Value; $cey = [long]$cn.Attributes['cy'].Value }
      }
    }
    return @($ex, $ey, $cex, $cey)
  }

  function Extract-BlipsCrop($nd, [hashtable]$rmap) {
    $rids = New-Object System.Collections.Generic.List[string]
    $cl = 0; $cr = 0; $ct = 0; $cb = 0
    foreach ($srNode in $nd.SelectNodes(".//*[local-name()='srcRect']")) {
      if ($srNode.Attributes['l']) { $cl = [int]$srNode.Attributes['l'].Value }
      if ($srNode.Attributes['r']) { $cr = [int]$srNode.Attributes['r'].Value }
      if ($srNode.Attributes['t']) { $ct = [int]$srNode.Attributes['t'].Value }
      if ($srNode.Attributes['b']) { $cb = [int]$srNode.Attributes['b'].Value }
    }
    foreach ($bl in $nd.SelectNodes(".//*[local-name()='blip']")) {
      foreach ($at in $bl.Attributes) {
        if ($at.LocalName -eq 'embed' -and $rmap.ContainsKey($at.Value)) { [void]$rids.Add($rmap[$at.Value]) }
      }
    }
    $visX = [Math]::Max(0.05, [Math]::Min(1.0, (100000 - $cl - $cr) / 100000.0))
    $visY = [Math]::Max(0.05, [Math]::Min(1.0, (100000 - $ct - $cb) / 100000.0))
    return @($rids, $visX, $visY)
  }

  function Walk-XmlNode($el, [hashtable]$rmap, [hashtable]$mediaEmu, [double]$sx, [double]$sy, [long]$slideCx, [long]$slideCy) {
    $tag = $el.LocalName
    if ($tag -eq 'grpSp' -or $tag -eq 'wgp') {
      $gp = $el.SelectSingleNode("./*[local-name()='grpSpPr']")
      $xm = Get-XfrmExt $gp
      $nsx = if ($xm[0] -gt 0 -and $xm[2] -gt 0) { $sx * ($xm[0] / [double]$xm[2]) } else { $sx }
      $nsy = if ($xm[1] -gt 0 -and $xm[3] -gt 0) { $sy * ($xm[1] / [double]$xm[3]) } else { $sy }
      foreach ($ch in $el.ChildNodes) {
        if ($ch.NodeType -eq [System.Xml.XmlNodeType]::Element) { Walk-XmlNode $ch $rmap $mediaEmu $nsx $nsy $slideCx $slideCy }
      }
      return
    }
    if ($tag -eq 'pic' -or $tag -eq 'sp') {
      $spPr = $el.SelectSingleNode("./*[local-name()='spPr']")
      $xm = Get-XfrmExt $spPr
      if ($xm[0] -gt 0 -and $xm[1] -gt 0) {
        $bc = Extract-BlipsCrop $el $rmap
        if ($bc[0].Count -gt 0) {
          $effCx = [long][Math]::Round(($xm[0] * $sx) / $bc[1])
          $effCy = [long][Math]::Round(($xm[1] * $sy) / $bc[2])
          foreach ($mp in $bc[0]) { Record-Emu $mediaEmu $mp $effCx $effCy }
          return
        }
      }
    }
    if ($tag -eq 'inline' -or $tag -eq 'anchor') {
      $ex = [long]0; $ey = [long]0
      foreach ($en in $el.SelectNodes(".//*[local-name()='extent' or local-name()='ext']")) {
        if ($en.Attributes['cx'] -and $en.Attributes['cy']) {
          $scx = [long]$en.Attributes['cx'].Value; $scy = [long]$en.Attributes['cy'].Value
          if ($scx -gt $ex) { $ex = $scx }
          if ($scy -gt $ey) { $ey = $scy }
        }
      }
      if ($ex -gt 0 -and $ey -gt 0) {
        $bc = Extract-BlipsCrop $el $rmap
        foreach ($mp in $bc[0]) { Record-Emu $mediaEmu $mp ([long][Math]::Round($ex / $bc[1])) ([long][Math]::Round($ey / $bc[2])) }
        return
      }
    }
    if ($tag -eq 'bgPr' -and $slideCx -gt 0 -and $slideCy -gt 0) {
      $bc = Extract-BlipsCrop $el $rmap
      foreach ($mp in $bc[0]) { Record-Emu $mediaEmu $mp ([long][Math]::Round($slideCx / $bc[1])) ([long][Math]::Round($slideCy / $bc[2])) }
      return
    }
    foreach ($ch in $el.ChildNodes) {
      if ($ch.NodeType -eq [System.Xml.XmlNodeType]::Element) { Walk-XmlNode $ch $rmap $mediaEmu $sx $sy $slideCx $slideCy }
    }
  }

  # Parse EMU display boxes recursively with nested group transform scaling
  $mediaEmu = @{}
  foreach ($e in $zin.Entries) {
    if ($e.FullName.StartsWith($prefix) -and $e.FullName.EndsWith('.rels') -and $e.FullName.Contains('/_rels/')) {
      $sp = $e.FullName -split '/_rels/', 2
      $owner = if ($sp[0]) { $sp[0] + '/' + $sp[1].Substring(0, $sp[1].Length - 5) } else { $sp[1].Substring(0, $sp[1].Length - 5) }
      $ownerEntry = $zin.GetEntry($owner)
      if (-not $ownerEntry) { continue }
      try {
        $rs = $e.Open(); $sr = New-Object System.IO.StreamReader($rs); $rxml = [xml]$sr.ReadToEnd(); $sr.Dispose(); $rs.Dispose()
        $rmap = @{}
        foreach ($rel in $rxml.Relationships.Relationship) {
          if ($rel.Id -and $rel.TargetMode -ne 'External') {
            $np = Norm-ZipPath $owner $rel.Target
            if ($np -and $np.ToLowerInvariant().Contains('/media/')) { $rmap[$rel.Id] = $np }
          }
        }
        if ($rmap.Count -eq 0) { continue }
        $os = $ownerEntry.Open(); $osr = New-Object System.IO.StreamReader($os); $oxml = [xml]$osr.ReadToEnd(); $osr.Dispose(); $os.Dispose()
        if ($oxml.DocumentElement) { Walk-XmlNode $oxml.DocumentElement $rmap $mediaEmu 1.0 1.0 $slideCx $slideCy }
      } catch {}
    }
  }

  foreach ($e in $zin.Entries) {
    $msRaw = New-Object System.IO.MemoryStream
    $es = $e.Open(); $es.CopyTo($msRaw); $es.Dispose()
    $raw = $msRaw.ToArray(); $msRaw.Dispose()
    $name = $e.FullName
    if (-not $name.StartsWith($mediaPrefix) -or $name.EndsWith('/')) { $outBlobs[$name] = $raw; continue }
    $ext = [System.IO.Path]::GetExtension($name).ToLowerInvariant()
    if ($ext -notin @('.jpg', '.jpeg', '.png', '.bmp', '.tif', '.tiff')) { $outBlobs[$name] = $raw; continue }
    $totalImgs += 1
    try {
      $msIn = New-Object System.IO.MemoryStream(,$raw)
      $bmp = New-Object System.Drawing.Bitmap($msIn)
    } catch { $outBlobs[$name] = $raw; continue }

    try {
      $ow = $bmp.Width; $oh = $bmp.Height
      $nw = $ow; $nh = $oh; $resized = $false
      $nameKey = $name.ToLowerInvariant()
      if ($mediaEmu.ContainsKey($nameKey)) {
        $reqW = [Math]::Max(64, [int][Math]::Round($mediaEmu[$nameKey][0] / 914400.0 * $targetPpi))
        $reqH = [Math]::Max(64, [int][Math]::Round($mediaEmu[$nameKey][1] / 914400.0 * $targetPpi))
        if ($ow -gt ($reqW * 1.05) -or $oh -gt ($reqH * 1.05)) {
          $ratio = [Math]::Min([Math]::Max($reqW / [double]$ow, $reqH / [double]$oh), 1.0)
          if ($ratio -lt 0.95) {
            $nw = [Math]::Max(1, [int][Math]::Round($ow * $ratio))
            $nh = [Math]::Max(1, [int][Math]::Round($oh * $ratio))
            $resized = ($nw -lt $ow -or $nh -lt $oh)
          }
        }
      } else {
        $longest = [Math]::Max($ow, $oh)
        if ($longest -gt ($fallbackMaxPx * 1.05)) {
          $ratio = $fallbackMaxPx / [double]$longest
          $nw = [Math]::Max(1, [int][Math]::Round($ow * $ratio))
          $nh = [Math]::Max(1, [int][Math]::Round($oh * $ratio))
          $resized = ($nw -lt $ow -or $nh -lt $oh)
        }
      }

      $newBytes = $null; $newExt = $ext; $convFake = $false
      if ($ext -eq '.png') {
        $realAlpha = Has-RealAlpha $bmp
        $bestPngLen = $raw.Length
        $pb = $null
        if ($resized) {
          $workP = Resize-Bitmap $bmp $nw $nh (-not $realAlpha)
          $msP = New-Object System.IO.MemoryStream
          try { $workP.Save($msP, [System.Drawing.Imaging.ImageFormat]::Png); $pb = $msP.ToArray() } finally { $msP.Dispose(); $workP.Dispose() }
          if ($pb.Length -lt $bestPngLen) { $bestPngLen = $pb.Length }
        }
        if (-not $realAlpha -and $pngToJpg -and ($raw.Length -ge 51200 -or $resized)) {
          $work = Resize-Bitmap $bmp $nw $nh $true
          $msOut = New-Object System.IO.MemoryStream
          try { $work.Save($msOut, $jpegCodec, $encParams); $jb = $msOut.ToArray() } finally { $msOut.Dispose(); $work.Dispose() }
          if ($jb.Length -lt $raw.Length -and $jb.Length -le ($bestPngLen * 0.70)) { $newBytes = $jb; $newExt = '.jpg'; $convFake = $true }
        }
        if ($null -eq $newBytes -and $null -ne $pb -and $pb.Length -lt $raw.Length) {
          $newBytes = $pb
        }
      } elseif ($ext -in @('.bmp', '.tif', '.tiff')) {
        $work = Resize-Bitmap $bmp $nw $nh $true
        $msOut = New-Object System.IO.MemoryStream
        try { $work.Save($msOut, $jpegCodec, $encParams); $jb = $msOut.ToArray() } finally { $msOut.Dispose(); $work.Dispose() }
        if ($jb.Length -lt $raw.Length) { $newBytes = $jb; $newExt = '.jpg' }
      } else {
        $work = Resize-Bitmap $bmp $nw $nh $true
        $msOut = New-Object System.IO.MemoryStream
        try { $work.Save($msOut, $jpegCodec, $encParams); $jb = $msOut.ToArray() } finally { $msOut.Dispose(); $work.Dispose() }
        if ($jb.Length -lt $raw.Length) { $newBytes = $jb }
      }

      if ($null -ne $newBytes -and $newBytes.Length -lt $raw.Length) {
        $targetName = $name
        if ($newExt -ne $ext) {
          $stem = $name.Substring(0, $name.Length - $ext.Length)
          $cand = $stem + $newExt; $i = 1
          while ($existingSet.Contains($cand) -or $outBlobs.Contains($cand)) { $cand = $stem + '_c' + $i + $newExt; $i += 1 }
          $targetName = $cand
          $renames[[System.IO.Path]::GetFileName($name)] = [System.IO.Path]::GetFileName($targetName)
          [void]$existingSet.Add($targetName)
        }
        $outBlobs[$targetName] = $newBytes
        $compressedImgs += 1
        if ($convFake) { $pngConverted += 1 }
      } else {
        $outBlobs[$name] = $raw
      }
    } finally { $bmp.Dispose(); $msIn.Dispose() }
  }
} finally { $zin.Dispose() }

if ($renames.Count -gt 0) {
  $keys = @($outBlobs.Keys)
  foreach ($k in $keys) {
    if ($k.EndsWith('.rels')) {
      $txt = [System.Text.Encoding]::UTF8.GetString($outBlobs[$k])
      $changed = $false
      foreach ($oldBn in $renames.Keys) {
        $newBn = $renames[$oldBn]
        $pat = '(?i)(Target="(?:[^"]*/)?)' + [regex]::Escape($oldBn) + '"'
        $nt = [regex]::Replace($txt, $pat, { param($m) $m.Groups[1].Value + $newBn + '"' })
        if ($nt -ne $txt) { $txt = $nt; $changed = $true }
      }
      if ($changed) { $outBlobs[$k] = [System.Text.Encoding]::UTF8.GetBytes($txt) }
    }
  }
  if ($outBlobs.Contains('[Content_Types].xml')) {
    $ct = [System.Text.Encoding]::UTF8.GetString($outBlobs['[Content_Types].xml'])
    foreach ($oldBn in $renames.Keys) {
      $ct = [regex]::Replace($ct, '(?i)<Override\b[^>]*PartName=[\x22\x27][^\x22\x27]*/' + [regex]::Escape($oldBn) + '[\x22\x27][^>]*/>', '')
    }
    if ($ct -notmatch '(?i)Extension=[\x22\x27]jpg[\x22\x27]') {
      $ct = $ct.Replace('</Types>', '<Default Extension="jpg" ContentType="image/jpeg"/></Types>')
    }
    $outBlobs['[Content_Types].xml'] = [System.Text.Encoding]::UTF8.GetBytes($ct)
  }
}

if (Test-Path -LiteralPath $dstPath) { Remove-Item -LiteralPath $dstPath -Force }
$zout = [System.IO.Compression.ZipFile]::Open($dstPath, [System.IO.Compression.ZipArchiveMode]::Create)
try {
  foreach ($k in $outBlobs.Keys) {
    $ek = [System.IO.Path]::GetExtension($k).ToLowerInvariant()
    $lvl = if ($ek -in @('.jpg', '.jpeg', '.png', '.webp')) { [System.IO.Compression.CompressionLevel]::NoCompression } else { [System.IO.Compression.CompressionLevel]::Optimal }
    $entry = $zout.CreateEntry($k, $lvl)
    $s = $entry.Open()
    try { $s.Write($outBlobs[$k], 0, $outBlobs[$k].Length) } finally { $s.Dispose() }
  }
} finally { $zout.Dispose() }

$zchk = [System.IO.Compression.ZipFile]::OpenRead($dstPath)
try {
  $ctE = $zchk.GetEntry('[Content_Types].xml')
  if (-not $ctE) { throw 'Missing [Content_Types].xml' }
  $sr = New-Object System.IO.StreamReader($ctE.Open()); [void]([xml]$sr.ReadToEnd()); $sr.Dispose()
  $mainXml = if ($isPpt) { 'ppt/presentation.xml' } else { 'word/document.xml' }
  $mE = $zchk.GetEntry($mainXml)
  if ($mE) { $sr2 = New-Object System.IO.StreamReader($mE.Open()); [void]([xml]$sr2.ReadToEnd()); $sr2.Dispose() }
} finally { $zchk.Dispose() }

$newSize = (Get-Item -LiteralPath $dstPath).Length
$resObj = @{
  ok = $true
  engine = 'win_native'
  origSize = $origSize
  newSize = $newSize
  totalImgs = $totalImgs
  compressedImgs = $compressedImgs
  pngConverted = $pngConverted
}
Write-Output ('SNAPKIT_JSON:' + ($resObj | ConvertTo-Json -Compress))
`;

function buildPsCompressScript(cfgObj) {
  const cfgB64 = utf8ToBase64(JSON.stringify(cfgObj));
  return PS_COMPRESS_TEMPLATE.replace("__CFG_B64__", cfgB64);
}

const PS_OFFICE_CONVERT_TEMPLATE = String.raw`
$ErrorActionPreference = 'Stop'
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
$cfg = [System.Text.Encoding]::UTF8.GetString([Convert]::FromBase64String('__CFG_B64__')) | ConvertFrom-Json
if ($cfg.isPpt) {
  $app = $null; $pres = $null
  try {
    $app = New-Object -ComObject PowerPoint.Application
    $pres = $app.Presentations.Open($cfg.srcPath, $true, $false, $false)
    $pres.SaveAs($cfg.dstPath, 24)
  } finally {
    if ($pres) { try { $pres.Close() } catch {} }
    if ($app) { try { $app.Quit() } catch {} }
    [GC]::Collect(); [GC]::WaitForPendingFinalizers()
  }
} else {
  $app = $null; $doc = $null
  try {
    $app = New-Object -ComObject Word.Application
    $app.Visible = $false
    $app.DisplayAlerts = 0
    $doc = $app.Documents.Open($cfg.srcPath, $false, $true, $false, '')
    $doc.SaveAs2($cfg.dstPath, 16)
  } finally {
    if ($doc) { try { $doc.Close($false) } catch {} }
    if ($app) { try { $app.Quit($false) } catch {} }
    [GC]::Collect(); [GC]::WaitForPendingFinalizers()
  }
}
Write-Output 'SNAPKIT_JSON:{"ok":true}'
`;

function buildPsOfficeConvertScript(srcPath, dstPath, isPpt) {
  const cfgB64 = utf8ToBase64(JSON.stringify({ srcPath, dstPath, isPpt }));
  return PS_OFFICE_CONVERT_TEMPLATE.replace("__CFG_B64__", cfgB64);
}

async function convertLegacyToModern(srcPath, targetExt, tempDir, sofficePath, api) {
  const info = splitPath(srcPath);
  const convertedPath = joinPath(tempDir, `${info.stem}${targetExt}`);

  if (sofficePath) {
    const profileDir = joinPath(tempDir, `lo_${Date.now()}_${Math.floor(Math.random() * 1e5)}`);
    await api.fs.mkdir(profileDir);
    const encodedPath = profileDir
      .replace(/\\/g, "/")
      .split("/")
      .map((seg, i) => (i === 0 && /^[a-zA-Z]:$/.test(seg) ? seg : encodeURIComponent(seg)))
      .join("/");
    const uri = "file:///" + encodedPath;
    const fmt = targetExt === ".pptx" ? "pptx" : "docx";
    const res = await api.exec(
      sofficePath,
      ["--headless", `-env:UserInstallation=${uri}`, "--convert-to", fmt, "--outdir", tempDir, srcPath],
      { timeoutMs: 120000 }
    );
    if (res.code === 0 && (await api.fs.exists(convertedPath))) {
      return { ok: true, path: convertedPath, converter: "LibreOffice" };
    }
  }

  // Fallback to local Microsoft Office COM if installed
  const psFile = joinPath(tempDir, "office_convert.ps1");
  await api.fs.writeText(psFile, buildPsOfficeConvertScript(srcPath, convertedPath, targetExt === ".pptx"));
  const res = await api.exec(
    "powershell.exe",
    ["-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", psFile],
    { timeoutMs: 120000 }
  );
  if (res.code === 0 && (await api.fs.exists(convertedPath))) {
    return { ok: true, path: convertedPath, converter: "Office COM" };
  }
  return {
    ok: false,
    message: "未检测到 LibreOffice 或 Microsoft Office，无法转换旧版 .doc/.ppt"
  };
}

async function compressModernDoc(srcPath, dstPath, ppi, pngToJpg, pyEngine, tempWorkDir, api) {
  if (pyEngine) {
    const res = await api.exec(
      pyEngine.cmd,
      [...pyEngine.prefix, "-c", PY_COMPRESS_SCRIPT, srcPath, dstPath, String(ppi), pngToJpg ? "1" : "0"],
      { timeoutMs: 120000 }
    );
    if (res.code === 0) {
      const parsed = extractMarkerJson(res.stdout);
      if (parsed) {
        if (parsed.ok) return parsed;
        if (parsed.message) return parsed;
      }
    }
    // Python execution failed unexpectedly -> fall back to Windows native
  }

  const psFile = joinPath(tempWorkDir, `compress_${Date.now()}_${Math.floor(Math.random() * 1e5)}.ps1`);
  await api.fs.writeText(psFile, buildPsCompressScript({ srcPath, dstPath, ppi, pngToJpg }));
  const res = await api.exec(
    "powershell.exe",
    ["-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", psFile],
    { timeoutMs: 120000 }
  );
  if (res.code === 0) {
    const parsed = extractMarkerJson(res.stdout);
    if (parsed) {
      if (parsed.message === "signed_doc") {
        parsed.message = "文档包含数字签名，已跳过以免破坏签名";
      }
      if (parsed.engine === "win_native") parsed.engine = "Windows 原生 (.NET)";
      return parsed;
    }
  }
  const errLine = String(res.stderr || res.stdout || "压缩失败").trim().split(/\r?\n/)[0];
  return { ok: false, message: errLine || "文档压缩失败" };
}

async function getTempWorkDir(api) {
  const probe = await api.exec(
    "powershell.exe",
    ["-NoProfile", "-Command", "Write-Output ([System.IO.Path]::GetTempPath())"],
    { timeoutMs: 10000 }
  );
  const baseTemp = (probe.stdout || "").trim().replace(/[\\/]+$/, "");
  if (!baseTemp) return null;
  const work = joinPath(baseTemp, `snapkit_doccomp_${Date.now()}_${Math.floor(Math.random() * 1e5)}`);
  await api.fs.mkdir(work);
  return work;
}

async function cleanupTempDir(dir, api) {
  if (!dir) return;
  await api.exec(
    "powershell.exe",
    [
      "-NoProfile",
      "-NonInteractive",
      "-Command",
      `Remove-Item -LiteralPath '${dir.replace(/'/g, "''")}' -Recurse -Force -ErrorAction SilentlyContinue`
    ],
    { timeoutMs: 10000 }
  );
}

export async function run({ context, inputs, api }) {
  const rawFiles = Array.isArray(context.files) ? context.files : [];
  const targets = [];
  for (const f of rawFiles) {
    const info = splitPath(f);
    if (info.name.startsWith("~$")) continue;
    if (MODERN_EXTS.includes(info.ext) || LEGACY_EXTS.includes(info.ext)) {
      targets.push({ path: f, ...info });
    }
  }
  if (targets.length === 0) {
    return {
      ok: false,
      message: "请先在资源管理器中选中 Word 或 PPT 文件（.docx / .pptx / .doc / .ppt）"
    };
  }

  const ppi = Number(inputs.ppi) || 150;
  const outputMode = inputs.outputMode === "replace" ? "replace" : "copy";
  const pngToJpg = inputs.pngToJpg !== false;

  const tempWorkDir = await getTempWorkDir(api);
  if (!tempWorkDir) {
    return { ok: false, message: "无法创建临时工作目录" };
  }

  const pyEngine = await detectPythonPillow(api);
  const hasLegacy = targets.some((t) => LEGACY_EXTS.includes(t.ext));
  const sofficePath = hasLegacy ? await detectLibreOffice(api) : null;

  const results = [];
  let totalOrig = 0;
  let totalNew = 0;
  let usedEngine = pyEngine ? "Python + Pillow" : "Windows 原生 (.NET)";

  try {
    for (let idx = 0; idx < targets.length; idx += 1) {
      const item = targets[idx];
      const origStat = await api.fs.stat(item.path);
      if (!origStat.exists || origStat.isDir) continue;
      const origDiskSize = origStat.size;

      const isLegacy = LEGACY_EXTS.includes(item.ext);
      const modernExt = item.ext === ".ppt" || item.ext === ".pptx" ? ".pptx" : ".docx";
      let inputForCompress = item.path;

      if (isLegacy) {
        const subDir = joinPath(tempWorkDir, `conv_${idx}`);
        await api.fs.mkdir(subDir);
        const conv = await convertLegacyToModern(item.path, modernExt, subDir, sofficePath, api);
        if (!conv.ok) {
          results.push({ ok: false, name: item.name, message: conv.message });
          continue;
        }
        inputForCompress = conv.path;
      }

      const tmpOut = joinPath(tempWorkDir, `out_${idx}${modernExt}`);
      const comp = await compressModernDoc(inputForCompress, tmpOut, ppi, pngToJpg, pyEngine, tempWorkDir, api);
      if (!comp.ok) {
        results.push({ ok: false, name: item.name, message: comp.message || "压缩失败" });
        continue;
      }
      if (comp.engine) usedEngine = comp.engine;

      const finalNewSize = comp.newSize;
      // Never inflate an already-compact modern doc
      if (!isLegacy && finalNewSize >= origDiskSize) {
        results.push({
          ok: true,
          skipped: true,
          name: item.name,
          origSize: origDiskSize,
          newSize: origDiskSize,
          compressedImgs: 0,
          pngConverted: 0,
          outPath: item.path
        });
        totalOrig += origDiskSize;
        totalNew += origDiskSize;
        continue;
      }

      let finalPath = "";
      try {
        if (outputMode === "replace") {
          const destSame = joinPath(item.dir, `${item.stem}${modernExt}`);
          await api.trash(item.path);
          if (isLegacy && (await api.fs.exists(destSame))) {
            finalPath = await resolveUniqueTarget(item.dir, `${item.stem}_${ppi}ppi`, modernExt, api);
          } else {
            finalPath = destSame;
          }
          await api.fs.move(tmpOut, finalPath);
        } else {
          finalPath = await resolveUniqueTarget(item.dir, `${item.stem}_${ppi}ppi`, modernExt, api);
          await api.fs.move(tmpOut, finalPath);
        }
      } catch (err) {
        results.push({
          ok: false,
          name: item.name,
          message: `写入失败（文件可能正被打开占用）: ${err && err.message ? err.message : ""}`
        });
        continue;
      }

      totalOrig += origDiskSize;
      totalNew += finalNewSize;
      results.push({
        ok: true,
        skipped: false,
        name: item.name,
        origSize: origDiskSize,
        newSize: finalNewSize,
        compressedImgs: comp.compressedImgs,
        pngConverted: comp.pngConverted,
        outPath: finalPath
      });
    }
  } finally {
    await cleanupTempDir(tempWorkDir, api);
  }

  const okItems = results.filter((r) => r.ok);
  const failItems = results.filter((r) => !r.ok);

  if (okItems.length === 0) {
    return {
      ok: false,
      message: failItems[0] ? `${failItems[0].name}: ${failItems[0].message}` : "未完成任何文档压缩"
    };
  }

  if (results.length === 1) {
    const r = okItems[0];
    const saved = Math.max(0, r.origSize - r.newSize);
    const pct = r.origSize > 0 ? ((saved / r.origSize) * 100).toFixed(1) : "0.0";
    return {
      ok: true,
      output: {
        type: "view_kv",
        title: r.skipped ? "文档已足够精简" : `已压缩至 ${ppi} ppi`,
        items: [
          { label: "文档", value: r.name, copyable: true },
          {
            label: "体积变化",
            value: r.skipped
              ? `${formatBytes(r.origSize)}（无需压缩）`
              : `${formatBytes(r.origSize)} -> ${formatBytes(r.newSize)}（节省 ${pct}%）`,
            copyable: true
          },
          {
            label: "图片处理",
            value: `优化 ${r.compressedImgs} 张` + (r.pngConverted > 0 ? `，假透明转 JPG ${r.pngConverted} 张` : ""),
            copyable: false
          },
          { label: "执行引擎", value: usedEngine, copyable: false },
          { label: "输出路径", value: r.outPath, copyable: true }
        ]
      }
    };
  }

  const rows = results.map((r) => {
    if (!r.ok) return [r.name, "-", "失败", r.message];
    if (r.skipped) return [r.name, formatBytes(r.origSize), formatBytes(r.newSize), "已精简"];
    const saved = Math.max(0, r.origSize - r.newSize);
    const pct = r.origSize > 0 ? `${((saved / r.origSize) * 100).toFixed(1)}%` : "0%";
    return [r.name, formatBytes(r.origSize), formatBytes(r.newSize), `-${pct}`];
  });
  const totalSaved = Math.max(0, totalOrig - totalNew);
  const totalPct = totalOrig > 0 ? `${((totalSaved / totalOrig) * 100).toFixed(1)}%` : "0%";
  rows.push(["合计", formatBytes(totalOrig), formatBytes(totalNew), `-${totalPct}`]);

  return {
    ok: true,
    output: {
      type: "view_table",
      title: `文档图压缩完成（${okItems.length}/${results.length} · ${usedEngine}）`,
      columns: ["文档", "原体积", "压缩后", "节省"],
      rows
    }
  };
}
