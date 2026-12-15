import { util } from '@kit.ArkTS';
import { fileIo, fileUri } from '@kit.CoreFileKit';

/** Save the original MP4 in private storage. Publish the sandbox URI only after closing the file. */
export class FaceFlowVideoStore {
  static async save(filesDir: string, video?: ArrayBuffer): Promise<string | undefined> {
    if (video === undefined || video.byteLength === 0) return undefined;
    const folder: string = filesDir + '/face-videos';
    let partial: string = '';
    let file: fileIo.File | undefined = undefined;
    try {
      try {
        await fileIo.mkdir(folder, true);
      } catch (_) {
        if (!(await fileIo.stat(folder)).isDirectory()) return undefined;
      }
      const path: string = folder + '/HiFace-' + util.generateRandomUUID(false) + '.mp4';
      partial = path + '.part';
      file = await fileIo.open(partial, fileIo.OpenMode.CREATE | fileIo.OpenMode.WRITE_ONLY | fileIo.OpenMode.TRUNC);
      const bytes: number = await fileIo.write(file.fd, video);
      if (bytes !== video.byteLength) return undefined;
      await fileIo.fsync(file.fd);
      await fileIo.close(file);
      file = undefined;
      await fileIo.rename(partial, path);
      partial = '';
      await FaceFlowVideoStore.removeExpired(folder, path, Date.now());
      return fileUri.getUriFromPath(path);
    } catch (_) {
      return undefined;
    } finally {
      if (file !== undefined) { try { await fileIo.close(file); } catch (_) {} }
      if (partial.length > 0) { try { await fileIo.unlink(partial); } catch (_) {} }
    }
  }

  /** FileKit reports mtime in seconds. Limit cleanup to regular files created by this store. */
  private static async removeExpired(folder: string, saved: string, nowMillis: number): Promise<void> {
    const cutoff = Math.floor(nowMillis / 1000) - 31 * 24 * 60 * 60;
    const recording = /^HiFace-[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}\.mp4$/i;
    try {
      if (!(await fileIo.lstat(folder)).isDirectory()) return;
      const names = await fileIo.listFile(folder);
      for (const name of names) {
        const path = folder + '/' + name;
        if (path === saved || !recording.test(name)) continue;
        try {
          const info = await fileIo.lstat(path);
          if (info.isFile() && info.mtime > 0 && info.mtime < cutoff) await fileIo.unlink(path);
        } catch (_) {
          // A missing or busy file must not prevent cleanup of the remaining recordings.
        }
      }
    } catch (_) {
      // Directory access failures do not change the outcome of the completed write.
    }
  }
}
