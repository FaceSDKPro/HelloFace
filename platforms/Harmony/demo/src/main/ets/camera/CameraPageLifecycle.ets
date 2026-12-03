/**
 * Forward @Entry foreground/background events directly to the camera screen, independent of background
 * UI redraws.
 *
 * @Entry 的前后台事件直接通知相机页，不依赖后台是否还有 UI 重绘。
 */
export class CameraPageLifecycle {
  private leaveHandler: (() => void) | undefined = undefined;
  private bindingSequence: number = 0;
  private backHandler: (() => boolean) | undefined = undefined;
  // Foreground state survives child-page rebinding so a new page can pause immediately.
  private active: boolean = true;
  private pauseHandler: (() => void) | undefined = undefined;
  private resumeHandler: (() => void) | undefined = undefined;

  /**
   * Attach the current child-page callbacks and return the binding ID required for unbind(). If the root
   * is already inactive, pause the new child immediately rather than waiting for another page-hide event.
   *
   * 绑定当前子页回调并返回解除绑定所需编号；根页已不活动时立即暂停新子页，不等待下一次隐藏事件。
   */
  bind(pause: () => void, resume: () => void, back?: () => boolean, leave?: () => void): number {
    const binding: number = ++this.bindingSequence;
    this.leaveHandler = leave;
    this.backHandler = back;
    this.pauseHandler = pause;
    this.resumeHandler = resume;
    if (!this.active) pause();
    return binding;
  }

  // A binding ID prevents an old screen from removing the current screen's callbacks.
  //
  // 绑定编号防止旧页面移除当前页面的回调。
  unbind(binding?: number): void {
    if (binding !== undefined && binding !== this.bindingSequence) return;
    this.leaveHandler = undefined;
    this.backHandler = undefined;
    this.pauseHandler = undefined;
    this.resumeHandler = undefined;
  }

  /**
   * Detach child callbacks before invoking its leave cleanup, keeping the root foreground state for the
   * next binding. The departing child cannot later unregister callbacks belonging to its replacement.
   *
   * 先解除子页回调再执行其离页清理，根页前台状态保留给下次绑定；已退出子页不能再解除替代页的回调。
   */
  leave(): void {
    const leave: (() => void) | undefined = this.leaveHandler;
    this.unbind();
    leave?.();
  }

  handleBack(): boolean { return this.backHandler?.() ?? false; }

  isActive(): boolean {
    return this.active;
  }

  pause(): void {
    if (!this.active) return;
    this.active = false;
    this.pauseHandler?.();
  }

  resume(): void {
    if (this.active) return;
    this.active = true;
    this.resumeHandler?.();
  }
}
