/**
 * Fitted preview dimensions shared by the Surface viewfinder and coordinate layout.
 *
 * Surface 取景框及坐标布局共用的适配后预览尺寸。
 */
export interface CameraPreviewBounds {
  readonly width: number;
  readonly height: number;
}

export interface CameraGuideBounds {
  readonly centerX: number;
  readonly centerY: number;
  readonly radius: number;
}

/**
 * Fit the negotiated frame aspect ratio inside the available viewfinder so preview and overlays use
 * consistent geometry.
 *
 * 在可用取景框内保持协商帧宽高比，使预览和叠加层使用一致几何。
 */
export class CameraPreviewLayout {
  static guideBounds(viewportWidth: number, viewportHeight: number): CameraGuideBounds {
    const portrait: boolean = viewportHeight >= viewportWidth;
    return {
      centerX: viewportWidth / 2,
      centerY: viewportHeight * (portrait ? 0.43 : 0.5),
      radius: Math.min(viewportWidth, viewportHeight) * (portrait ? 0.8 : 0.7) / 2
    };
  }

  /**
   * Target 84% of the aspect-fitted preview (8% per edge). The short side must cover the circle
   * plus 2 vp on either side. This sizes the display surface only.
   *
   * 以等比适配后的预览为基准，宽高取 84%（每边内收 8%）。短边至少覆盖圆框并在两侧各留 2 vp，仅调整显示尺寸。
   */
  static guidedBounds(contentAspect: number,
    viewportWidth: number, viewportHeight: number): CameraPreviewBounds {
    const fitted: CameraPreviewBounds = CameraPreviewLayout.centeredBounds(contentAspect, viewportWidth, viewportHeight);
    const guide: CameraGuideBounds = CameraPreviewLayout.guideBounds(viewportWidth, viewportHeight);
    const minimumSpan: number = guide.radius * 2 + 4;
    const scale: number = Math.max(0.84, minimumSpan / Math.min(fitted.width, fitted.height));
    return { width: fitted.width * scale, height: fitted.height * scale };
  }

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
