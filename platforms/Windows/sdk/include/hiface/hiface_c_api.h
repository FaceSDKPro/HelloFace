#ifndef HIFACE_C_API_H
#define HIFACE_C_API_H

/*
 * HiFace 跨平台 C ABI。当前只保留完整的首发 V1 基线。
 *
 * 坐标与有效性契约：
 *   1. 所有人脸坐标是**左上角** x/y 加宽高，不是中心点，位于旋转后、未镜像的图像空间。
 *   2. pose_valid 门的是**平滑后**的头姿，不是单帧 PnP 解算的 valid。
 *   3. metrics_valid 与 mesh_valid 是两个独立标志：一张脸可以有完整可信的 mesh，
 *      同时 EAR/MAR 因几何退化而无效。不要用其中一个推断另一个。
 *
 * 本文件只描述**形状与调用**（结构体、函数、所有权）。共用的具名常量与枚举值在
 * hiface_contract_v1.h。
 * ABI 枚举类型固定为 int32_t，不使用实现决定宽度的 C enum。
 *
 * 带 struct_size 的结构体以 HIFACE_*_V1_MIN_SIZE 冻结 V1 前缀。调用方应把它设置为
 * sizeof(自身编译时的结构体)；被调方接受不小于冻结前缀的值并忽略未知尾部。以后只能在尾部
 * 追加字段，而且访问新增字段前必须先检查 struct_size，不能增删、重排或改写现有字段。
 *
 * 线程安全（ABI 决策 1）：同一个 session 上的所有函数调用都由实现内部串行化，
 * 可以从多个线程调用。唯一例外是 hiface_session_destroy_v1 —— 见其说明。
 */

#include <stddef.h>
#include <stdint.h>

/* 共用常量与枚举见 hiface_contract_v1.h；字段取值见对应结构说明。 */
#include "hiface/hiface_contract_v1.h"

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#  if defined(HIFACE_C_API_STATIC)
#    define HIFACE_API
#  elif defined(HIFACE_C_API_BUILD)
#    define HIFACE_API __declspec(dllexport)
#  else
#    define HIFACE_API __declspec(dllimport)
#  endif
#  define HIFACE_CALL __cdecl
#elif defined(__GNUC__)
#  define HIFACE_API __attribute__((visibility("default")))
#  define HIFACE_CALL
#else
#  define HIFACE_API
#  define HIFACE_CALL
#endif

#if defined(_MSC_VER) || defined(__clang__) || defined(__GNUC__)
#  pragma pack(push, 8)
#endif

/** 将调用返回值或授权快照中的 status 转成跨平台授权错误码。
 * 返回 0 表示没有对应的授权错误；调用是否成功仍以原始 HiFaceStatus 为准。
 */
HIFACE_API HiFaceAccessErrorCode HIFACE_CALL hiface_access_error_code_v1(HiFaceStatus status);

/* 界面适配器协议。仅在前台从工作线程领取，首次进入前台传 1，其余传 0。
 * 返回 0 表示无提示。票据低 16 位为 HIFACE_ACCESS_NOTICE_UPGRADE（升级短提示）、
 * HIFACE_ACCESS_NOTICE_COMMERCIAL_EXPIRED（正式授权已到期短提示）或三个授权错误码（Dialog）。
 * 展示前复核票据。Dialog 显示时回报 DIALOG_VISIBLE，关闭时回报 1。Toast 显示后回报 1。
 * 未能展示时立即回报 0。上述回报均在工作线程执行。票据仅在当前进程有效。 */
HIFACE_API uint64_t HIFACE_CALL hiface_access_notice_next_v1(int32_t foreground_entry);
HIFACE_API int32_t HIFACE_CALL hiface_access_notice_current_v1(uint64_t ticket);
HIFACE_API void HIFACE_CALL hiface_access_notice_finish_v1(uint64_t ticket, int32_t event);

/* 0.8.0 起冻结的平台 SDK 授权集成 ABI；普通客户应使用各平台托管 API。
 * 平台适配器由 SDK 实现，宿主应用不得注入身份或存储回调。回调同步、无异常、
 * 不可重入；配置后存活至进程结束。
 */
typedef struct HiFaceLicenseIdentityV1 {
    uint32_t struct_size;
    char platform[16];
    char application_id[128];
    char application_signer_sha256[65];
    char installation_id_sha256[65];
} HiFaceLicenseIdentityV1;
typedef HiFaceStatus (HIFACE_CALL *HiFaceLicenseIdentityCallbackV1)(void*, HiFaceLicenseIdentityV1*);
/* SDK 平台适配器专用：读取授权状态；宿主不得实现或替换此回调。 */
typedef HiFaceStatus (HIFACE_CALL *HiFaceLicenseReadStateCallbackV1)(void*, uint8_t*, size_t, size_t*);
/* SDK 平台适配器专用：保存授权状态；宿主不得实现或替换此回调。 */
typedef HiFaceStatus (HIFACE_CALL *HiFaceLicenseCommitStateCallbackV1)(
        void*, uint64_t expected_sequence, const uint8_t* state, size_t state_size,
        const char* envelope, size_t envelope_size);
/* SDK 平台适配器专用：读取授权；宿主不得实现或替换此回调。 */
typedef HiFaceStatus (HIFACE_CALL *HiFaceLicenseReadEnvelopeCallbackV1)(void*, char*, size_t, size_t*);
typedef struct HiFaceLicenseDeviceProfileV1 {
    uint32_t struct_size;
    uint32_t sdk_int;
    char manufacturer[128], brand[128], model[128], board[128];
    char device[128], product[128], os_release[128];
} HiFaceLicenseDeviceProfileV1;
typedef HiFaceStatus (HIFACE_CALL *HiFaceLicenseDeviceProfileCallbackV1)(void*, HiFaceLicenseDeviceProfileV1*);
typedef struct HiFaceLicensePlatformV1 {
    uint32_t struct_size, reserved0;
    void* user_data;
    HiFaceLicenseIdentityCallbackV1 get_identity;
    HiFaceLicenseReadStateCallbackV1 read_state;
    HiFaceLicenseCommitStateCallbackV1 commit_state;
    HiFaceLicenseReadEnvelopeCallbackV1 read_envelope;
    HiFaceLicenseDeviceProfileCallbackV1 get_device_profile;
} HiFaceLicensePlatformV1;
typedef struct HiFaceLicenseInfoV1 {
    uint32_t struct_size;
    HiFaceStatus status;
    uint64_t generation, revision;
    /* expires_at 保留证书签名截止点。当前功能可用性由 status 和 feature_mask 表示。 */
    int64_t effective_time, expires_at;
    uint64_t feature_mask;
    uint32_t maximum_gallery_entries;
    /* 0 无状态、1 本机试用、2 正式签名；不增加授权错误种类。 */
    uint32_t mode;
    int64_t not_before;
} HiFaceLicenseInfoV1;
#define HIFACE_LICENSE_IDENTITY_V1_MIN_SIZE 280u
#define HIFACE_LICENSE_INFO_V1_MIN_SIZE 64u
#if UINTPTR_MAX == UINT64_MAX
#  define HIFACE_LICENSE_PLATFORM_V1_MIN_SIZE 56u
#elif UINTPTR_MAX == UINT32_MAX
#  define HIFACE_LICENSE_PLATFORM_V1_MIN_SIZE 32u
#endif
HIFACE_API HiFaceStatus HIFACE_CALL hiface_license_configure_v1(const HiFaceLicensePlatformV1*);
HIFACE_API HiFaceStatus HIFACE_CALL hiface_license_import_v1(const char* envelope, size_t size);
HIFACE_API HiFaceStatus HIFACE_CALL hiface_license_get_status_v1(HiFaceLicenseInfoV1*);
/* 仅在已锁存异常时输出公开恢复参考；不是可授予权限的输入，≤4096 UTF-8 字节。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_license_recovery_request_v1(char* output, size_t capacity, size_t* size);

typedef struct HiFaceSessionOpaque* HiFaceSessionHandle;

/* 人脸库独立于推理 session：打开、CRUD、搜索均不加载或初始化任何模型。 */
typedef struct HiFaceSearchDatabaseOpaque* HiFaceSearchDatabaseHandle;
typedef struct HiFaceSearchResultsOpaque* HiFaceSearchResultsHandle;

/** 读取结果中的元数据和解码向量；写入使用 HiFaceSearchFeatureEntryV1。 */
typedef struct HiFaceSearchEntryV1 {
    uint32_t struct_size;
    /** 非空 UTF-8，最多 HIFACE_SEARCH_MAX_TEXT_BYTES 字节。 */
    const char* face_id;
    /** NULL 与空串统一保存空串，表示未设置标签/分组。 */
    const char* tag;
    const char* group;
    const float* embedding;
    uint32_t embedding_count;
    /** Unix epoch 毫秒；写入为 0 时由 core 填当前时间，负数非法。 */
    int64_t update_time_ms;
    /** 完整读取/搜索返回已保存的特征文本；轻量 list/list_recent 为 NULL/0。 */
    const char* feature_text;
    uint32_t feature_text_length;
    const char* feature_space_id;
} HiFaceSearchEntryV1;

/** 特征文本须按 SDK 返回值原样保存。 */
typedef struct HiFaceSearchFeatureEntryV1 {
    uint32_t struct_size;
    /** 非空 UTF-8，最多 HIFACE_SEARCH_MAX_TEXT_BYTES 字节。 */
    const char* face_id;
    /** NULL 与空串统一保存空串；非空时遵循搜索文本字节上限。 */
    const char* tag;
    const char* group;
    /** 精确 HIFACE_FEATURE_TEXT_LENGTH 字符；文本与成员仅借用到写入返回。 */
    const char* feature_text;
    uint32_t feature_text_length;
    /** Unix epoch 毫秒；0 由 Core 填当前时间，负数拒绝。 */
    int64_t update_time_ms;
    /** 必须是 HIFACE_FEATURE_SPACE_ID；不可混用不兼容模型的特征。 */
    const char* feature_space_id;
} HiFaceSearchFeatureEntryV1;

#if UINTPTR_MAX == UINT64_MAX
#  define HIFACE_SEARCH_ENTRY_V1_MIN_SIZE 80u
#  define HIFACE_SEARCH_FEATURE_ENTRY_V1_MIN_SIZE 64u
#elif UINTPTR_MAX == UINT32_MAX
#  define HIFACE_SEARCH_ENTRY_V1_MIN_SIZE 48u
#  define HIFACE_SEARCH_FEATURE_ENTRY_V1_MIN_SIZE 40u
#endif

/**
 * 打开/新建 SDK 人脸库；path 是非空 UTF-8 文件路径。
 * 当前单库上限见 HiFaceLicenseInfoV1.maximum_gallery_entries。
 * 已超出默认上限的库仍可搜索和更新已有 ID。显式指定的配额同时限制搜索和特征写入。
 * 使用当前 HiFace 特征空间，其他模型的同维度特征不能混用。
 * 父目录由宿主创建，建议应用私有目录；照片、特征的保护与删除由应用负责。
 * 同一 handle 的操作内部串行化；与推理 session 无共享锁。所有操作同步，应在工作线程调用。
 * 失败时 *out_database 为 NULL；已有非本 SDK 库或较新版本拒绝打开，不覆盖或自动迁移。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_open_v1(
        const char* path, HiFaceSearchDatabaseHandle* out_database);
/** 关闭并擦除内存特征缓存。NULL 安全；销毁前宿主必须停止对此 handle 的并发调用。 */
HIFACE_API void HIFACE_CALL hiface_search_close_v1(HiFaceSearchDatabaseHandle database);
/**
 * 按 faceID 新增或覆盖记录，保留已有 extra。同批重复 ID 以输入顺序的最后一条为准，不比较更新时间。
 * 校验所有输入，包括被后续记录覆盖的项。任一校验或写入失败时整批回滚。
 * 净增后超过适用的默认上限或 HIFACE_SEARCH_MAX_ENTRIES 时返回 HIFACE_STATUS_GALLERY_FULL。
 * 显式配额取代默认上限，在 SDK 绝对上限以内超出显式配额时返回 HIFACE_STATUS_RESOURCE_EXHAUSTED。
 * entries 是结构体指针数组，输入及成员仅借用到返回，count 为 1..HIFACE_SEARCH_MAX_BATCH_ENTRIES。
 * NULL tag/group 写为空串；大库分批导入、各批独立提交，全部完成后按实际 group/tag 范围 warm_up 一次。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_upsert_v1(
        HiFaceSearchDatabaseHandle database, const HiFaceSearchFeatureEntryV1* const* entries,
        uint32_t count);
/** 按 entries 顺序传入 count 个可选 extra（UTF-8，最长 1024 字节）。数组或元素为 NULL 时，
 * 新记录存空串，覆盖已有记录时保留原值。显式空串清空。文本仅借用到调用返回。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_upsert_with_extra_v1(
        HiFaceSearchDatabaseHandle database, const HiFaceSearchFeatureEntryV1* const* entries,
        uint32_t count, const char* const* extras);
/** 找不到返回 NOT_FOUND；失败时 *out_results 为 NULL。成功结果持有一条独立记录。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_get_v1(
        HiFaceSearchDatabaseHandle database, const char* face_id, HiFaceSearchResultsHandle* out_results);
/** 仅查主键，不读取或解码特征；不存在仍成功并返回 0。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_contains_v1(
        HiFaceSearchDatabaseHandle database, const char* face_id, uint32_t* out_exists);
/** 原子更新元数据；NULL 保留原字段、空串清空；至少提供 group/tag 之一。0 时间取当前时间。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_update_metadata_v1(
        HiFaceSearchDatabaseHandle database, const char* face_id, const char* group,
        const char* tag, int64_t update_time_ms);
/** 原子更新 group、tag、extra，至少一个非 NULL。NULL 保留原值，空串清空。特征不变。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_update_metadata_with_extra_v1(
        HiFaceSearchDatabaseHandle database, const char* face_id, const char* group,
        const char* tag, const char* extra, int64_t update_time_ms);
/** 删除不存在的 ID 也是成功，*out_deleted 为 0；已有记录删除后为 1。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_delete_v1(
        HiFaceSearchDatabaseHandle database, const char* face_id, uint64_t* out_deleted);
/** 原子删除 1..HIFACE_SEARCH_MAX_BATCH_ENTRIES 个非空 ID。重复和不存在的 ID 不多计，失败时回滚且输出 0。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_delete_features_v1(
        HiFaceSearchDatabaseHandle database, const char* const* face_ids, uint32_t count, uint64_t* out_deleted);
/** 原子删除分组名精确匹配的所有记录。拒绝 NULL 和空串，成功返回实际删除条数，失败时输出 0。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_delete_by_group_v1(
        HiFaceSearchDatabaseHandle database, const char* group, uint64_t* out_deleted);
/** 原子清空当前人脸库的全部记录，保留库结构和连接。成功返回实际删除条数，失败时输出 0。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_clear_all_v1(
        HiFaceSearchDatabaseHandle database, uint64_t* out_deleted);
/** 过滤参数 NULL 或空串均表示不限；非空字符串精确匹配，两个条件为 AND。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_count_v1(
        HiFaceSearchDatabaseHandle database, const char* group, const char* tag, uint64_t* out_count);
/** 仅返回元数据，按 faceID 的 UTF-8 二进制顺序分页，limit 为 1..HIFACE_SEARCH_MAX_PAGE_SIZE。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_list_v1(
        HiFaceSearchDatabaseHandle database, const char* group, const char* tag,
        uint32_t offset, uint32_t limit, HiFaceSearchResultsHandle* out_results);
/** 按 updateTime 从新到旧分页，同时间按 faceID 二进制升序稳定排列；过滤与 limit 规则同 list。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_list_recent_v1(
        HiFaceSearchDatabaseHandle database, const char* group, const char* tag,
        uint32_t offset, uint32_t limit, HiFaceSearchResultsHandle* out_results);
/** 按 ID 分页读取已保存的特征文本，供批量导出/同步；过滤、limit 规则同 list。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_list_features_v1(
        HiFaceSearchDatabaseHandle database, const char* group, const char* tag,
        uint32_t offset, uint32_t limit, HiFaceSearchResultsHandle* out_results);
/**
 * 仅加载指定 group/tag 范围，过滤语义同 count；每个句柄只缓存一个范围，切换时释放旧容量并重读。
 * 同范围内本连接的小批变更按行刷新，其他连接提交后自动核对当前范围。仅校验所选范围的特征。
 * 所选范围超过 HIFACE_SEARCH_MAX_ENTRIES 条时，预热只逐行校验，查询逐行比对且不截断。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_warm_up_v1(
        HiFaceSearchDatabaseHandle database, const char* group, const char* tag);
/**
 * 擦除并释放本句柄的特征缓存，尝试归还可释放的页缓存；保留连接和磁盘数据。
 * 适合内存压力/后台切换，由宿主在工作线程主动调用；下次 warm_up/search 自动重建缓存。
 * 已返回的结果仍独立有效；不关闭或重新初始化任何推理模型。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_release_memory_v1(HiFaceSearchDatabaseHandle database);
/**
 * 精确 1:N 搜索，分数与 hiface_feature_compare_v1 一致，threshold 为有限 [0,1]。
 * 返回 score >= threshold 的前 top_k 条（1..HIFACE_SEARCH_MAX_TOP_K）；无匹配为成功空结果。
 * 分数降序，同分按 faceID UTF-8 二进制升序；group/tag 过滤语义同 count。
 * 缓存只属于数据库，不加载模型、不改变相机待机节流。首次、切换 group/tag 或写后刷新可能有磁盘 I/O。
 * 查询自动准备与过滤条件一致的缓存；仅校验该范围内的特征，无筛选时校验全库。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_query_v1(
        HiFaceSearchDatabaseHandle database, const float* embedding, uint32_t embedding_count,
        const char* group, const char* tag, uint32_t top_k, float threshold,
        HiFaceSearchResultsHandle* out_results);
/** 不可变结果独立于 database 生命周期。NULL 或授权失败返回 0，需区分空结果时直接用 get。 */
HIFACE_API uint32_t HIFACE_CALL hiface_search_results_count_v1(HiFaceSearchResultsHandle results);
/**
 * out_entry.struct_size 必须有效。返回的字符串/特征指针借用到 results_destroy，宿主不得写入。
 * 从 index=0 顺序读取。恰好读到末尾（含空结果）返回 NOT_FOUND，越过末尾返回 INVALID_ARGUMENT。
 * 受限结果每次读取均先复核授权。授权失败返回原始状态，调用方须丢弃本次已读的部分结果。
 * get/list 的 score 为 0，只有 query 的 score 有相似度含义。失败清零有效的输出字段。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_results_get_v1(
        HiFaceSearchResultsHandle results, uint32_t index, HiFaceSearchEntryV1* out_entry, float* out_score);
/** 同时读取可选的 extra。成功时借用到结果释放，无值为空串，失败时置 NULL。可传 NULL 忽略。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_results_get_with_extra_v1(
        HiFaceSearchResultsHandle results, uint32_t index, HiFaceSearchEntryV1* out_entry,
        float* out_score, const char** out_extra);
/** 释放结果并擦除特征；NULL 安全，销毁前须停止对此 results 的访问。 */
HIFACE_API void HIFACE_CALL hiface_search_results_destroy_v1(HiFaceSearchResultsHandle results);

typedef struct HiFacePlaneV1 {
    const uint8_t* data;
    size_t data_size;
    int32_t row_stride;
    /* y 平面必须为 1；u/v 平面必须使用相同的 pixel_stride。 */
    int32_t pixel_stride;
} HiFacePlaneV1;

/** 输入平面由调用方持有，送帧和按需取图期间均须保持有效且内容不变。 */
typedef struct HiFaceYuv420FrameV1 {
    uint32_t struct_size;
    HiFacePlaneV1 y;
    HiFacePlaneV1 u;
    HiFacePlaneV1 v;
    /*
     * 必须是正偶数，且长边不超过 HIFACE_MAX_CAMERA_FRAME_LONG_SIDE、
     * 短边不超过 HIFACE_MAX_CAMERA_FRAME_SHORT_SIDE（横竖屏统一限制到 1080p）。
     */
    int32_t width;
    int32_t height;
    /* 只允许 0、90、180、270。 */
    int32_t rotation_degrees;
    /**
     * YUV 数值范围与颜色矩阵。两者都是必填协议，不允许由 core 按平台、尺寸或相机来源猜测。
     * 检测、468 点裁剪和最终 RGBA 抓拍使用同一份颜色定义。
     */
    HiFaceYuvRangeV1 range;
    HiFaceYuvMatrixV1 matrix;
} HiFaceYuv420FrameV1;

/**
 * 在调用线程同步转换当前输入帧，保留原分辨率，按 rotation_degrees 顺时针旋转且不镜像。
 * 无需创建会话。输出为调用方独占的紧排 RGBA8888，容量至少 width * height * 4 字节。
 * out_width 和 out_height 必填。传 NULL、0 查询尺寸或容量不足时返回 RESOURCE_EXHAUSTED
 * 并回填旋转后宽高。其他错误将宽高置零。仅成功时可读取输出像素。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_yuv420_to_rgba_v1(
        const HiFaceYuv420FrameV1* frame, uint8_t* out_rgba, size_t capacity,
        uint32_t* out_width, uint32_t* out_height);

/** 回调期间借用 JPEG。如需保留须在回调内复制。返回非零表示成功，禁止跨 C 边界抛异常。 */
typedef int32_t (HIFACE_CALL *HiFaceFrameJpegSinkV1)(
        const uint8_t* jpeg, size_t size, uint32_t width, uint32_t height, void* context);

/**
 * 同步编码当前输入帧，方向和尺寸同 hiface_yuv420_to_rgba_v1。quality 为 1..100。
 * 仅编码成功时在调用线程回调一次。回调返回零时返回 RESOURCE_EXHAUSTED。不写文件或缓存图片。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_yuv420_to_jpeg_v1(
        const HiFaceYuv420FrameV1* frame, int32_t quality, HiFaceFrameJpegSinkV1 sink, void* context);

#if UINTPTR_MAX == UINT64_MAX
#  define HIFACE_YUV420_FRAME_V1_MIN_SIZE 100u
#elif UINTPTR_MAX == UINT32_MAX
#  define HIFACE_YUV420_FRAME_V1_MIN_SIZE 72u
#else
#  error "HiFace C ABI supports only 32-bit and 64-bit pointer models"
#endif

typedef struct HiFacePointV1 {
    float x;
    float y;
} HiFacePointV1;

HIFACE_API uint32_t HIFACE_CALL hiface_get_api_version_v1(void);

/**
 * 进程级 NCNN 运行时配置。必须在首次创建 session 前调用；同一配置可重复调用。
 * 首个 session 创建后再请求不同配置返回 INVALID_STATE，避免把进程级 SimpleOMP 状态
 * 伪装成互相独立的 session 参数。
 */
typedef struct HiFaceRuntimeConfigV1 {
    uint32_t struct_size;
    uint32_t api_version;
    /* 当前接受 0（按物理大核数自动选择）、2、4。 */
    int32_t cpu_threads;
    /* 必须为 0。 */
    uint32_t reserved0;
} HiFaceRuntimeConfigV1;

#define HIFACE_RUNTIME_CONFIG_V1_MIN_SIZE 16u

HIFACE_API HiFaceStatus HIFACE_CALL hiface_runtime_configure_v1(
        const HiFaceRuntimeConfigV1* config);

/**
 * 销毁 Session。调用前必须停止新任务，并保证没有任何线程正在或即将使用该 handle；本函数
 * 不是运行中推理的取消接口。平台 Wrapper 应先关闭回调/任务准入，再把 destroy 排到其串行
 * Native worker 的队尾。返回后 handle 立即失效。
 *
 * session mutex 只串行化存活句柄上的调用，销毁与在途调用的互斥由平台绑定保证。
 */
HIFACE_API void HIFACE_CALL hiface_session_destroy_v1(HiFaceSessionHandle session);

/**
 * V1 session 配置。
 *
 * enable_feature / enable_landmark 决定这个 session 可加载哪些能力：关闭的能力不分配
 * 后端对象，也不接受对应模型。基础就绪只要求 check；landmarks、feature 和
 * silent_s/silent_m 可在业务需要时延迟推入（见 hiface_session_load_model_bundle_v1）。
 * infrared 为独立按需能力，不受 enable_feature / enable_landmark 限制。
 *
 * CPU 线程上限属于进程级运行时配置，见 hiface_runtime_configure_v1；这里不再重复表达。
 */
typedef struct HiFaceConfigV1 {
    /* 调用方必须设置为 sizeof(HiFaceConfigV1)。 */
    uint32_t struct_size;
    /* 必须 >= HIFACE_C_API_VERSION_V1。 */
    uint32_t api_version;
    /**
     * GPU 决策由平台层做出后传入（ABI 决策 4）；公共 core 不判断具体平台和驱动是否适合启用。
     * 请求 GPU 时若运行时不可用或单个模型的 GPU 加载失败，该模型回落 CPU，最终后端通过
     * HiFaceModelLoadReportV1 回报。
     */
    HiFaceComputeMode compute_mode;
    /**
     * 非 0 表示需要特征后端，用于提取特征、身份验证和搜索。
     * 仅采集图像、预览对齐与独立活体可设为 0。
     */
    uint32_t enable_feature;
    /* 非 0 表示需要 468 点、EAR/MAR 与头姿。 */
    uint32_t enable_landmark;
    /* 0.05..0.45，推荐 0.18。enable_landmark 为 0 时忽略。 */
    float eye_closed_ear_threshold;
    /* 0.05..0.80，推荐 0.22。enable_landmark 为 0 时忽略。 */
    float mouth_open_mar_threshold;
} HiFaceConfigV1;

#define HIFACE_CONFIG_V1_MIN_SIZE 28u

/**
 * 单次检测请求。它只描述调用方希望收到的检测结果，不限制同帧业务流程的内部分析。
 * 活跃流程会自动要求详细关键点；拒绝多人时也会至少检测两张脸，但超出 max_faces 的内部
 * 结果不会写入公开帧结果。
 */
typedef struct HiFaceDetectionRequestV1 {
    uint32_t struct_size;
    uint32_t api_version;
    /* 取值 1..HIFACE_MAX_FACES；只限制本次调用写入 out_result 的人脸数。 */
    uint32_t max_faces;
    /* 只能为 0 或 1。非 0 时返回 468 点与头姿；检测模型固定五点始终返回。 */
    uint32_t detailed_landmarks;
} HiFaceDetectionRequestV1;

#define HIFACE_DETECTION_REQUEST_V1_MIN_SIZE 16u

/**
 * 完整逐模型加载报告。状态值是稳定的 HiFaceModelLoadStateV1，不暴露 NCNN 或解密器原始返回码；
 * 未请求/未启用与加载成功是两个不同状态。
 */
typedef struct HiFaceModelLoadReportV1 {
    uint32_t struct_size;
    HiFaceModelLoadStateV1 detector;
    HiFaceModelLoadStateV1 feature;
    HiFaceModelLoadStateV1 landmarks;
    HiFaceModelLoadStateV1 silent_liveness_s;
    HiFaceModelLoadStateV1 silent_liveness_m;
    /* 非 0 表示请求了 GPU，但至少一个模型实际回落到 CPU 执行。 */
    uint32_t gpu_fell_back;
    /* 逐模型报告最终实际执行后端。 */
    HiFaceModelBackendV1 detector_backend;
    HiFaceModelBackendV1 feature_backend;
    HiFaceModelBackendV1 landmarks_backend;
    HiFaceModelBackendV1 silent_liveness_s_backend;
    HiFaceModelBackendV1 silent_liveness_m_backend;
    /* Optional tail: only written when struct_size includes these fields. */
    HiFaceModelLoadStateV1 infrared_liveness;
    HiFaceModelBackendV1 infrared_liveness_backend;
} HiFaceModelLoadReportV1;

#define HIFACE_MODEL_LOAD_REPORT_V1_MIN_SIZE 48u

/**
 * IR-only FLIR request. GRAY8 intensity samples, one byte per pixel, upright and
 * unmirrored; 1..4096 per dimension. row_stride >= width; gray_size must include
 * the last row's visible pixels. No RGB/Depth input is used. Caller supplies a
 * detected face in this same IR image (x/y + width/height, at least 10x10).
 * real_threshold must be finite, in [0,1], calibrated on the target IR device.
 * The SDK does not acquire IR cameras, detect a face, or run action challenges
 * through this entry point. Buffers are borrowed only until the call returns.
 */
typedef struct HiFaceInfraredLivenessRequestV1 {
    uint32_t struct_size;
    const uint8_t* gray;
    size_t gray_size;
    int32_t width;
    int32_t height;
    int32_t row_stride;
    float face_x;
    float face_y;
    float face_width;
    float face_height;
    float real_threshold;
} HiFaceInfraredLivenessRequestV1;

#define HIFACE_INFRARED_LIVENESS_REQUEST_V1_MIN_SIZE \
    (offsetof(HiFaceInfraredLivenessRequestV1, real_threshold) + sizeof(float))

typedef struct HiFaceInfraredLivenessResultV1 {
    uint32_t struct_size;
    float real_score;  /* softmax class 1; higher is more likely live */
    float spoof_score; /* 1-real_score; ModelScope exposes this direction */
    uint32_t passed;   /* real_score >= request.real_threshold; valid only on OK */
} HiFaceInfraredLivenessResultV1;

#define HIFACE_INFRARED_LIVENESS_RESULT_V1_MIN_SIZE 16u

/**
 * Synchronous IR-only inference, serialized with other calls on this session.
 * Load HIFACE_MODEL_INFRARED_LIVENESS first; no check/feature/landmarks models or
 * prepare_loaded_models call is required. A low score is OK with passed=0;
 * validation, unloaded model and inference failures return a non-OK status.
 * Failure clears the known result fields. Call from a worker thread.
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_evaluate_infrared_liveness_v1(
        HiFaceSessionHandle session, const HiFaceInfraredLivenessRequestV1* request,
        HiFaceInfraredLivenessResultV1* out_result);

/** Face Mesh 顶点，位于旋转后、未镜像的图像像素空间；z 是模型相对深度。 */
typedef struct HiFaceMeshPointV1 {
    float x;
    float y;
    float z;
} HiFaceMeshPointV1;

/** 一张脸的完整结果。三个有效性标志互相独立，见头部契约第 3 条。 */
typedef struct HiFaceFaceV1 {
    /* 左上角与宽高，旋转后、未镜像的图像像素空间。 */
    float x;
    float y;
    float width;
    float height;
    float confidence;
    /* 检测模型的固定 5 点：左眼、右眼、鼻尖、左嘴角、右嘴角。 */
    HiFacePointV1 landmarks[HIFACE_MAX_LANDMARKS];

    /* 平滑后的头姿是否可用；为 0 时 pitch/yaw/roll 无意义。 */
    uint32_t pose_valid;
    float pitch;
    float yaw;
    float roll;

    /* EAR/MAR 与闭眼/张嘴判定是否可用。 */
    uint32_t metrics_valid;
    float presence_score;
    float left_ear;
    float right_ear;
    float mar;
    uint32_t left_eye_closed;
    uint32_t right_eye_closed;
    uint32_t mouth_open;

    /* 468 点是否可用。可以为 1 而 metrics_valid 为 0。 */
    uint32_t mesh_valid;
    /**
     * 借用 session 内部缓冲（ABI 决策 2）：避免每帧把 468*3 个 float 再拷一遍。
     * 仅在下一次针对同一 session 的调用之前有效，session 销毁后立即失效。
     * 需要留存必须自行复制。mesh_valid 为 0 时为 NULL。
     */
    const HiFaceMeshPointV1* mesh;
    uint32_t mesh_count;
} HiFaceFaceV1;

/** 帧结果。faces 由调用方预分配（ABI 决策 2），mesh 除外。 */
typedef struct HiFaceFrameResultV1 {
    uint32_t struct_size;
    HiFaceFaceV1* faces;
    uint32_t capacity;
    uint32_t count;
    /** 人脸框和关键点所在的整帧坐标系宽度（像素），已旋转、未镜像。 */
    int32_t image_width;
    /** 人脸框和关键点所在的整帧坐标系高度（像素），已旋转、未镜像。 */
    int32_t image_height;
    /**
     * 本帧序号，每次成功处理递增，从 1 开始；失败时为 0。
     * 只用于识别帧次序；流程内抓拍由 core 在同一次相机帧调用中完成。
     */
    uint64_t frame_id;
} HiFaceFrameResultV1;

#if UINTPTR_MAX == UINT64_MAX
#  define HIFACE_FRAME_RESULT_V1_MIN_SIZE 40u
#else
#  define HIFACE_FRAME_RESULT_V1_MIN_SIZE 32u
#endif

/**
 * 创建 session。失败时 *out_session 被置为 NULL，不存在半初始化对象。
 * 创建后必须按需加载模型并调用 hiface_session_prepare_loaded_models_v1 才能送帧。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_create_v1(
        const HiFaceConfigV1* config,
        HiFaceSessionHandle* out_session);

/**
 * 推入一份 BPHFM1 密文模型包。每个 .bphfm 文件固定包含 param、bin 两份 HFM2 认证密文；
 * model_id 是固定宽度枚举，具体文件名归平台所有
 * （Android 的 assets 命名、iOS 的 bundle 资源名、鸿蒙的 rawfile 名都不进 ABI）。
 *
 * 一次一个（ABI 决策 3）：调用方只需在本次调用期间保持字节有效，因此可以复用同一块
 * 缓冲逐个推入，任一时刻只在内存里持有一份模型密文。调用顺序不限。
 * 对未启用能力的 model_id 返回 INVALID_STATE。基础模型就绪后仍可按需推入尚未加载的
 * landmarks / feature / silent-liveness 模型；已加载 model_id 的重复推入是幂等成功，不替换权重，
 * 也不清除相机的无人脸待机计时。
 * out_report 可为 NULL；非 NULL 时按模型回填稳定状态，跨多次调用累积。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_load_model_bundle_v1(
        HiFaceSessionHandle session,
        HiFaceModelIdV1 model_id,
        const uint8_t* encrypted_bundle_data,
        size_t encrypted_bundle_size,
        HiFaceModelLoadReportV1* out_report);

/**
 * 准备当前已加载模型：首次调用会校验检测器是否齐备，
 * 成功后 session 可送帧；随后可继续按能力加载关键点、特征与静默活体模型。
 * 本函数不运行模型推理；首次实际送帧或采样自然承担 NCNN lazy allocation。重复调用幂等，
 * 已就绪时再次准备不会清除相机的无人脸待机计时。
 * 缺模型时返回 MODEL_LOAD_FAILED，session 保持不可用，可以补推后重试。
 * out_report 可为 NULL。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_prepare_loaded_models_v1(
        HiFaceSessionHandle session,
        HiFaceModelLoadReportV1* out_report);

/**
 * 处理一帧静态 RGBA8888（内存中的 R,G,B,A 字节序）。
 * 用于静态图检测：调用方不必先在自己那侧做 RGBA->YUV 往返。方向由调用方在传入前处理，
 * 因此没有 rotation 参数；输出坐标就在传入图像的像素空间里。
 *
 * **与实时链路完全隔离**：使用独立缓冲与姿态缓存，不打断相机的跨帧历史。
 * 因此返回结果的 frame_id 恒为 0；如需录入，调用方本来就握着原始像素，
 * 可通过 capture_rgba 一次完成最大脸选择与采集。
 * width/height 必须是 2..HIFACE_MAX_IMAGE_DIMENSION 内的整数。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_process_rgba_v1(
        HiFaceSessionHandle session,
        const uint8_t* rgba,
        size_t rgba_size,
        int32_t width,
        int32_t height,
        const HiFaceDetectionRequestV1* request,
        HiFaceFrameResultV1* out_result);

/**
 * 按五点对齐并提取 512 维 L2 归一化特征。landmarks 必须是 10 个 float
 * （5 组 x, y），坐标位于传入图像自身的像素空间。
 * out_feature_count 必须等于 HIFACE_FACE_FEATURE_DIMENSION。
 * 需要 enable_feature；否则返回 INVALID_STATE。
 * width/height 必须在 1..HIFACE_MAX_IMAGE_DIMENSION 内；NV21 还必须是偶数。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_extract_feature_v1(
        HiFaceSessionHandle session,
        const uint8_t* image,
        size_t image_size,
        int32_t width,
        int32_t height,
        HiFaceImageFormatV1 format,
        const float* landmarks,
        size_t landmarks_count,
        float* out_feature,
        size_t out_feature_count);

/**
 * 从静态 RGBA8888 图片选择面积最大的人脸，按需生成对齐预览或提取特征。
 * 无人脸返回 IMAGE_NO_FACE；最大脸宽或高小于 HIFACE_FEATURE_MIN_FACE_SIZE_PIXELS
 * 返回 IMAGE_FACE_TOO_SMALL，恰好达到阈值可通过。尺寸按输入像素计算，不放大小脸。
 * 多人脸不报错，不执行活体或头姿门禁。需加载检测模型。仅请求特征时才需要特征模型。
 * width/height 必须是 2..HIFACE_MAX_IMAGE_DIMENSION 内的整数，方向由调用方处理。
 * 只取对齐图时传 out_feature=NULL、out_feature_count=0。
 * 如需提取照片中的人脸特征，传入可容纳 HIFACE_FACE_FEATURE_DIMENSION 个 float 的 out_feature
 * 缓冲，out_feature_count 设为该常量。成功后调用 hiface_feature_encode_text_v1 生成人脸特征编码。
 * 至少请求一种输出。
 * 只需特征时传 out_preview_rgba=NULL、out_preview_size=0，不生成预览；否则缓冲至少
 * HIFACE_ALIGNED_PREVIEW_RGBA_BYTES 字节。有效输出缓冲在失败时清零。
 * 检测和提取在同一 Session 锁内完成，不改变相机跨帧状态。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_capture_rgba_v1(
        HiFaceSessionHandle session,
        const uint8_t* rgba, size_t rgba_size, int32_t width, int32_t height,
        float* out_feature, size_t out_feature_count,
        uint8_t* out_preview_rgba, size_t out_preview_size);

/** 录入与单人搜索共用的同帧质量。requested 为本帧请求的项目，读取各值前检查对应的 has_*。
 * 眼睛按本人左右分别评分，0..1 表示睁开程度。头姿为度，清晰度沿用录入标尺，亮度为 0..255。 */
typedef struct HiFaceSearchQualityV1 {
    uint32_t requested;
    uint32_t has_detection_confidence, has_left_eye, has_right_eye, has_head_pose, has_sharpness, has_brightness;
    float detection_confidence, left_eye_open_score, right_eye_open_score;
    float pitch, yaw, roll, sharpness, brightness;
} HiFaceSearchQualityV1;
typedef HiFaceSearchQualityV1 HiFaceCaptureQualityV1;
#define HIFACE_CAPTURE_QUALITY_DETECTION_CONFIDENCE HIFACE_SEARCH_QUALITY_DETECTION_CONFIDENCE
#define HIFACE_CAPTURE_QUALITY_EYE_OPEN_SCORE HIFACE_SEARCH_QUALITY_EYE_OPEN_SCORE
#define HIFACE_CAPTURE_QUALITY_HEAD_POSE HIFACE_SEARCH_QUALITY_HEAD_POSE
#define HIFACE_CAPTURE_QUALITY_SHARPNESS HIFACE_SEARCH_QUALITY_SHARPNESS
#define HIFACE_CAPTURE_QUALITY_BRIGHTNESS HIFACE_SEARCH_QUALITY_BRIGHTNESS
#define HIFACE_CAPTURE_QUALITY_ALL HIFACE_SEARCH_QUALITY_ALL

/**
 * 图片和相机录入共用配置。HIFACE_CAPTURE_ENROLLMENT_INIT 默认同时返回对齐图和特征，阈值为 2。
 * min_sharpness 指定录入人脸所需的最低清晰度分数，须为 [0, 6] 内的有限数。阈值越高，要求越严格。
 * 分数低于设定值时，SDK 会过滤该照片，不予录入。分数等于或高于设定值时通过清晰度检查。
 * min_sharpness 设为 0 时关闭过滤，仍可单独请求分数。只取特征时也遵循同一阈值。
 */
typedef struct HiFaceCaptureConfigV1 {
    HiFaceCaptureOutputV1 output;
    float min_sharpness;
    /* HIFACE_CAPTURE_QUALITY_* 位或，默认 0。眼睛或头姿需要加载 landmarks。 */
    uint32_t quality;
} HiFaceCaptureConfigV1;
#define HIFACE_CAPTURE_ENROLLMENT_INIT { HIFACE_CAPTURE_BOTH, HIFACE_DEFAULT_MIN_SHARPNESS, 0 }

/** 目标框为旋转后、未镜像的原图像素。quality.requested 为 0 表示未请求质量。 */
typedef struct HiFaceCaptureResultV1 {
    float x, y, width, height;
    HiFaceCaptureQualityV1 quality;
} HiFaceCaptureResultV1;

/**
 * 图片录入只检查面积最大的有效人脸。config 传 NULL 使用 HIFACE_CAPTURE_ENROLLMENT_INIT。
 * 缓冲区须与 output 一致，大小同 hiface_session_capture_rgba_v1。未请求的输出传 NULL 和 0。
 * out_capture 可空。成功或 HIFACE_STATUS_IMAGE_FACE_TOO_BLURRY 时可读取目标质量。
 * 最大脸模糊时不改选其他人，也不交付图像或特征。批量导入应跳过此图并保留同 ID 的原记录。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_capture_image_v1(
        HiFaceSessionHandle session,
        const uint8_t* rgba, size_t rgba_size, int32_t width, int32_t height,
        const HiFaceCaptureConfigV1* config, HiFaceCaptureResultV1* out_capture,
        float* out_feature, size_t out_feature_count,
        uint8_t* out_preview_rgba, size_t out_preview_size);

/**
 * Detect once and capture up to capacity faces from a static RGBA image, largest first.
 * capacity must be 1..HIFACE_MAX_FACES. No faces is OK with out_count=0.
 * out_faces, out_face_statuses and out_features hold capacity, capacity and
 * capacity*HIFACE_FACE_FEATURE_DIMENSION elements respectively. Each face has its
 * own status: small faces (<100px in either dimension) remain in the output with
 * IMAGE_FACE_TOO_SMALL and zero feature/preview; other faces are still processed.
 * Pass NULL for out_features to get aligned images only. Otherwise, use hiface_feature_encode_text_v1
 * on each successful face's float array to obtain its face feature code. Request at least one output.
 * Optional previews are consecutive HIFACE_ALIGNED_PREVIEW_RGBA_BYTES blocks;
 * pass NULL/0 to omit. All buffers are caller-owned. No pose/liveness checks.
 * Dimensions and orientation follow capture_rgba. Does not change camera history.
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_capture_faces_rgba_v1(
        HiFaceSessionHandle session,
        const uint8_t* rgba, size_t rgba_size, int32_t width, int32_t height,
        HiFaceFaceV1* out_faces, HiFaceStatus* out_face_statuses, float* out_features,
        uint32_t capacity, uint32_t* out_count,
        uint8_t* out_previews_rgba, size_t out_previews_size);

/**
 * 生成 333x333 RGBA 对齐预览，无需特征模型或高级授权。输入固定 RGBA8888。
 * face_bounds 是 4 个 float：左上角 x、y 与宽、高。
 * out_size 必须至少为 333*333*4；out_side 可为 NULL，非 NULL 时回填边长。
 * width/height 必须在 1..HIFACE_MAX_IMAGE_DIMENSION 内，不要求偶数。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_align_preview_v1(
        HiFaceSessionHandle session,
        const uint8_t* rgba,
        size_t rgba_size,
        int32_t width,
        int32_t height,
        const float* landmarks,
        size_t landmarks_count,
        const float* face_bounds,
        size_t face_bounds_count,
        uint8_t* out_rgba,
        size_t out_size,
        int32_t* out_side);

/* ----------------------------- 统一人脸流程 ----------------------------- *
 * 引导采集、动作活体、动态验证与复合认证共用同一个状态机内核，mode 显式选择行为。
 * 动作集合上限、阶段/失败枚举与全部默认值见 hiface_contract_v1.h。
 * ----------------------------------------------------------------------- */

/**
 * mode 和 capture.output 必须匹配。HIFACE_FLOW_GUIDED_CAPTURE 只返回对齐图。
 * HIFACE_FLOW_GUIDED_CAPTURE_WITH_FEATURE 可选 HIFACE_CAPTURE_BOTH 或 HIFACE_CAPTURE_FEATURE_ONLY。
 * 仅取特征时不提供对齐图或整帧 JPEG。
 * 复制结果时，若 flags 包含 HIFACE_FLOW_RESULT_HAS_FEATURE，可调用 hiface_feature_encode_text_v1
 * 将 out_feature 中的浮点特征转为人脸特征编码。
 * 独立 RGB 活体无需特征模型，1:1 验证需要参考特征。
 *
 * 全部时限取值 <= 0 表示该项停用，不是「立即失败」。引导采集把这些值及
 * final_capture_timeout_ms 置 0，得到「永不超时、只汇报状态」的行为。动作活体、动态验证和复合认证的
 * final_capture_timeout_ms 必须大于 0，保证最终阶段一定收口。
 */
typedef struct HiFaceFlowConfigV1 {
    uint32_t struct_size;
    uint32_t api_version;
    HiFaceFlowModeV1 mode;
    HiFaceFlowActionV1 actions[HIFACE_MAX_FACE_FLOW_ACTIONS];
    /* 两种引导采集的动作数必须为 0。1:1 只要有动作就需要 RGB 活体授权，静默检测仍由 mode 决定。 */
    uint32_t action_count;
    /* 单个动作的额度；整组总时限为它乘以动作数。 */
    int64_t action_timeout_ms;
    int64_t face_acquisition_timeout_ms;
    int64_t face_lost_timeout_ms;
    uint32_t multiple_faces_allowed;
    /* 独立活体和启用静默活体的 1:1 共用。0 取默认 0.88，否则须在 [0.80, 0.99] 内。
     * 七帧去极值均分达到该值即通过活体检测。设置阈值不改变 mode。 */
    float rgb_liveness_threshold;
    int64_t multiple_faces_timeout_ms;
    /* 所有 1:1 推荐 HIFACE_FLOW_DEFAULT_FINAL_CAPTURE_TIMEOUT_MS（4000 ms）。
     * 独立活体推荐 HIFACE_LIVENESS_FINAL_CAPTURE_TIMEOUT_MS（4000 ms）。
     * 引导录入通常设为 0。显式设置最终阶段时限后，抓拍模糊不会延长该时限。 */
    int64_t final_capture_timeout_ms;
    /* 引导录入建议显式赋 HIFACE_CAPTURE_FRONTAL_HOLD_MS（700 ms）。
     * 0 跳过保持时长，仍需先通过稳定性检查。 */
    int64_t frontal_hold_ms;
    /* 必须 > 0；动态验证最终阶段低于该值仍可采样。 */
    float min_face_size_pixels;
    /* 必须是 [0,1] 内有限值，包括不使用该值的其他 mode。 */
    float verification_threshold;
    /* FaceVerification/FaceAuthentication only. Borrowed for start() and securely copied. */
    const float* verification_reference;
    size_t verification_reference_count;
    /* 仅引导录入使用。capture 的 output 和 min_sharpness 均为 0 时按 mode 选择输出，仍使用默认阈值 2。
     * 若要关闭过滤，请显式指定与 mode 匹配的 output，并将 min_sharpness 设为 0。 */
    HiFaceCaptureConfigV1 capture;
    /* 仅相机引导录入使用。0 表示未指定，默认 18°。设为 1 时读取 max_pose_angle。 */
    uint32_t has_max_pose_angle;
    /* 俯仰、偏航、翻滚各自允许的最大绝对角度（度，含边界）。须为有限数。
     * 小于 15 按 15 处理，大于 30 按 30 处理，区间内保留小数。图片录入不读取此参数。 */
    float max_pose_angle;
} HiFaceFlowConfigV1;

#if UINTPTR_MAX == UINT64_MAX
#  define HIFACE_FLOW_CONFIG_V1_MIN_SIZE 124u
#else
#  define HIFACE_FLOW_CONFIG_V1_MIN_SIZE 116u
#endif

/**
 * 一次原子相机帧调用产生的公开事件。采样、抓拍和比对命令全部留在 core 内部；平台只会
 * 看到进度、可复制的终态结果，或独立于检测结果的 flow 技术错误。
 */
typedef struct HiFaceFlowEventV1 {
    uint32_t struct_size;
    HiFaceFlowEventKindV1 kind;
    /* kind == ERROR 时是非 OK 的 HiFaceStatus；其他事件恒为 OK。 */
    HiFaceStatus flow_status;
    HiFaceFlowStageV1 stage;
    uint32_t has_action;
    HiFaceFlowActionV1 action;
    int32_t step_number;
    int32_t step_count;
} HiFaceFlowEventV1;

#define HIFACE_FLOW_EVENT_V1_MIN_SIZE 32u

/** 终态元数据。可选数据是否存在只能读 flags，不能从浮点零值推断。 */
typedef struct HiFaceFlowResultV1 {
    uint32_t struct_size;
    HiFaceFlowOutcomeV1 outcome;
    uint32_t flags;
    uint32_t reserved0;
    float liveness_score;
    float similarity;
    uint32_t preview_rgba_bytes;
    uint32_t feature_count;
    /* 仅引导录入成功时有效，和图片录入使用同一评分口径。 */
    HiFaceCaptureResultV1 capture;
} HiFaceFlowResultV1;

#define HIFACE_FLOW_RESULT_V1_MIN_SIZE 108u

/**
 * 开始一次流程；成功的重复调用会重置状态机，失败则保留原流程。
 * 从连续搜索切换时，先调用 hiface_session_search_stop_v1，否则返回 HIFACE_STATUS_BUSY。
 * now_ms 必须是非负的单调时钟毫秒值；后续相机帧使用同一时钟源。
 * 后续实时送帧的公开检测请求不会限制流程：拒绝多人时 core 自动检查第二张脸，流程所需
 * 的详细关键点也会自动执行。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_face_flow_start_v1(
        HiFaceSessionHandle session,
        const HiFaceFlowConfigV1* config,
        int64_t now_ms);

/**
 * 唯一的实时 YUV 相机入口。在同一次 session 锁内完成检测，并在 flow 活跃时继续完成状态
 * 推进、本帧所需的静默活体、特征比对或抓拍。返回值只描述帧/检测；检测成功后发生的 flow
 * 技术错误通过 out_event 的 ERROR 事件返回，因此检测结果不会被一并丢弃。
 *
 * 引导录入只在稳定保持结束的抓拍帧评分一次。HIFACE_FLOW_EVENT_PROGRESS 中的
 * HIFACE_STAGE_FACE_TOO_BLURRY 表示本轮抓拍已丢弃。复位界面倒计时，继续向同一请求送帧。
 * SDK 会重新检查人脸、姿态、稳定性和完整保持时长。此时不要重新 start 或复制结果。
 * 800 ms 内暂缓 FACE_UNSTABLE 和 HOLD_STILL 提示。采样、计时、其他引导及终态照常处理。
 * 收到 HIFACE_FLOW_EVENT_RESULT_AVAILABLE 后再复制结果。退出时调用 hiface_session_face_flow_stop_v1。
 *
 * out_result 的容量不足时返回 RESOURCE_EXHAUSTED 且不会推进 flow，避免调用方收到失败
 * 返回却已经改变业务状态。
 * count == 0 且返回 OK 表示本帧确实没有人脸。now_ms 必须来自与 start 相同的单调时钟。
 * 无活动 flow、连续 HIFACE_IDLE_NO_FACE_TIMEOUT_MS 无人脸后，core 将分析开始间隔限制到
 * HIFACE_IDLE_FRAME_INTERVAL_MS（约 5 FPS）。跳帧返回 FRAME_SKIPPED，out_result 的
 * count/frame_id/尺寸为 0、out_event 为 NONE；不缓存输入或复用上一帧结果，不推进 flow。
 * 检出人脸、成功 start 或停止活动 flow 后清除待机计时；活动 flow 不节流，静态 RGBA 不受影响。
 * 进入 core 的检测失败、实际新增模型、首次就绪、模型加载失败以及至少 10 秒无相机输入会重置窗口。
 * 重复准备、重复加载已存在模型或清理已结束流程不会重置窗口。
 * FRAME_SKIPPED 是暂时跳帧，宿主释放当前输入并继续送入最新帧，不等待就绪或重试旧帧。
 * 输入长边最多 1920、短边最多 1080；静态图入口仍可使用 HIFACE_MAX_IMAGE_DIMENSION。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_process_camera_yuv420_v1(
        HiFaceSessionHandle session,
        const HiFaceYuv420FrameV1* frame,
        const HiFaceDetectionRequestV1* request,
        int64_t now_ms,
        HiFaceFrameResultV1* out_result,
        HiFaceFlowEventV1* out_event);

/**
 * 复制 RESULT_AVAILABLE 对应的终态。out_result 总会回填 flags 与所需长度；存在的输出缓冲
 * 必须达到对应固定长度，否则返回 RESOURCE_EXHAUSTED 且不复制任何敏感数据。没有 feature
 * 的流程允许 out_feature 为 NULL，没有 preview 的流程允许 out_preview_rgba 为 NULL。
 * 结果由 core 持有到 stop、下一次成功 start 或 session 销毁。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_face_flow_copy_result_v1(
        HiFaceSessionHandle session,
        HiFaceFlowResultV1* out_result,
        float* out_feature,
        size_t out_feature_count,
        uint8_t* out_preview_rgba,
        size_t out_preview_size);

/**
 * 复制本轮结束帧的完整画面，RGBA8888、已旋转且未镜像、等比例缩小，宽高均不超过 720。
 * 与 copy_result 返回的人脸裁剪图来自同一帧；图片不参与多帧候选选择。
 * 缓冲为 NULL/0 时回填宽高，并在有图时返回 RESOURCE_EXHAUSTED；所需字节为 width*height*4。
 * 无图时返回 OK、宽高为 0。结果生命周期与 copy_result 相同；不创建磁盘缓存。
 * 移动端包装将这份有界快照编码为 JPEG quality=95，公开结果不保留完整原始分辨率图像。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_face_flow_copy_frame_v1(
        HiFaceSessionHandle session, uint8_t* out_rgba, size_t capacity,
        uint32_t* out_width, uint32_t* out_height);

/** 放弃当前流程并清零全部敏感中间数据；未在进行中时也是安全的，且不重置待机计时。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_face_flow_stop_v1(HiFaceSessionHandle session);

typedef void (HIFACE_CALL *HiFaceLogCallback)(
        HiFaceLogLevel level, const char* tag, const char* message, void* user_data);

/**
 * 把 core 的日志接到宿主平台的日志系统。**每个平台绑定都必须在创建任何 session 之前
 * 调用一次**，否则 core 的日志会落到 fprintf(stderr)：Android 直接丢弃，
 * iOS 也不会进统一日志。编排下沉之后，全部初始化诊断与逐帧计时都在 core 里产生，
 * 少了这一步就等于没有日志。
 *
 * 传 NULL 恢复默认的 stderr 行为。回调可能从任意线程调用，实现必须自己保证线程安全。
 * 这是进程级全局设置，不属于任何 session。
 */
HIFACE_API void HIFACE_CALL hiface_set_log_callback_v1(
        HiFaceLogCallback callback,
        void* user_data);

/**
 * 1:1 相似度。feature_count 必须为 HIFACE_FACE_FEATURE_DIMENSION，两条特征都必须
 * 有限且非零向量，否则返回 INVALID_ARGUMENT 且 *out_score 置 0。
 *
 * 输出是把原始余弦从 [-1, 1] 线性映射后的 [0, 1] 分数 —— 注意阈值换算：
 * 分数 0.80 对应原始余弦 0.60。这个函数不依赖 session，也不需要任何模型。
 * 各平台必须共用它而不是各自实现，否则同一对人脸会在不同平台得到不同分数。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_feature_compare_v1(
        const float* probe,
        const float* reference,
        size_t feature_count,
        float* out_score);

/* ---------------------------- 特征文本形式 ------------------------------- *
 * 特征文本的缓冲区常量定义在 hiface_contract_v1.h。
 * ------------------------------------------------------------------------- */

/**
 * 把 HIFACE_FACE_FEATURE_DIMENSION 个非零有限特征值编码为特征文本。
 * out_text 由调用方预分配，容量必须 >= HIFACE_FEATURE_TEXT_BUFFER_SIZE；
 * 成功时写入 HIFACE_FEATURE_TEXT_LENGTH 个字符加结尾 '\0'，失败时写入空字符串并返回 INVALID_ARGUMENT。
 * 本函数不依赖 session，也不需要任何模型。
 *
 * 请按 SDK 返回值原样保存；不要通过反复转换文本来比较人脸。
 * 判断相似度须使用 hiface_feature_compare_v1，而不是字符串相等。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_feature_encode_text_v1(
        const float* feature,
        size_t feature_count,
        char* out_text,
        size_t out_text_capacity);

/**
 * 解析 SDK 特征文本并输出归一化特征。text_length 必须是精确长度，
 * 实现不依赖结尾 '\0'。out_feature_count 必须等于 HIFACE_FACE_FEATURE_DIMENSION。
 * 格式或长度错误返回 INVALID_ARGUMENT，并把输出清零。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_feature_decode_text_v1(
        const char* text,
        size_t text_length,
        float* out_feature,
        size_t out_feature_count);


/** Lock-free local write revision, for change notification only. Remote connections are polled separately. */
HIFACE_API uint64_t HIFACE_CALL hiface_search_local_revision_v1(HiFaceSearchDatabaseHandle database);

/* Camera search v1.
 * Calls borrow session/database; destroy them only after in-flight calls finish.
 * One batch at a time: prepare -> read detection geometry -> resolve (outside engine lock)
 * -> complete -> read final state -> destroy. Serialize calls on the same batch.
 * After resolve, reads require successful completion. Stop invalidates all outstanding
 * batches, including completed ones. Stale reads return INVALID_STATE and clear the output.
 * Destroying an unfinished batch releases admission; it is safe after Session destruction.
 * Continuous search targets at most 20 frames per second; skipped frames return FRAME_SKIPPED.
 * All timestamps use a monotonic millisecond clock; resolve includes elapsed I/O.
 * Bounds are rotated, unmirrored image pixels. No cross-frame identity tracking.
 */
typedef struct HiFaceSearchBatchOpaque* HiFaceSearchBatchHandle;
typedef struct HiFaceSearchCameraConfigV1 {
    uint32_t struct_size;
    uint32_t multi_face; /* 0 = 1:N, 1 = M:N. Quality is descriptive only. */
    /* 普通搜索只需特征和搜索授权。单人搜索设为 1 还需 RGB 活体授权，执行单帧静默检测。 */
    uint32_t need_liveness;
    uint32_t max_faces; /* 1..5; single mode always selects one */
    float threshold; /* finite [0.75, 0.85], inclusive match */
    uint32_t interval_ms; /* success only, clamped to 100..6000 ms (zero becomes 100), default 100 */
    uint32_t timeout_ms; /* per round, clamped to 1000..15000 ms (zero becomes 1000), suggested 3000 */
    const char* group; /* null/empty = unrestricted, otherwise exact */
    const char* tag;
    float rgb_liveness_threshold; /* 0 = default 0.88, otherwise [0.80, 0.99]. Only used with need_liveness. */
    uint32_t return_frame_jpeg; /* 0 = no scene (default), 1 = permit explicit terminal frame/JPEG copy */
    /* 1:N only. OR the desired HIFACE_SEARCH_QUALITY_* flags. Zero disables all.
       Load the landmarks model for EYE_OPEN_SCORE or HEAD_POSE. */
    uint32_t quality;
} HiFaceSearchCameraConfigV1;
typedef struct HiFaceSearchCameraFaceV1 {
    float x, y, width, height;
    uint32_t has_similarity;
    float similarity;
    uint32_t threshold_passed; /* always zero on liveness rejection */
    char face_id[HIFACE_SEARCH_MAX_TEXT_BYTES + 1u]; /* empty unless all enabled checks pass; UTF-8 */
    char group[HIFACE_SEARCH_MAX_TEXT_BYTES + 1u];
    char tag[HIFACE_SEARCH_MAX_TEXT_BYTES + 1u];
    /* Detection adapter data; not repeated in the public Android search DTO. */
    float confidence;
    float landmarks[HIFACE_FACE_LANDMARK_FLOAT_COUNT];
    HiFaceSearchQualityV1 quality;
} HiFaceSearchCameraFaceV1;
typedef struct HiFaceSearchCameraResultV1 {
    uint32_t struct_size;
    /* Before resolve, the live input. After complete, TIMEOUT keeps any on-time match,
       otherwise the highest-scoring whole frame of the round (latest on ties).
       With no valid similarity it keeps the timeout input. Draw only on the matching frame. */
    uint64_t frame_id;
    uint32_t image_width, image_height;
    uint32_t face_count, detected_count;
    /* HiFaceSearchEndReasonV1; HIFACE_SEARCH_END_NONE means the round is still in progress. */
    uint32_t end_reason;
    /* HiFaceSearchStageV1; SEARCHING includes optional liveness. */
    uint32_t progress;
    /* 1 only for a finite S/M mean from frame_id completed before the deadline.
       0 when disabled, missing, invalid or late. */
    uint32_t has_liveness_score;
    float liveness_score; /* [0,1] when present, including zero; otherwise zero */
    HiFaceSearchCameraFaceV1 faces[HIFACE_SEARCH_MAX_FACES];
} HiFaceSearchCameraResultV1;
/**
 * 开始连续搜索。匹配成功只结束一轮，切换到录入、活体或 1:1 验证前须调用 hiface_session_search_stop_v1。
 * 连续 HIFACE_IDLE_NO_FACE_TIMEOUT_MS 无人脸后，Core
 * 自动把分析间隔限制到 HIFACE_IDLE_FRAME_INTERVAL_MS（约 5 FPS）；
 * 重新检出人脸后立即恢复。无人脸低功耗是固定行为，不需要额外配置。
 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_search_start_v1(
        HiFaceSessionHandle session, const HiFaceSearchCameraConfigV1* config);
/** 停止连续搜索并保留会话。宿主仍须销毁已创建的批次，并自行管理相机和预览。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_search_stop_v1(HiFaceSessionHandle session);
/* Detects even with an empty gallery; rechecks filtered count once per second or immediately
 * when this database handle reports a new local revision. */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_search_prepare_yuv420_v1(
        HiFaceSessionHandle session, HiFaceSearchDatabaseHandle database,
        const HiFaceYuv420FrameV1* frame, int64_t now_ms, HiFaceSearchBatchHandle* out_batch);
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_batch_resolve_v1(
        HiFaceSearchBatchHandle batch, HiFaceSearchDatabaseHandle database);
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_search_complete_v1(
        HiFaceSessionHandle session, HiFaceSearchBatchHandle batch);
HIFACE_API HiFaceStatus HIFACE_CALL hiface_search_batch_read_v1(
        HiFaceSearchBatchHandle batch, HiFaceSearchCameraResultV1* out_result);
/* Copy the completed batch's RGB scene as rotated, unmirrored RGBA, preserving aspect ratio,
 * never upscaling, both sides <=480 (search throughput takes priority).
 * Call before submitting another camera frame or stopping.
 * With images enabled, Core keeps at most one candidate scene per active round.
 * A stale/nonterminal batch returns INVALID_STATE. A missing scene is never substituted.
 * Null output with zero capacity queries size (RESOURCE_EXHAUSTED); outputs are zero on failure.
 * Both copy APIs require return_frame_jpeg=1, otherwise INVALID_STATE. Rejection supports a best-effort scene. */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_search_copy_frame_v1(
        HiFaceSessionHandle session, HiFaceSearchBatchHandle batch, uint8_t* out_rgba, size_t capacity,
        uint32_t* out_width, uint32_t* out_height);
/* Called once with a borrowed JPEG from the same terminal sample; copy before returning.
 * Return nonzero on success. Callback runs outside the Session mutex; do not destroy
 * the borrowed Session/batch or throw across this C boundary. No callback on failure. */
typedef int32_t (HIFACE_CALL *HiFaceSearchJpegSinkV1)(const uint8_t* jpeg, size_t size,
        uint32_t width, uint32_t height, uint64_t frame_id, void* context);
/* Best-effort terminal RGB scene, rotated/unmirrored, <=480 per side, quality 95.
 * Copies the selected scene under the Session mutex, then encodes outside it. No files.
 * Call before another frame or stop; null/unavailable image never changes the business result. */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_search_copy_jpeg_v1(
        HiFaceSessionHandle session, HiFaceSearchBatchHandle batch,
        HiFaceSearchJpegSinkV1 sink, void* context);
HIFACE_API void HIFACE_CALL hiface_search_batch_destroy_v1(HiFaceSearchBatchHandle batch);

#ifdef __cplusplus
} /* extern "C" */

/** 与移动端 HiFaceAccess.getStatus 对应的同步查询。可能读取本机存储，图形应用宜在工作线程调用。 */
class HiFaceAccess {
public:
    struct Result {
        /** 查询本身的返回状态。调用成功时，info.status 表示当前授权状态。 */
        HiFaceStatus callStatus;
        HiFaceLicenseInfoV1 info;
    };

    static Result getStatus() {
        Result result = {};
        result.info.struct_size = sizeof(result.info);
        result.callStatus = hiface_license_get_status_v1(&result.info);
        return result;
    }

private:
    HiFaceAccess();
};
#endif

#if defined(_MSC_VER) || defined(__clang__) || defined(__GNUC__)
#  pragma pack(pop)
#endif

#endif /* HIFACE_C_API_H */
