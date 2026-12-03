import { common } from '@kit.AbilityKit';
import { fileIo } from '@kit.CoreFileKit';
import { image } from '@kit.ImageKit';
import { util } from '@kit.ArkTS';
import { PixelMapResource } from '../ui/PixelMapResource';

/**
 * Owned confirmation-crop pixel copy safe to retain across await after the page replaces/releases its
 * PixelMap.
 *
 * 确认裁剪的独立像素副本；页面替换/释放 PixelMap 后仍可跨 await 保留。
 */
export class FacePhoto {
  readonly rgba: ArrayBuffer;
  readonly width: number;
  readonly height: number;
  constructor(rgba: ArrayBuffer, width: number, height: number) {
    this.rgba = rgba; this.width = width; this.height = height;
  }
}

/**
 * Separate Demo-private namespaces for confirmed search/reference portraits; the Demo backup profile
 * disables backup of this data.
 *
 * 已确认搜索/参考头像的独立 Demo 私有命名空间，由 Demo 备份配置禁用此数据备份。
 */
export enum FacePhotoLibrary { SEARCH = 'search', REFERENCE = 'reference' }

/**
 * Serialized confirmed-portrait storage using owned pixel copies and temporary-file replacement.
 * Coordinate writes/deletes through one queue and leave native PixelMap ownership with the caller.
 *
 * 使用独立像素副本及临时文件替换的串行确认头像存储；写入/删除经同一队列协调，原生 PixelMap 仍由调用方持有。
 */
export class FacePhotoStore {
  // Shared queue protects each crop's temporary-file replacement from overlapping writes/deletes.
  private static operations: Promise<void> = Promise.resolve();

  /**
   * Synchronously snapshot a valid confirmation PixelMap before the page can replace/release it. Return
   * undefined on unusable input; the original native image remains caller-owned.
   *
   * 在页面可能替换/释放前同步复制有效确认 PixelMap，不可用输入返回 undefined，原生图像仍由调用方持有。
   */
  static capture(pixelMap: image.PixelMap | undefined): FacePhoto | undefined {
    if (pixelMap === undefined) return undefined;
    try {
      const size: image.Size = pixelMap.getImageInfoSync().size;
      if (size.width < 1 || size.height < 1 || size.width > 720 || size.height > 720) return undefined;
      const bytes: ArrayBuffer = new ArrayBuffer(pixelMap.getPixelBytesNumber());
      pixelMap.readPixelsToBufferSync(bytes);
      return new FacePhoto(bytes, size.width, size.height);
    } catch (_) { return undefined; }
  }

  private static async path(context: common.UIAbilityContext, id: string, library: FacePhotoLibrary, create: boolean): Promise<string> {
    if (id.length === 0 || id.includes('\u0000')) throw new Error('Invalid Face ID');
    let key: string = /^[0-9]+$/.test(id) ? id : '~';
    if (key === '~') {
      const bytes: Uint8Array = util.TextEncoder.create('utf-8').encodeInto(id);
      for (let index: number = 0; index < bytes.length; ++index) key += bytes[index].toString(16).padStart(2, '0');
    }
    let directory: string = context.filesDir + '/face-photos-v1/' + library;
    while (key.length > 120) { directory += '/' + key.slice(0, 120); key = key.slice(120); }
    if (create) {
      try { await fileIo.mkdir(directory, true); }
      catch (_) {
        const existing: fileIo.Stat = await fileIo.stat(directory);
        if (!existing.isDirectory()) throw new Error('Invalid photo directory');
      }
    }
    return directory + '/' + key + '.jpg';
  }

  private static enqueue<T>(operation: () => Promise<T>): Promise<T> {
    const result: Promise<T> = FacePhotoStore.operations.then(operation);
    FacePhotoStore.operations = result.then((): void => {}, (): void => {});
    return result;
  }

  /**
   * Serialize optional portrait replacement after feature persistence. This operation consumes and wipes
   * photo.rgba and temporary JPEG bytes; do not reuse that snapshot for another concurrent save.
   * Missing/failed images remove the previous portrait without undoing the feature.
   *
   * 特征持久化后串行替换可选头像；操作会消耗并清零 photo.rgba 及临时 JPEG，不能并发复用该快照；缺图/失败时删除旧头像，不撤销特征。
   */
  static save(context: common.UIAbilityContext, id: string, photo: FacePhoto | undefined,
    library: FacePhotoLibrary = FacePhotoLibrary.SEARCH): Promise<void> {
    if (photo === undefined) return FacePhotoStore.remove(context, id, library);
    return FacePhotoStore.enqueue<void>(async (): Promise<void> => {
      let path: string = '';
      let temporary: string = '';
      let pixels: image.PixelMap | undefined = undefined;
      let packer: image.ImagePacker | undefined = undefined;
      let file: fileIo.File | undefined = undefined;
      let jpeg: ArrayBuffer | undefined = undefined;
      try {
        path = await FacePhotoStore.path(context, id, library, true);
        pixels = await image.createPixelMap(photo.rgba, { size: { width: photo.width, height: photo.height },
          srcPixelFormat: image.PixelMapFormat.RGBA_8888, pixelFormat: image.PixelMapFormat.RGBA_8888, editable: false });
        packer = image.createImagePacker();
        jpeg = await packer.packToData(pixels, { format: 'image/jpeg', quality: 95 });
        // One serialized temporary file, replaced/removed within the same operation.
        temporary = path + '.tmp';
        file = await fileIo.open(temporary, fileIo.OpenMode.CREATE | fileIo.OpenMode.WRITE_ONLY | fileIo.OpenMode.TRUNC);
        let offset: number = 0;
        while (offset < jpeg.byteLength) {
          const written: number = await fileIo.write(file.fd, offset === 0 ? jpeg : jpeg.slice(offset));
          if (written <= 0) throw new Error('Photo write failed');
          offset += written;
        }
        await fileIo.fsync(file.fd);
        await fileIo.close(file); file = undefined;
        await fileIo.rename(temporary, path);
      } catch (_) {
        // The feature has committed: discard the previous photo on replacement failure.
        if (path.length > 0) { try { await fileIo.unlink(path); } catch (_) {} }
      } finally {
        if (file !== undefined) { try { await fileIo.close(file); } catch (_) {} }
        if (temporary.length > 0) { try { await fileIo.unlink(temporary); } catch (_) {} }
        if (packer !== undefined) { try { await packer.release(); } catch (_) {} }
        if (pixels !== undefined) { try { await pixels.release(); } catch (_) {} }
        if (jpeg !== undefined) new Uint8Array(jpeg).fill(0);
        new Uint8Array(photo.rgba).fill(0);
      }
    });
  }

  static remove(context: common.UIAbilityContext, id: string, library: FacePhotoLibrary = FacePhotoLibrary.SEARCH): Promise<void> {
    return FacePhotoStore.removeMany(context, [id], library);
  }

  static removeMany(context: common.UIAbilityContext, ids: string[], library: FacePhotoLibrary = FacePhotoLibrary.SEARCH): Promise<void> {
    return FacePhotoStore.enqueue<void>(async (): Promise<void> => {
      for (const id of ids) {
        try { await fileIo.unlink(await FacePhotoStore.path(context, id, library, false)); } catch (_) {}
      }
    });
  }

  /**
   * Load a bounded private thumbnail through the serialized photo queue. A successful PixelMap belongs
   * to the caller and must be released on replacement/exit.
   *
   * 经串行头像队列加载受限私有缩略图，成功返回的 PixelMap 由调用方持有，在替换/离页时释放。
   */
  static thumbnail(context: common.UIAbilityContext, id: string, library: FacePhotoLibrary = FacePhotoLibrary.SEARCH): Promise<image.PixelMap | undefined> {
    return FacePhotoStore.enqueue<image.PixelMap | undefined>(async (): Promise<image.PixelMap | undefined> => {
      let source: image.ImageSource | undefined = undefined;
      try {
        const path: string = await FacePhotoStore.path(context, id, library, false);
        const info: fileIo.Stat = await fileIo.stat(path);
        if (info.size > 1024 * 1024) return undefined;
        source = image.createImageSource(path);
        const size: image.Size = (await source.getImageInfo()).size;
        if (size.width < 1 || size.height < 1 || size.width > 720 || size.height > 720) return undefined;
        return await source.createPixelMap({ desiredSize: { width: 96, height: 96 } });
      } catch (_) { return undefined; }
      finally { if (source !== undefined) { try { await source.release(); } catch (_) {} } }
    });
  }
}

/**
 * Visible portrait component owning its loaded PixelMap. Generation checks reject old loads after
 * rebinding or exit and release their native images.
 *
 * 持有已加载 PixelMap 的可见头像组件；重绑或离页后通过代次拒绝旧加载并释放原生图像。
 */
@Component
export struct FacePhotoThumbnail {
  @Prop @Watch('reload') faceId: string = '';
  @Prop @Watch('reload') library: FacePhotoLibrary = FacePhotoLibrary.SEARCH;
  diameter: number = 42;
  circular: boolean = false;
  @State private photo: image.PixelMap | undefined = undefined;
  private generation: number = 0;
  private visible: boolean = false;

  aboutToAppear(): void { this.visible = true; this.reload(); }
  aboutToDisappear(): void {
    this.visible = false; ++this.generation;
    const previous: image.PixelMap | undefined = this.photo;
    this.photo = undefined;
    PixelMapResource.release(previous);
  }
  private async reload(): Promise<void> {
    if (!this.visible) return;
    const token: number = ++this.generation;
    const old: image.PixelMap | undefined = this.photo;
    this.photo = undefined;
    PixelMapResource.release(old);
    const context: common.UIAbilityContext = this.getUIContext().getHostContext() as common.UIAbilityContext;
    const loaded: image.PixelMap | undefined = await FacePhotoStore.thumbnail(context, this.faceId, this.library);
    if (!this.visible || token !== this.generation) { await PixelMapResource.release(loaded); return; }
    this.photo = loaded;
  }
  build() {
    Stack() {
      if (this.photo !== undefined) {
        Image(this.photo).width(this.diameter).height(this.diameter).objectFit(ImageFit.Cover)
      } else {
        Image($r('app.media.ic_home_enroll')).width(this.circular ? 28 : 22).height(this.circular ? 28 : 22)
          .fillColor(this.circular ? '#077A63' : '#FFFFFF')
      }
    }.width(this.diameter).height(this.diameter).backgroundColor(this.circular ? '#E6F2ED' : '#243247')
      .borderRadius(this.circular ? this.diameter / 2 : 9).clip(true)
  }
}
