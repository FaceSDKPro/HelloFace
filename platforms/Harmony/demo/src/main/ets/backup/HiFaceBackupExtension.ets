import { BackupExtensionAbility } from '@kit.CoreFileKit';
/**
 * Demo system-backup extension with backup/restore disabled. Production hosts enabling backup must
 * exclude every hiface-runtime-v2 directory in their merged backup profile.
 *
 * 禁用备份/恢复的 Demo 系统备份扩展；生产宿主若启用备份，须在合并配置中排除每个 hiface-runtime-v2 目录。
 */
export default class HiFaceBackupExtension extends BackupExtensionAbility {}
