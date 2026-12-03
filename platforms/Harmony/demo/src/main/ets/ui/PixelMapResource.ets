import { image } from '@kit.ImageKit';

/**
 * Demo PixelMap helpers centralize RGBA-preview creation and suppress system-resource exceptions
 * during cleanup.
 *
 * Demo PixelMap 资源工具：集中创建 RGBA 预览，并吞掉清理阶段的系统资源异常。
 */
export class PixelMapResource {
  /**
   * Decode an in-memory JPEG, always release its ImageSource, and return an owned PixelMap or undefined.
   * The caller releases a successful map even if its async request becomes stale.
   *
   * 解码内存 JPEG 并始终释放 ImageSource，返回独立 PixelMap 或 undefined；即使异步请求过期，成功图像也由调用方释放。
   */
  static async createJpeg(jpeg: ArrayBuffer): Promise<image.PixelMap | undefined> {
    let source: image.ImageSource | undefined = undefined;
    try {
      source = image.createImageSource(jpeg);
      return await source.createPixelMap();
    } catch (_) {
      return undefined;
    } finally {
      try { await source?.release(); } catch (_) {}
    }
  }

  /**
   * Create an immutable RGBA preview or return undefined on allocation/format failure. Ownership
   * transfers to the caller only for a successful PixelMap.
   *
   * 创建不可变 RGBA 预览，分配/格式失败返回 undefined，仅成功 PixelMap 转交调用方持有。
   */
  static async createRgba(rgba: ArrayBuffer, width: number,
    height: number): Promise<image.PixelMap | undefined> {
    try {
      const options: image.InitializationOptions = {
        size: { width: width, height: height },
        srcPixelFormat: image.PixelMapFormat.RGBA_8888,
        pixelFormat: image.PixelMapFormat.RGBA_8888,
        editable: false
      };
      return await image.createPixelMap(rgba, options);
    } catch (_) {
      return undefined;
    }
  }

  /**
   * Best-effort native image cleanup accepting undefined; release failures must not replace the original
   * operation outcome. Clear the caller reference separately when relinquishing ownership.
   *
   * 接受 undefined 的原生图像尽力清理，释放失败不覆盖原操作结果，放弃持有时调用方还须自行清空引用。
   */
  static async release(pixelMap: image.PixelMap | undefined): Promise<void> {
    if (pixelMap === undefined) {
      return;
    }
    try {
      await pixelMap.release();
    } catch (_) {
    }
  }
}
