/**
 * SnapKit Action 模式标准模板
 * 适用场景：一键完成操作（如浏览安装目录、解散文件夹、快速解压、文本快速清理）。
 */
export async function run({ context, api }) {
  const text = (context.selection || context.clipboard || "").trim();
  if (!text) {
    return { ok: false, message: "未检测到可用文本" };
  }

  // 在此处编写纯逻辑处理
  const result = text.replace(/\s+/g, " ");

  return {
    ok: true,
    output: {
      type: "copy_and_toast",
      text: result,
      message: "已清理空白并复制到剪贴板"
    }
  };
}
