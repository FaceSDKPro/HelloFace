#ifndef HIFACE_NATIVE_FRAMEWORK_H
#define HIFACE_NATIVE_FRAMEWORK_H

#if __has_include(<HiFaceNative/hiface/hiface_c_api.h>)
#include <HiFaceNative/hiface/hiface_c_api.h>
#else
#include "hiface/hiface_c_api.h"
#endif

#ifdef __cplusplus
extern "C" {
#endif

/** Link anchor and runtime compatibility probe used by the Objective-C++ adapter. */
HIFACE_API uint32_t HIFACE_CALL hiface_ios_native_api_version(void);
/** Objective-C++ 桥接专用。保留特征文本，不保留解码向量。 */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_ios_list_feature_texts_v1(
        HiFaceSearchDatabaseHandle database, const char* group, const char* tag,
        uint32_t offset, uint32_t limit, HiFaceSearchResultsHandle* out_results);
/** 桥接层在整批成功后同步复制各脸的预览。像素只在接收函数调用期间有效。 */
typedef void (*HiFaceIOSPreviewReceiver)(void* context, uint32_t index, const uint8_t* rgba);
HIFACE_API HiFaceStatus HIFACE_CALL hiface_ios_capture_faces_rgba_v1(
        HiFaceSessionHandle session, const uint8_t* rgba, size_t rgba_size, int32_t width, int32_t height,
        HiFaceFaceV1* out_faces, HiFaceStatus* out_face_statuses, float* out_features,
        uint32_t capacity, uint32_t* out_count, void* context, HiFaceIOSPreviewReceiver receive);
/** SDK-owned system identity reference; never contains device identifiers or keys. */
HIFACE_API HiFaceStatus HIFACE_CALL hiface_ios_license_profile_v1(char*, size_t, size_t*);

#ifdef __cplusplus
}
#endif

#endif /* HIFACE_NATIVE_FRAMEWORK_H */
