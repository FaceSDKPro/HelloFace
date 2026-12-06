import { DemoTheme } from './DemoTheme';
import { CameraGuideBounds, CameraPreviewLayout } from '../camera/CameraPreviewLayout';

const STATUS_TEXT_SIZE_VP: number = 23;
const STATUS_TEXT_GAP_VP: number = 12;
const STATUS_TEXT_HORIZONTAL_MARGIN_VP: number = 24;
/**
 * Draw the circular preview opening, guidance text, and visual countdown ring. Geometry matches the Demo
 * capture layout without modifying camera pixels sent to the SDK.
 *
 * 绘制圆形预览开口、引导文字及可视倒计时环；几何对齐 Demo 采集布局，不修改送入 SDK 的相机像素。
 */
export class FaceCaptureOverlay {
  static draw(context: CanvasRenderingContext2D, width: number, height: number,
    guide: string, countdownRemaining: number): void {
    const bounds: CameraGuideBounds = CameraPreviewLayout.guideBounds(width, height);
    const radius: number = bounds.radius;
    const centerX: number = bounds.centerX;
    const centerY: number = bounds.centerY;
    context.save();
    context.fillStyle = '#FFFFFF';
    // The page clears the transparent canvas before drawing. Fill the mask with a single path
    // so the circle stays transparent when its size or position changes.
    //
    // 页面会在重绘前清空透明画布。用同一路径绘制外框和圆孔，尺寸或圆心变化后圆孔仍然透明。
    context.beginPath();
    context.rect(0, 0, width, height);
    context.moveTo(centerX + radius, centerY);
    context.arc(centerX, centerY, radius, 0, Math.PI * 2);
    context.fill('evenodd');
    const ringRadius = Math.max(0, radius - 3);
    context.strokeStyle = 'rgba(255,255,255,0.4)';
    context.lineWidth = 1.95;
    context.beginPath();
    context.arc(centerX, centerY, ringRadius, 0, Math.PI * 2);
    context.stroke();
    context.strokeStyle = '#F7F7F7';
    context.lineWidth = 2.4;
    context.lineCap = 'round';
    context.beginPath();
    context.arc(centerX, centerY, ringRadius, -Math.PI / 2,
      -Math.PI / 2 + Math.PI * 2 * countdownRemaining);
    context.stroke();
    // Use vp to keep the guidance readable on dense screens.
    context.font = `bold ${STATUS_TEXT_SIZE_VP}vp sans-serif`;
    context.fillStyle = DemoTheme.primary;
    context.textAlign = 'center';
    context.textBaseline = 'bottom';
    if (width > STATUS_TEXT_HORIZONTAL_MARGIN_VP * 2) {
      context.fillText(guide, centerX, centerY - radius - STATUS_TEXT_GAP_VP,
        width - STATUS_TEXT_HORIZONTAL_MARGIN_VP * 2);
    }
    context.restore();
  }
}
