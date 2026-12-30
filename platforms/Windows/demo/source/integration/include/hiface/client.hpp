#pragma once
#include "hiface/frame.hpp"
#include "hiface/error.hpp"
#include <array>
#include <filesystem>
#include <functional>
#include <optional>
#include <stdexcept>
#include <string>

namespace hiface {
struct SearchOptions {
    /// 普通搜索需要特征和搜索授权。仅单人搜索可开启 liveness，开启后还需 RGB 活体授权。
    bool multi_face = false, liveness = true;
    uint32_t max_faces = 3;
    /// 匹配成功后等待下一轮的毫秒数，默认 100，低于 100 按 100 处理，高于 6000 按 6000 处理。
    uint32_t interval_ms = 100, timeout_ms = 3000;
    float threshold = HIFACE_DEFAULT_VERIFICATION_THRESHOLD;
    std::string group, tag;
    float rgb_liveness_threshold = HIFACE_DEFAULT_SILENT_LIVENESS_THRESHOLD;
    bool return_frame_jpeg = false;
    // 仅 1:N 可按位组合 HIFACE_SEARCH_QUALITY_*，默认关闭。结果见 faces[0].quality。
    uint32_t quality = 0;
};
/// 仅取特征时不返回对齐图或场景图。仅取图时不加载特征模型。
enum class FaceCaptureOutput : int32_t {
    ALIGNED_ONLY = HIFACE_CAPTURE_ALIGNED_ONLY,
    FEATURE_ONLY = HIFACE_CAPTURE_FEATURE_ONLY,
    BOTH = HIFACE_CAPTURE_BOTH
};
struct FaceCaptureConfig {
    FaceCaptureOutput output = FaceCaptureOutput::BOTH;
    /// 人脸录入的最低清晰度分数，默认为 2，须为 [0, 6] 内的有限数。阈值越高，要求越严格。
    /// 分数低于设定值时，SDK 会过滤该照片，不予录入。分数等于或高于设定值时通过清晰度检查。
    /// 设为 0 仅关闭清晰度过滤，其他录入条件不变。
    float minSharpness = HIFACE_DEFAULT_MIN_SHARPNESS;
    /// 仅相机引导录入。俯仰、偏航、翻滚各自允许的最大绝对角度，含边界。
    /// 默认 18°，须为有限数，超出 [15, 30] 时取最近边界。图片录入忽略此值。
    float maxPoseAngle = HIFACE_CAPTURE_POSE_ANGLE_DEFAULT;
    /// 组合 HIFACE_CAPTURE_QUALITY_*，默认全关。只选择返回值，不改变阈值。
    uint32_t quality = 0;
    static FaceCaptureConfig enrollment(FaceCaptureOutput output = FaceCaptureOutput::BOTH) {
        return {output, HIFACE_DEFAULT_MIN_SHARPNESS};
    }
};
/// 与 1:N 搜索共用同帧测量字段，读取每项前检查对应的 has_*。
using FaceCaptureQuality = HiFaceCaptureQualityV1;
enum class FlowKind { Capture, Liveness, Verification };
struct FlowOptions {
    FlowKind kind = FlowKind::Capture;
    /// 1:1 只要配置动作就需要 RGB 活体授权，静默检测仍由 silent_liveness 控制。
    std::vector<HiFaceFlowActionV1> actions;
    bool silent_liveness = true, allow_multiple = false;
    float threshold = HIFACE_DEFAULT_VERIFICATION_THRESHOLD;
    std::string reference;
    /// 请在使用后及时删除录像。Demo 每次保存成功后自动删除专用目录内超过 31 天的录像。
    /// 接入方另存的副本由接入方自行清理。
    bool recordVideo = false;
    /// 引导录入默认保持 700 ms。0 跳过保持时长，仍须通过人脸框稳定性检查。
    std::optional<int64_t> frontal_hold_ms;
    /// 仅用于引导录入。模糊抓拍只上报进度，沿用当前请求重新判断稳定性。
    FaceCaptureConfig capture = FaceCaptureConfig::enrollment();
    /// 独立活体和启用静默活体的 1:1 使用，范围 0.80–0.99，等于阈值即通过活体检测。
    float rgb_liveness_threshold = HIFACE_DEFAULT_SILENT_LIVENESS_THRESHOLD;
};
struct DetailedFace {
    HiFaceFaceV1 face{}; // mesh pointer always null; owned points are below / mesh 指针始终为空，独占的关键点保存在下方。
    std::vector<HiFaceMeshPointV1> mesh;
};
struct CaptureResult {
    /// 录入目标框，基于旋转后、未镜像的原图像素。
    float x = 0, y = 0, width = 0, height = 0;
    std::optional<FaceCaptureQuality> quality;
    std::optional<Feature> feature;
    Image preview;
    std::string text;
    // 静态入口没有相机结束帧，JPEG 为空且宽高为 0。
    std::vector<uint8_t> frameJpeg;
    uint32_t frameWidth = 0, frameHeight = 0;
};
struct ImageFaceCapture {
    HiFaceFaceV1 face{};
    HiFaceStatus status = HIFACE_STATUS_INVALID_STATE;
    std::optional<CaptureResult> capture;
};
struct FlowResult {
    HiFaceFlowResultV1 metadata{};
    /// 目标框见 metadata.capture。未请求质量项时返回 nullptr。
    const FaceCaptureQuality* quality() const noexcept {
        return metadata.capture.quality.requested ? &metadata.capture.quality : nullptr;
    }
    Image preview;
    std::string feature;
    // 活体/验证的可选 RGBA 显示适配；录入通过 frameJpeg 返回整图，避免再复制一份像素。
    Image frame;
    std::vector<uint8_t> frameJpeg, videoMP4;
    // Core 统一编码的 JPEG 质量 95、宽高均 <=720；无图时两者均为 0。
    uint32_t frameWidth = 0, frameHeight = 0;
};
HiFaceFlowConfigV1 flowConfig(const FlowOptions& options, const Feature* reference = nullptr);
struct FrameUpdate {
    // A timeout can select an earlier frame. Its faces, scores and optional JPEG share frame_id.
    //
    // 超时可能返回本轮最高相似度的较早帧。框、分数与可选 JPEG 均对应 frame_id。
    // JPEG 质量 95、宽高均 <=480，无图时为空。请勿将较早帧的坐标绘制到实时预览。
    uint64_t frame_id = 0;
    std::vector<uint8_t> frame_jpeg;
    uint32_t frame_width = 0, frame_height = 0;
    std::vector<HiFaceSearchCameraFaceV1> faces;
    std::vector<DetailedFace> details;
    std::optional<FlowResult> result;
    bool flow_active = false, cancelled = false, paused = false;
    bool searching = false;
    HiFaceFlowEventV1 event{};
    uint32_t search_progress = 0;
    bool matched = false;
    bool skipped = false;
    uint32_t end_reason = 0;
    bool has_liveness = false;
    float liveness_score = 0;
    // 搜索检测总数，单人模式选取主脸前统计。
    uint32_t detected_count = 0;
};

// Demo integration helper over the stable C ABI DLL. One serialized caller per owner.
// Results own their data; no camera, UI, file picker or application policy.
//
// 基于稳定 C ABI DLL 的 Demo 接入辅助层；每个持有者仅允许一个串行调用方。结果独占数据，不包含相机、UI、选图或应用策略。
class Client {
public:
    explicit Client(const std::filesystem::path& database);
    ~Client();
    Client(const Client&) = delete;
    Client& operator=(const Client&) = delete;
    void loadAllModels();
    void setLiveness(bool enabled);
    void configureSearch(const SearchOptions& options);
    /// 暂停或恢复搜索。切换到单次相机流程时无需手动暂停。
    void pauseSearch(bool paused);
    void configureDetection(uint32_t max_faces, bool detailed);
    void useSearch(bool enabled);
    /// 引导录入仅在稳定保持结束后对抓拍帧评分。每次调用 process 后检查 FrameUpdate::event。
    /// 收到 HIFACE_STAGE_FACE_TOO_BLURRY 时重置界面倒计时，继续送帧，等待 SDK 重新判断稳定性。
    /// 默认没有采集超时。成功后从 FrameUpdate::result 取结果，提前退出调用 cancelFlow()。
    /// 与 beginFlow() 一样，自动停止搜索，完成或取消后恢复已启用且未暂停的搜索。
    void startCameraCapture(const FaceCaptureConfig& config = FaceCaptureConfig::enrollment());
    /// 启动一次采集、活体或验证，自动停止搜索。参考特征在调用内复制。
    /// 完成或调用 cancelFlow() 后，已启用且未暂停的搜索自动恢复。
    void beginFlow(const FlowOptions& options);
    /// 取消当前流程。相机及其输入缓冲区仍由宿主管理。
    void cancelFlow();
    bool flowActive() const { return flow_active_; }
    // Feed one frame on the owning worker. The optional is_current check may run several times.
    // A false result discards the entire update and cancels any active flow. Only cancelled is set.
    // Returned images, meshes and features are owned copies.
    //
    // 在持有者线程送入一帧。可选的 is_current 可能被多次调用，返回 false 时丢弃整帧结果，
    // 取消当前采集、活体或验证流程，返回值只设置 cancelled。返回的图像、网格和特征均为独立副本。
    FrameUpdate process(const CameraFrame& frame, const std::function<bool()>& is_current = {});
    std::vector<HiFaceFaceV1> detect(const Image& image);
    FrameUpdate detectDetailed(const Image& image, uint32_t max_faces, bool detailed);
    Feature extractFeature(const Image& image);
    /// 图片录入只检查最大有效脸。低于阈值时抛出 Error，status 为 HIFACE_STATUS_IMAGE_FACE_TOO_BLURRY。
    /// 批量调用方可跳过该图并保留同 ID 的原记录，其他执行错误需单独处理。
    CaptureResult captureImage(const Image& image, const FaceCaptureConfig& config = FaceCaptureConfig::enrollment());
    /// 通用图片采集不做录入清晰度检查。采集照片中最大的人脸，返回包含对齐图的 CaptureResult。
    /// @param include_feature 为 true 时提取人脸特征，编码保存在 CaptureResult::text，浮点特征保存在 feature。
    /// 默认为 false，此时 text 为空字符串，feature 为 std::nullopt。
    CaptureResult capture(const Image& image, bool include_feature = false);
    /// 单次检测，最大脸优先，不执行活体。单张脸失败不影响其他脸，无脸时返回空向量。
    /// @param previews 是否返回对齐图。previews 和 include_feature 至少一个为 true。
    /// @param include_feature 为 true 时逐脸提取人脸特征编码，写入各自的 CaptureResult::text。
    /// 默认为 false，此时只返回对齐图，text 为空字符串，feature 为 std::nullopt。
    std::vector<ImageFaceCapture> captureFaces(const Image& image,
        uint32_t maximum = HIFACE_MAX_FACES, bool previews = true, bool include_feature = false);
    void saveFeature(const std::string& id, const Feature& feature);
    std::vector<std::pair<std::string, float>> query(const Feature& feature);
    // Borrowed handle; do not destroy it or use it concurrently with this Client.
    //
    // 借用句柄，不得由调用方销毁或与 Client 并发访问。
    HiFaceSessionHandle nativeHandle() const { return session_; }
    uint64_t count() const;
private:
    void prepareDetection(uint32_t max_faces, bool detailed);
    void load(HiFaceModelIdV1 id);
    void startSearch();
    HiFaceSessionHandle session_ = nullptr;
    HiFaceSearchDatabaseHandle database_ = nullptr;
    SearchOptions search_;
    bool search_enabled_ = false, search_paused_ = false, flow_active_ = false;
    bool detailed_ = false;
    uint32_t detection_max_ = 1;
    HiFaceCaptureConfigV1 flow_capture_{};
    HiFaceFlowModeV1 flow_mode_ = HIFACE_FLOW_GUIDED_CAPTURE;
    std::array<bool, 5> loaded_{};
    void stopFlow();
    bool cancelIfStale(FrameUpdate& update, const std::function<bool()>& current);
    void processCurrentFrame(const HiFaceYuv420FrameV1& frame, FrameUpdate& update,
                             const std::function<bool()>& current);
    void completeFlow(FrameUpdate& update, const std::function<bool()>& current);
};
}
