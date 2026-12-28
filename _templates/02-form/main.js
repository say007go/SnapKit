/**
 * SnapKit Form 模式标准模板
 * 适用场景：需要用户输入少量参数后再执行（如筛选文件、批量重命名、格式转换）。
 */
export async function run({ context, inputs, api }) {
  if (!context.explorerDir) {
    return { ok: false, message: "当前活动窗口不是资源管理器" };
  }

  const keyword = String(inputs.keyword || "").trim();
  if (!keyword) {
    return { ok: false, message: "请输入关键词" };
  }

  const entries = await api.fs.listDir(context.explorerDir);
  const flags = inputs.caseSensitive ? "" : "i";

  let matcher;
  try {
    matcher =
      inputs.matchMode === "regex"
        ? new RegExp(keyword, flags)
        : new RegExp(keyword.replace(/[.*+?^${}()|[\]\\]/g, "\\$&"), flags);
  } catch {
    return { ok: false, message: "正则表达式格式无效" };
  }

  const matchedNames = entries
    .filter((item) => matcher.test(item.name))
    .map((item) => item.name);

  if (matchedNames.length === 0) {
    return { ok: false, message: "当前目录没有匹配项" };
  }

  await api.explorer.select(matchedNames);

  return {
    ok: true,
    output: {
      type: "toast",
      message: `已选中 ${matchedNames.length} 个匹配项`
    }
  };
}
