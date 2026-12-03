/**
 * Serialize SDK camera starts across screens; allow the next start only after the old request returns
 * its handle and cancellation completes.
 *
 * 跨页面串行启动 SDK 相机业务；旧请求返回句柄并完成取消后，才允许下一页启动。
 */
export class CameraFlowStartQueue {
  // Shared across pages because an old start may resolve after the user navigates away.
  private static tail: Promise<void> = Promise.resolve();

  /**
   * Check ownership before starting and after await; return undefined for obsolete work and dispose any
   * handle it produced through discard(). Both success and failure settle the shared tail so one failed
   * start cannot block later pages.
   *
   * 启动前及 await 后均检查归属；过期任务返回 undefined，并通过 discard() 清理其已产生句柄；成功和失败都会推进共享队尾，避免一次失败堵塞后续页面。
   */
  static run<T>(start: () => Promise<T>, isCurrent: () => boolean,
    discard: (result: T) => void): Promise<T | undefined> {
    const task: Promise<T | undefined> = CameraFlowStartQueue.tail.then(async (): Promise<T | undefined> => {
      if (!isCurrent()) return undefined;
      const result: T = await start();
      if (!isCurrent()) {
        discard(result);
        return undefined;
      }
      return result;
    });
    CameraFlowStartQueue.tail = task.then(() => {}, () => {});
    return task;
  }
}
