export async function run({ context, api }) {
  if (!context.appPath) {
    return { ok: false, message: "未能获取当前活动程序的路径" };
  }

  await api.reveal(context.appPath);

  return {
    ok: true,
    output: { type: "silent" }
  };
}
