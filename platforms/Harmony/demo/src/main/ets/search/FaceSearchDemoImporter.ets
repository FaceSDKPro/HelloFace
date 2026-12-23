import { common } from '@kit.AbilityKit';
import { util } from '@kit.ArkTS';
import { http } from '@kit.NetworkKit';
import { hilog } from '@kit.PerformanceAnalysisKit';
import {
  FaceCaptureConfig,
  FaceCaptureOutput,
  FaceSearchDatabase,
  FaceSearchFeatureEntry,
  FaceFeatureFormat,
  HiFaceError,
  HiFaceErrorCode,
  HiFaceResult,
  HiFaceSdk,
  RgbaImage
} from 'hiface';
import { FacePhotoPicker } from '../comparison/FacePhotoPicker';
import { FacePhoto, FacePhotoStore } from '../verification/FacePhotoStore';

const FEATURE_ASSET: string = 'face_search/features_10000.json';
const IMAGE_ASSET: string = 'face_search/images_200.json';
const FEATURE_COUNT: number = 10000;
const IMAGE_COUNT: number = 200;
const FEATURE_BATCH_SIZE: number = 1000;
// Image extraction retains fewer pending features before committing each batch.
const IMAGE_BATCH_SIZE: number = 100;
// Bound outstanding downloads while consuming/extracting their results serially.
const IMAGE_PREFETCH_COUNT: number = 5;
// Yield after this many manifest rows so parsing does not monopolize the ArkUI thread.
const PARSE_YIELD_SIZE: number = 100;
const MAX_IMAGE_BYTES: number = 20 * 1024 * 1024;

/**
 * Manifest envelope fields checked before importing feature or image entries.
 *
 * 导入特征或图片条目前校验的清单外层字段。
 */
interface DemoManifestHeader {
  schemaVersion: number;
  entryCount: number;
  featureFormat?: string;
  featureSpaceId?: string;
  imageFormat?: string;
}

/**
 * One HF1 JSON import record including identity metadata and update time.
 *
 * 包含身份资料及更新时间的一条 HF1 JSON 导入记录。
 */
interface FeatureJsonEntry {
  faceId: string;
  feature: string;
  group: string;
  tag: string;
  extra?: string;
  updateTimeMillis: number;
}

/**
 * One image-import source URL with the metadata assigned after successful extraction.
 *
 * 一条图片导入来源 URL，以及成功提取后使用的资料。
 */
interface ImageJsonEntry {
  faceId: string;
  imageUrl: string;
  group: string;
  tag: string;
  extra?: string;
  updateTimeMillis: number;
}

/**
 * Download outcome associating encoded bytes with its manifest record and request token.
 *
 * 将编码字节与清单记录、请求标记关联的下载结果。
 */
interface DownloadedImage {
  token: number;
  entry: ImageJsonEntry;
  bytes?: ArrayBuffer;
}

interface PreparedImage {
  token: number;
  entry: ImageJsonEntry;
  rgba?: RgbaImage;
}

/**
 * Request token and download Promise retained until ordered importer consumption or cancellation.
 *
 * 保留到导入器有序消费或取消的请求标记及下载 Promise。
 */
interface PendingDownload {
  token: number;
  task: Promise<DownloadedImage>;
}

/**
 * Immutable processed/total/committed/failed counters for the current import UI update.
 *
 * 当前导入 UI 更新使用的不可变处理数、总数、已提交数和失败数。
 */
export class FaceSearchImportProgress {
  readonly processed: number;
  readonly total: number;
  readonly imported: number;
  readonly failed: number;

  constructor(processed: number, total: number, imported: number = 0, failed: number = 0) {
    this.processed = processed;
    this.total = total;
    this.imported = imported;
    this.failed = failed;
  }
}

/**
 * Final committed/failure counts and cooperative-stop flag; completed batches remain stored after
 * stopping.
 *
 * 最终已提交/失败计数及协作式停止标志，停止后已完成批次仍保留。
 */
export class FaceSearchImportSummary {
  readonly imported: number;
  readonly failed: number;
  readonly stopped: boolean;

  readonly blurry: number;
  readonly singlePhotoId: string;

  constructor(imported: number, failed: number, stopped: boolean = false, singlePhotoId: string = '',
    blurry: number = 0) {
    this.blurry = blurry;
    this.singlePhotoId = singlePhotoId;
    this.imported = imported;
    this.failed = failed;
    this.stopped = stopped;
  }
}

/**
 * Bulk importer for Demo rawfiles, not SDK HAR data. Parse feature objects incrementally and commit
 * 1,000 at a time rather than creating 10,000 ArkTS objects. Prefetch at most five images,
 * decode/extract in download-completion order, and save every 100. Retain one decoded image; bound
 * compressed data with the prefetch queue. Replace demonstration URLs with authorized test images and
 * use a CDN in business integration.
 *
 * demo 模块 rawfile 专用批量导入器，数据不属于 SDK HAR。特征 JSON 逐对象解析并按 1000 条提交，
 * 避免同时创建 10000 个 ArkTS 对象；
 * 图片最多并发预取 5 张，按下载完成顺序逐张解码和提取特征，每 100 条写库；
 * 内存中始终只保留一张解码图，预取队列限制了压缩图片的占用。
 * images_200.json 仅为演示清单，接入业务时替换为已获授权的人脸测试图片 URL，并使用 CDN 加速。
 */
export class FaceSearchDemoImporter {
  private readonly context: common.UIAbilityContext;
  private readonly sdk: HiFaceSdk;
  private readonly database: FaceSearchDatabase;
  private readonly active: () => boolean;
  private stopped: boolean = false;
  private stopRequested: boolean = false;
  private wakeStop: () => void = () => {};
  private readonly stopSignal: Promise<DownloadedImage | undefined>;
  private readonly requests: http.HttpRequest[] = [];

  constructor(context: common.UIAbilityContext, sdk: HiFaceSdk, database: FaceSearchDatabase,
    active: () => boolean) {
    this.context = context;
    this.sdk = sdk;
    this.database = database;
    this.active = active;
    this.stopSignal = new Promise<DownloadedImage | undefined>((resolve): void => {
      this.wakeStop = (): void => resolve(undefined);
    });
  }

  /**
   * Destroy HTTP requests on cancellation instead of waiting 20 seconds; already submitted database
   * batches cannot be cancelled.
   *
   * 页面取消时主动销毁 HTTP 请求，不等 20 秒超时；不能取消已提交的数据库批次。
   */
  cancel(): void {
    this.stopped = true;
    this.requestStop();
  }

  /**
   * Stop new input; after in-flight extraction finishes, save the final batch and return statistics.
   *
   * 停止新输入；在途提取结束后，导入循环仍可保存尾批并返回统计。
   */
  requestStop(): void {
    this.stopRequested = true;
    this.wakeStop();
    const requests: http.HttpRequest[] = this.requests.splice(0);
    requests.forEach((request: http.HttpRequest): void => request.destroy());
  }

  private isActive(): boolean { return !this.stopped && this.active(); }

  async importFeatures(progress: (value: FaceSearchImportProgress) => void):
    Promise<HiFaceResult<FaceSearchImportSummary>> {
    try {
      const reader: JsonEntryReader = await this.reader(FEATURE_ASSET, FEATURE_COUNT, 'HF1', true);
      let imported: number = 0;
      let batch: FaceSearchFeatureEntry[] = [];
      let processed: number = 0;
      let encoded: string | undefined = reader.next();
      while (encoded !== undefined) {
        if (!this.isActive()) return this.cancelled();
        if (this.stopRequested) break;
        const value: FeatureJsonEntry = JSON.parse(encoded) as FeatureJsonEntry;
        batch.push(new FaceSearchFeatureEntry(value.faceId, value.feature, value.updateTimeMillis,
          value.tag ?? '', value.group ?? '', FaceFeatureFormat.FEATURE_SPACE_ID, value.extra ?? undefined));
        processed += 1;
        if (batch.length === FEATURE_BATCH_SIZE) {
          const saved: HiFaceResult<boolean> = await this.database.saveFeatures(batch);
          if (saved.isFailure()) return this.failure(saved.requireError());
          await FacePhotoStore.removeMany(this.context, batch.map((entry: FaceSearchFeatureEntry): string => entry.faceId));
          imported += batch.length;
          batch = [];
          progress(new FaceSearchImportProgress(processed, FEATURE_COUNT, imported));
        }
        if ((imported + batch.length) % PARSE_YIELD_SIZE === 0) await this.yieldToUi();
        encoded = reader.next();
      }
      if (batch.length > 0) {
        if (!this.isActive()) return this.cancelled();
        const saved: HiFaceResult<boolean> = await this.database.saveFeatures(batch);
        if (saved.isFailure()) return this.failure(saved.requireError());
        await FacePhotoStore.removeMany(this.context, batch.map((entry: FaceSearchFeatureEntry): string => entry.faceId));
        imported += batch.length;
        progress(new FaceSearchImportProgress(processed, FEATURE_COUNT, imported));
      }
      if (!this.stopRequested && imported !== FEATURE_COUNT) return this.invalid('Feature JSON entry count is invalid');
      progress(new FaceSearchImportProgress(processed, FEATURE_COUNT, imported));
      return HiFaceResult.success(new FaceSearchImportSummary(imported, 0,
        this.stopRequested && processed < FEATURE_COUNT));
    } catch (error) {
      return this.invalid(`Invalid bundled feature JSON: ${error}`);
    }
  }

  // Resolve and save only one authorized URI at a time, including its portrait.
  private async savePhoto(uri: string, id: string): Promise<HiFaceResult<boolean>> {
    const image = await FacePhotoPicker.decodeUri(uri).catch((): undefined => undefined);
    if (image === undefined || this.stopRequested) return HiFaceResult.success(false);
    const result = await this.sdk.capture().captureImage(image);
    if (result.isFailure()) {
      const error = result.requireError();
      if (error.code === HiFaceErrorCode.IMAGE_NO_FACE || error.code === HiFaceErrorCode.IMAGE_FACE_TOO_SMALL) {
        return HiFaceResult.success(false);
      }
      return HiFaceResult.fromError<boolean>(error);
    }
    if (this.stopRequested) return HiFaceResult.success(false);
    const face = result.requireValue();
    if (face.feature === undefined) return HiFaceResult.failure<boolean>(HiFaceErrorCode.INTERNAL_ERROR, 'Missing feature');
    const write = await this.database.saveFeature(id, face.feature);
    if (write.isSuccess()) {
      const photo = face.alignedRgba === undefined ? undefined :
        new FacePhoto(face.alignedRgba, face.alignedSide, face.alignedSide);
      await FacePhotoStore.save(this.context, id, photo);
    }
    return write;
  }

  private async photoId(uri: string, folder: string): Promise<string> {
    const name = await FacePhotoPicker.displayName(this.context, uri).catch((): string => '');
    const dot = name.lastIndexOf('.');
    const stem = (dot > 0 ? name.substring(0, dot) : name).trim();
    const prefix = folder.trim();
    const id = prefix.length === 0 ? stem : prefix + '_' + stem;
    if (!stem || /[\/\\\0\r\n]/.test(id) || util.TextEncoder.create('utf-8').encodeInto(id).length > 1024) return '';
    return id;
  }

  async importPhotos(photos: string[], folder: string, progress: (value: FaceSearchImportProgress) => void):
    Promise<HiFaceResult<FaceSearchImportSummary>> {
    let saved = 0;
    let blurry = 0;
    let processed = 0;
    let singlePhotoId = '';
    for (const uri of photos) {
      if (this.stopRequested) break;
      const id = await this.photoId(uri, folder);
      if (this.stopRequested) break;
      if (id.length > 0) {
        const write = await this.savePhoto(uri, id);
        if (write.isFailure()) {
          if (write.requireError().code !== HiFaceErrorCode.IMAGE_FACE_TOO_BLURRY) return this.failure(write.requireError());
          blurry++;
        } else if (write.requireValue()) {
          saved++;
          if (photos.length === 1) singlePhotoId = id;
        } else if (this.stopRequested) break;
      }
      processed++;
      progress(new FaceSearchImportProgress(processed, photos.length, saved, processed - saved));
    }
    return HiFaceResult.success(new FaceSearchImportSummary(saved, processed - saved, processed < photos.length, singlePhotoId, blurry));
  }

  async importImages(progress: (value: FaceSearchImportProgress) => void):
    Promise<HiFaceResult<FaceSearchImportSummary>> {
    try {
      const reader: JsonEntryReader = await this.reader(IMAGE_ASSET, IMAGE_COUNT, 'url', false);
      let processed: number = 0;
      let imported: number = 0;
      let failed: number = 0;
      let blurry: number = 0;
      const config = FaceCaptureConfig.enrollment(FaceCaptureOutput.FEATURE_ONLY);
      let batch: FaceSearchFeatureEntry[] = [];
      const pending: PendingDownload[] = [];
      let nextToken: number = 0;
      let encoded: string | undefined = reader.next();
      const prefetch = (): void => {
        while (encoded !== undefined && pending.length < IMAGE_PREFETCH_COUNT && this.isActive() && !this.stopRequested) {
          const value: ImageJsonEntry = JSON.parse(encoded) as ImageJsonEntry;
          const token: number = nextToken++;
          pending.push({ token: token, task: this.downloadImage(value, token) });
          encoded = reader.next();
        }
      };
      // Decode at most one image ahead. Only the consumer changes the queue, runs capture and writes batches.
      //
      // 最多提前解码一张。只有消费循环可以修改队列、录入和写库。
      const prepareNext = async (): Promise<PreparedImage | undefined> => {
        if (pending.length === 0 || !this.isActive() || this.stopRequested) return undefined;
        const tasks: Promise<DownloadedImage>[] = pending.map(
          (value: PendingDownload): Promise<DownloadedImage> => value.task);
        const downloaded: DownloadedImage | undefined = await Promise.race([...tasks, this.stopSignal]);
        if (!this.isActive() || this.stopRequested || downloaded === undefined) return undefined;
        const image: PreparedImage = { token: downloaded.token, entry: downloaded.entry };
        if (downloaded.bytes !== undefined) {
          try {
            image.rgba = await FacePhotoPicker.decode(downloaded.bytes);
          } catch (_) {
            // Resolve failures too, even if a stop or database error discards this pending image.
          }
        }
        return image;
      };
      prefetch();
      let next = prepareNext();
      while (pending.length > 0) {
        const image = await next;
        if (!this.isActive()) return this.cancelled();
        if (this.stopRequested || image === undefined) break;
        const completedIndex: number = pending.findIndex(
          (value: PendingDownload): boolean => value.token === image.token);
        if (completedIndex < 0) throw new Error('Completed image download is not pending');
        pending.splice(completedIndex, 1);
        prefetch();
        next = prepareNext();
        if (image.rgba === undefined) {
          failed += 1;
          processed += 1;
          // Update after each image; report the final image only after its batch is saved to avoid duplicate
          // terminal progress.
          //
          // 每张结束立即更新；最后一张在尾批写库完成后报告，避免重复终值。
          if (processed < IMAGE_COUNT) progress(new FaceSearchImportProgress(processed, IMAGE_COUNT, imported, failed));
          continue;
        }
        try {
          const rgba: RgbaImage = image.rgba;
          const result = await this.sdk.capture().captureImage(rgba, config);
          if (!this.isActive()) return this.cancelled();
          const feature = result.isSuccess() ? result.requireValue().feature : undefined;
          if (feature !== undefined) {
            const value: ImageJsonEntry = image.entry;
            batch.push(new FaceSearchFeatureEntry(value.faceId, feature, value.updateTimeMillis,
              value.tag ?? '', value.group ?? '', FaceFeatureFormat.FEATURE_SPACE_ID, value.extra ?? undefined));
          } else {
            if (result.isFailure() && result.requireError().code === HiFaceErrorCode.IMAGE_FACE_TOO_BLURRY) blurry++;
            failed += 1;
          }
        } catch (_) {
          failed += 1;
        }
        processed += 1;
        if (!this.isActive()) return this.cancelled();
        if (this.stopRequested) break;
        if (batch.length >= IMAGE_BATCH_SIZE) {
          const saved: HiFaceResult<boolean> = await this.database.saveFeatures(batch);
          if (saved.isFailure()) return this.failure(saved.requireError());
          await FacePhotoStore.removeMany(this.context, batch.map((entry: FaceSearchFeatureEntry): string => entry.faceId));
          imported += batch.length;
          batch = [];
        }
        if (processed < IMAGE_COUNT) progress(new FaceSearchImportProgress(processed, IMAGE_COUNT, imported, failed));
      }
      if (batch.length > 0) {
        if (!this.isActive()) return this.cancelled();
        const saved: HiFaceResult<boolean> = await this.database.saveFeatures(batch);
        if (saved.isFailure()) return this.failure(saved.requireError());
        await FacePhotoStore.removeMany(this.context, batch.map((entry: FaceSearchFeatureEntry): string => entry.faceId));
        imported += batch.length;
      }
      if (!this.stopRequested && processed !== IMAGE_COUNT) return this.invalid('Image JSON entry count is invalid');
      progress(new FaceSearchImportProgress(processed, IMAGE_COUNT, imported, failed));
      return HiFaceResult.success(new FaceSearchImportSummary(imported, failed,
        this.stopRequested && processed < IMAGE_COUNT, '', blurry));
    } catch (error) {
      return this.invalid(`Invalid bundled image JSON: ${error}`);
    } finally {
      // Close outstanding prefetch requests even when the manifest is corrupt or a database write fails.
      //
      // 清单损坏或写库失败也必须关闭仍在预取的请求。
      this.cancel();
    }
  }

  private async reader(asset: string, expectedCount: number, format: string,
    feature: boolean): Promise<JsonEntryReader> {
    const bytes: Uint8Array = await this.context.resourceManager.getRawFileContent(asset);
    const text: string = util.TextDecoder.create('utf-8').decodeToString(bytes);
    const reader = new JsonEntryReader(text);
    const header: DemoManifestHeader = reader.header();
    const actualFormat: string | undefined = feature ? header.featureFormat : header.imageFormat;
    if (header.schemaVersion !== 1 || header.entryCount !== expectedCount || actualFormat !== format) {
      throw new Error('Unsupported bundled import manifest');
    }
    if (feature && header.featureSpaceId !== FaceFeatureFormat.FEATURE_SPACE_ID) {
      throw new Error('Incompatible featureSpaceId');
    }
    return reader;
  }

  private async download(url: string): Promise<ArrayBuffer> {
    if (!url.startsWith('https://')) throw new Error('Only HTTPS image URLs are supported');
    const request: http.HttpRequest = http.createHttp();
    this.requests.push(request);
    try {
      const response: http.HttpResponse = await request.request(url, {
        method: http.RequestMethod.GET,
        expectDataType: http.HttpDataType.ARRAY_BUFFER,
        connectTimeout: 10000,
        readTimeout: 20000,
        maxLimit: MAX_IMAGE_BYTES,
        usingCache: true
      });
      if (response.responseCode < 200 || response.responseCode >= 300 ||
        response.resultType !== http.HttpDataType.ARRAY_BUFFER) {
        throw new Error(`HTTP ${response.responseCode}`);
      }
      const result: ArrayBuffer = response.result as ArrayBuffer;
      if (result.byteLength === 0 || result.byteLength > MAX_IMAGE_BYTES) {
        throw new Error('Image response size is invalid');
      }
      return result;
    } finally {
      const index: number = this.requests.indexOf(request);
      if (index >= 0) {
        this.requests.splice(index, 1);
        request.destroy();
      }
    }
  }

  /**
   * Settle failed prefetch Promises normally so cancellation or early exit leaves no unhandled
   * rejection.
   *
   * 预取失败也正常结算 Promise，页面取消或提前结束时不会遗留未处理的 rejection。
   */
  private async downloadImage(entry: ImageJsonEntry, token: number): Promise<DownloadedImage> {
    try {
      return { token: token, entry: entry, bytes: await this.download(entry.imageUrl) };
    } catch (error) {
      if (!this.isActive() || this.stopRequested) return { token: token, entry: entry };
      hilog.warn(0xFF00, 'HiFaceImport', 'Image download failed: error=%{private}s', String(error));
      return { token: token, entry: entry };
    }
  }

  private failure(error: HiFaceError): HiFaceResult<FaceSearchImportSummary> {
    return HiFaceResult.failure<FaceSearchImportSummary>(error.code, error.message);
  }

  private invalid(message: string): HiFaceResult<FaceSearchImportSummary> {
    return HiFaceResult.failure<FaceSearchImportSummary>(HiFaceErrorCode.INVALID_ARGUMENT, message);
  }

  private cancelled(): HiFaceResult<FaceSearchImportSummary> {
    return HiFaceResult.failure<FaceSearchImportSummary>(HiFaceErrorCode.CLOSED, 'Import cancelled');
  }

  /**
   * Yield periodically to the ArkUI event loop while parsing large JSON to avoid freezing the screen on
   * 10,000 objects.
   *
   * 大 JSON 解析定期让出 ArkUI 事件循环，避免 1 万条对象连续解析造成页面假死。
   */
  private yieldToUi(): Promise<void> {
    return new Promise<void>((resolve: () => void): void => {
      setTimeout(resolve, 0);
    });
  }
}

/**
 * Lightweight reader retaining only the current object's text, suitable for large bundled JSON arrays.
 *
 * 只保留当前对象文本的轻量读取器，适合 bundled 大数组 JSON。
 */
class JsonEntryReader {
  private readonly source: string;
  private readonly headerValue: DemoManifestHeader;
  private cursor: number;

  constructor(source: string) {
    const marker: string = '"entries":[';
    const entriesAt: number = source.indexOf(marker);
    if (entriesAt < 1) throw new Error('Manifest has no entries array');
    this.source = source;
    this.headerValue = JSON.parse(`${source.substring(0, entriesAt)}"entries":[]}`) as DemoManifestHeader;
    this.cursor = entriesAt + marker.length;
  }

  header(): DemoManifestHeader {
    return this.headerValue;
  }

  next(): string | undefined {
    while (this.cursor < this.source.length &&
      (this.source[this.cursor] === ',' || this.isWhitespace(this.source[this.cursor]))) {
      this.cursor += 1;
    }
    if (this.cursor >= this.source.length || this.source[this.cursor] === ']') return undefined;
    if (this.source[this.cursor] !== '{') throw new Error('Entry must be an object');
    const start: number = this.cursor;
    let depth: number = 0;
    let quoted: boolean = false;
    let escaped: boolean = false;
    for (; this.cursor < this.source.length; this.cursor += 1) {
      const character: string = this.source[this.cursor];
      if (quoted) {
        if (escaped) escaped = false;
        else if (character === '\\') escaped = true;
        else if (character === '"') quoted = false;
      } else if (character === '"') {
        quoted = true;
      } else if (character === '{') {
        depth += 1;
      } else if (character === '}') {
        depth -= 1;
        if (depth === 0) {
          this.cursor += 1;
          return this.source.substring(start, this.cursor);
        }
      }
    }
    throw new Error('Unterminated entry object');
  }

  private isWhitespace(value: string): boolean {
    return value === ' ' || value === '\n' || value === '\r' || value === '\t';
  }
}
