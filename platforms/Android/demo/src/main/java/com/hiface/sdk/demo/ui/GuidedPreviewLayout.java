package com.hiface.sdk.demo.ui;

/** Display geometry shared by the circular guide and the fitted live preview. */
public final class GuidedPreviewLayout {
    private GuidedPreviewLayout() {}

    public static float diameter(int width, int height) {
        return Math.min(width, height) * (height >= width ? 0.8f : 0.7f);
    }

    public static float centerY(int width, int height) {
        return height * (height >= width ? 0.43f : 0.5f);
    }

    /**
     * Scale an already fitted preview to 84% (8% per edge), keeping at least 2 dp beyond the
     * circle on each side. Both CameraX and USB apply this to the display only.
     *
     * 以等比适配后的预览为基准，宽高取 84%（每边内收 8%），短边在圆框两侧至少各留 2 dp。
     * CameraX 和 USB 相机都只调整显示画面。
     */
    public static float scaleFromFit(int width, int height, float fittedShortSide, float density) {
        return Math.max(0.84f, (diameter(width, height) + 4 * density) / fittedShortSide);
    }

    public static float imageScale(int width, int height, int imageWidth, int imageHeight, float density) {
        if (width <= 0 || height <= 0 || imageWidth <= 0 || imageHeight <= 0) return 1f;
        float fit = Math.min((float) width / imageWidth, (float) height / imageHeight);
        return fit * scaleFromFit(width, height, fit * Math.min(imageWidth, imageHeight), density);
    }
}
