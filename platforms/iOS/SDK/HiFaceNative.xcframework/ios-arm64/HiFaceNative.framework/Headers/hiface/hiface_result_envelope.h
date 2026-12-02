#ifndef HIFACE_RESULT_ENVELOPE_H
#define HIFACE_RESULT_ENVELOPE_H

#include "hiface_c_api.h"

#ifdef __cplusplus
extern "C" {
#endif

#define HIFACE_RESULT_ENVELOPE_SESSION_ID_MAX_BYTES 22u
#define HIFACE_RESULT_ENVELOPE_KEY_BYTES 43u
#define HIFACE_RESULT_ENVELOPE_BUFFER_BYTES 1440u

HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_face_flow_start_with_media_v1(
        HiFaceSessionHandle session, const HiFaceFlowConfigV1* config, int64_t now_ms,
        const char* session_id, size_t session_id_size, const char* encryption_key, size_t key_size,
        const char* site, size_t site_size, uint32_t record_video);

#if defined(_MSC_VER) || defined(__clang__) || defined(__GNUC__)
#  pragma pack(push, 8)
#endif
typedef struct HiFaceFlowMediaV1 {
    const uint8_t* jpeg;
    size_t jpeg_size;
    uint32_t width, height;
    const uint8_t* video_mp4;
    size_t video_size;
    void* owner;
} HiFaceFlowMediaV1;
#if defined(_MSC_VER) || defined(__clang__) || defined(__GNUC__)
#  pragma pack(pop)
#endif

HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_face_flow_copy_result_with_media_v1(
        HiFaceSessionHandle session, HiFaceFlowResultV1* out_result,
        float* feature, size_t feature_count, uint8_t* preview, size_t preview_size,
        char* envelope, size_t envelope_size, HiFaceFlowMediaV1* media);
HIFACE_API void HIFACE_CALL hiface_flow_media_release_v1(HiFaceFlowMediaV1* media);

HIFACE_API HiFaceStatus HIFACE_CALL hiface_session_face_flow_copy_result_with_envelope_v1(
        HiFaceSessionHandle session,
        HiFaceFlowResultV1* out_result,
        float* out_feature,
        size_t out_feature_count,
        uint8_t* out_preview_rgba,
        size_t out_preview_size,
        char* out_envelope,
        size_t out_envelope_size);

#ifdef __cplusplus
}
#endif

#endif
