#include "image_search.h"
#include <iomanip>
#include <sstream>

namespace hiface_linux_demo {
ImageSearchReport searchImage(Session& session, Database& database, const Image& image, const std::function<bool()>& cancelled) {
    ImageSearchReport report;
    // Check between synchronous SDK calls and discard partial results on cancellation.
    const auto stopped = [&] {
        if (!cancelled || !cancelled()) return false;
        report.cancelled = true;
        report.faces.clear();
        report.matched = 0;
        return true;
    };
    if (stopped()) return report;
    check(hiface_search_count_v1(database.handle, nullptr, nullptr, &report.library_count), "count image search library");

    // The SDK returns one status, feature slot, and aligned preview slot per face.
    std::array<HiFaceFaceV1, HIFACE_MAX_FACES> faces{};
    std::array<HiFaceStatus, HIFACE_MAX_FACES> statuses{};
    std::vector<float> features(HIFACE_MAX_FACES * HIFACE_FACE_FEATURE_DIMENSION);
    std::vector<uint8_t> previews(HIFACE_MAX_FACES * HIFACE_ALIGNED_PREVIEW_RGBA_BYTES);
    uint32_t count = 0;
    check(hiface_session_capture_faces_rgba_v1(session.handle, image.rgba.data(), image.rgba.size(), image.width, image.height,
        faces.data(), statuses.data(), features.data(), HIFACE_MAX_FACES, &count, previews.data(), previews.size()), "capture photo faces");
    if (stopped()) return report;
    require(count <= HIFACE_MAX_FACES, "SDK returned too many image faces");
    report.faces.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        if (stopped()) return report;
        const auto& face = faces[i];
        auto& result = report.faces.emplace_back();
        result.x = face.x;
        result.y = face.y;
        result.width = face.width;
        result.height = face.height;
        result.capture_status = statuses[i];
        if (result.capture_status != HIFACE_STATUS_OK) {
            result.label = accessMessage(result.capture_status);
            if (result.label.empty()) result.label = result.capture_status == HIFACE_STATUS_IMAGE_FACE_TOO_SMALL
                ? "Face too small (100px required)" : std::string("Capture failed: ") + statusName(result.capture_status);
            continue;
        }

        const auto* pixels = previews.data() + size_t(i) * HIFACE_ALIGNED_PREVIEW_RGBA_BYTES;
        result.preview = {HIFACE_ALIGNED_PREVIEW_SIDE, HIFACE_ALIGNED_PREVIEW_SIDE,
            std::vector<uint8_t>(pixels, pixels + HIFACE_ALIGNED_PREVIEW_RGBA_BYTES)};
        HiFaceSearchResultsHandle raw = nullptr;
        // Pass 0.80 explicitly to return the best match in the entire library if it meets that threshold.
        result.search_status = hiface_search_query_v1(database.handle, features.data() + i * HIFACE_FACE_FEATURE_DIMENSION,
            HIFACE_FACE_FEATURE_DIMENSION, nullptr, nullptr, 1, HIFACE_DEFAULT_VERIFICATION_THRESHOLD, &raw);
        SearchResults results(raw, hiface_search_results_destroy_v1);
        if (result.search_status != HIFACE_STATUS_OK) {
            result.label = accessMessage(result.search_status);
            if (result.label.empty()) result.label = std::string("Search failed: ") + statusName(result.search_status);
            continue;
        }
        result.matches = readResults(results.get());
        if (result.matches.empty()) {
            result.label = "Not matched";
            continue;
        }

        const auto& match = result.matches.front();
        std::ostringstream label;
        label << match.id << ", " << std::fixed << std::setprecision(2) << match.similarity;
        result.label = label.str();
        ++report.matched;
    }
    stopped();
    return report;
}
}
