/**
 * Fitted preview dimensions shared by the Surface viewfinder and coordinate layout.
 *
 * Surface 取景框及坐标布局共用的适配后预览尺寸。
 */
export interface CameraPreviewBounds {
  readonly width: number;
  readonly height: number;
}

/**
 * Fit the negotiated frame aspect ratio inside the available viewfinder so preview and overlays use
 * consistent geometry.
 *
 * 在可用取景框内保持协商帧宽高比，使预览和叠加层使用一致几何。
 */
export class CameraPreviewLayout {
  static centeredBounds(contentAspect: number,
    viewportWidth: number, viewportHeight: number): CameraPreviewBounds {
    if (!Number.isFinite(contentAspect) || !Number.isFinite(viewportWidth) ||
      !Number.isFinite(viewportHeight) || contentAspect <= 0 ||
      viewportWidth <= 0 || viewportHeight <= 0) {
      throw new Error('Preview layout dimensions must be positive finite numbers');
    }
    const height: number = Math.min(viewportWidth / contentAspect, viewportHeight);
    return { width: contentAspect * height, height: height };
  }
}
