export async function run({ api }) {
  const picked = await api.pickColor();
  if (!picked) {
    return { ok: true, output: { type: "silent" } };
  }

  await api.clipboard.writeText(picked.hex);

  return {
    ok: true,
    output: {
      type: "view_kv",
      title: "取色结果（已复制 HEX）",
      swatch: picked.hex,
      items: [
        { label: "HEX", value: picked.hex, copyable: true },
        { label: "RGB", value: picked.rgb, copyable: true },
        { label: "HSL", value: picked.hsl, copyable: true }
      ]
    }
  };
}
