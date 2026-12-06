#include "data_exchange.h"
#include "enrollment_draft.h"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <map>
#ifdef _WIN32
#include <windows.h>
#endif
namespace hiface_demo {
void GalleryListing::reset(const Gallery& database, const std::string& query, const std::string& group, const std::string& tag) {
    GalleryListing fresh;
    fresh.query_ = normalizeMetadata(query); fresh.group_ = normalizeMetadata(group); fresh.tag_ = normalizeMetadata(tag);
    fresh.total = database.count();
    if (!fresh.query_.empty()) {
        try {
            auto person = database.get(fresh.query_);
            person.feature.clear(); // Never put HF1 payloads into UI snapshots.
            fresh.people.push_back(std::move(person));
        } catch (const SdkError& error) {
            if (error.status != HIFACE_STATUS_NOT_FOUND) throw;
        }
        fresh.filtered = fresh.people.size(); fresh.next = static_cast<uint32_t>(fresh.people.size());
    } else {
        fresh.filtered = database.count(fresh.group_, fresh.tag_); fresh.more = fresh.filtered > 0;
        fresh.append(database);
    }
    *this = std::move(fresh);
}
void GalleryListing::append(const Gallery& database, const std::function<void(const std::string&)>& on_row) {
    if (!more || !query_.empty()) return;
    auto batch = database.list(next, 100, group_, tag_);
    // Commit the cursor only after rows and callbacks succeed. A retry refreshes
    // indexed rows already visited, so a partial append cannot duplicate IDs.
    //
    // 行及回调全部成功后才推进游标；失败重试会更新已索引的行，不会重复追加同一 ID。
    const auto count = database.count(group_, tag_);
    for (auto& person : batch) {
        person.feature.clear();
        // Keep an ID index across pages: repeatedly scanning all loaded rows is
        // quadratic for large libraries. Overlapping pages still update one row.
        //
        // 跨页维护 ID 索引，避免大库反复扫描；重叠分页仍只更新已有一行。
        const auto id = person.id;
        const auto found = positions_.find(id);
        if (found != positions_.end()) people[found->second] = std::move(person);
        else {
            people.push_back(std::move(person));
            try { positions_.emplace(id, people.size() - 1); }
            catch (...) { people.pop_back(); throw; }
        }
        if (on_row) on_row(id);
    }
    next += static_cast<uint32_t>(batch.size()); filtered = count;
    more = !batch.empty() && next < filtered;
}
namespace {
struct ImportStopped {};
void notifyImport(const ImportCallback& callback, const ImportProgress& progress) {
    if (callback && !callback(progress)) throw ImportStopped{};
}
void failedRow(ImportProgress& progress, size_t row, const char* reason) {
    ++progress.failed;
    if (!progress.first_failed_row || row < progress.first_failed_row) { progress.first_failed_row = row; progress.first_error = reason; }
}
// The interchange format is Android's JSON envelope, parsed without a runtime
// dependency. Bounds, escaped Unicode, duplicate keys and trailing input matter
// here because a malformed import must never silently change identity metadata.
//
// 交换格式采用 Android 的 JSON 外层结构，无额外运行时依赖；严格处理边界、Unicode 转义、重复键和尾部输入，避免损坏的导入静默改变身份元数据。
struct Json {
    // JSON node categories consumed by the bounded interchange parser.
    //
    // 有界交换格式解析器使用的 JSON 节点类别。
    enum Kind { Object, Array, String, Number, Other } kind = Other;
    std::string text;
    std::map<std::string, Json> object;
    std::vector<Json> array;
    const Json& field(const char* key) const {
        if (kind != Object || !object.count(key)) throw std::runtime_error(std::string("Missing JSON field: ") + key);
        return object.at(key);
    }
    std::string string() const { if (kind != String) throw std::runtime_error("Expected JSON string"); return text; }
    std::string optional(const char* key) const {
        const auto found = object.find(key);
        return found == object.end() || (found->second.kind == Other && found->second.text == "null") ? "" : found->second.string();
    }
    int64_t integer() const {
        if (kind != Number || text.find_first_of(".eE") != std::string::npos) throw std::runtime_error("Expected JSON integer");
        size_t end = 0; auto value = std::stoll(text, &end);
        if (end != text.size()) throw std::runtime_error("Invalid JSON integer");
        return value;
    }
};
// Bounded JSON interchange parser validating syntax, UTF-8, escapes, nesting, duplicate keys, and
// trailing input before dataset import.
//
// 导入数据集前校验语法、UTF-8、转义、嵌套、重复键及尾部输入的有界 JSON 交换格式解析器。
class JsonReader {
public:
    explicit JsonReader(std::string text, std::function<void(size_t)> progress = {})
        : text_(std::move(text)), progress_(std::move(progress)) {}
    Json read() { auto value = parse(0); space(); if (at_ != text_.size()) fail(); return value; }
private:
    std::string text_; size_t at_ = 0;
    std::function<void(size_t)> progress_;
    size_t next_checkpoint_ = 0;
    void checkpoint() {
        if (progress_ && at_ >= next_checkpoint_) { next_checkpoint_ = at_ + 65536; progress_(at_); }
    }
    [[noreturn]] void fail() const { throw std::runtime_error("Invalid dataset JSON near byte " + std::to_string(at_)); }
    void validateUtf8(const std::string& text) const {
        for (size_t i = 0; i < text.size();) {
            uint32_t point = static_cast<unsigned char>(text[i++]);
            if (point < 0x80) continue;
            unsigned following = 0; uint32_t minimum = 0;
            if (point >= 0xc2 && point <= 0xdf) { point &= 31; following = 1; minimum = 0x80; }
            else if (point >= 0xe0 && point <= 0xef) { point &= 15; following = 2; minimum = 0x800; }
            else if (point >= 0xf0 && point <= 0xf4) { point &= 7; following = 3; minimum = 0x10000; }
            else fail();
            for (unsigned j = 0; j < following; ++j) {
                if (i == text.size()) fail();
                const auto byte = static_cast<unsigned char>(text[i++]); if ((byte & 0xc0) != 0x80) fail();
                point = (point << 6) | (byte & 63);
            }
            if (point < minimum || point > 0x10ffff || (point >= 0xd800 && point <= 0xdfff)) fail();
        }
    }
    void space() { checkpoint(); while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t' || text_[at_] == '\r' || text_[at_] == '\n')) { ++at_; checkpoint(); } }
    bool take(char c) { space(); if (at_ < text_.size() && text_[at_] == c) { ++at_; return true; } return false; }
    uint32_t hex4() {
        uint32_t value = 0;
        for (int i = 0; i < 4; ++i) {
            if (at_ >= text_.size()) fail();
            const char c = text_[at_++];
            const int digit = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (digit < 0) fail(); value = value * 16 + static_cast<uint32_t>(digit);
        }
        return value;
    }
    std::string string() {
        if (!take('"')) fail();
        std::string result;
        while (at_ < text_.size()) {
            checkpoint();
            unsigned char c = text_[at_++];
            if (c == '"') { validateUtf8(result); return result; }
            if (c < 32) fail();
            if (c != '\\') { result += static_cast<char>(c); continue; }
            if (at_ >= text_.size()) fail(); c = text_[at_++];
            switch (c) {
                case '"': case '\\': case '/': result += static_cast<char>(c); break;
                case 'b': result += '\b'; break; case 'f': result += '\f'; break;
                case 'n': result += '\n'; break; case 'r': result += '\r'; break; case 't': result += '\t'; break;
                case 'u': {
                    uint32_t point = hex4();
                    if (point >= 0xd800 && point <= 0xdbff) {
                        if (at_ + 2 > text_.size() || text_.substr(at_, 2) != "\\u") fail();
                        at_ += 2; const auto low = hex4();
                        if (low < 0xdc00 || low > 0xdfff) fail();
                        point = 0x10000 + ((point - 0xd800) << 10) + low - 0xdc00;
                    } else if (point >= 0xdc00 && point <= 0xdfff) fail();
                    if (point < 0x80) result += static_cast<char>(point);
                    else if (point < 0x800) { result += static_cast<char>(0xc0 | (point >> 6)); result += static_cast<char>(0x80 | (point & 63)); }
                    else if (point < 0x10000) { result += static_cast<char>(0xe0 | (point >> 12)); result += static_cast<char>(0x80 | ((point >> 6) & 63)); result += static_cast<char>(0x80 | (point & 63)); }
                    else { result += static_cast<char>(0xf0 | (point >> 18)); result += static_cast<char>(0x80 | ((point >> 12) & 63)); result += static_cast<char>(0x80 | ((point >> 6) & 63)); result += static_cast<char>(0x80 | (point & 63)); }
                    break;
                }
                default: fail();
            }
        }
        fail();
    }
    Json parse(unsigned depth) {
        if (depth > 32) fail();
        space(); if (at_ >= text_.size()) fail();
        Json value;
        if (text_[at_] == '"') { value.kind = Json::String; value.text = string(); return value; }
        if (take('{')) {
            value.kind = Json::Object;
            if (!take('}')) do {
                auto key = string(); if (!take(':')) fail();
                if (!value.object.emplace(std::move(key), parse(depth + 1)).second) fail();
                if (take('}')) return value;
            } while (take(',')); else return value;
            fail();
        }
        if (take('[')) {
            value.kind = Json::Array;
            if (!take(']')) do { value.array.push_back(parse(depth + 1)); if (take(']')) return value; } while (take(','));
            else return value;
            fail();
        }
        const size_t begin = at_;
        while (at_ < text_.size() && text_[at_] != ',' && text_[at_] != '}' && text_[at_] != ']' && text_[at_] != ' ' && text_[at_] != '\r' && text_[at_] != '\n' && text_[at_] != '\t') { ++at_; checkpoint(); }
        value.text = text_.substr(begin, at_ - begin);
        if (value.text == "null" || value.text == "true" || value.text == "false") return value;
        // Interchange files use integer fields only; reject non-JSON spellings.
        //
        // 交换文件只使用整数字段，拒绝不符合 JSON 的数值写法。
        if (value.text.empty()) fail();
        size_t i = value.text.front() == '-' ? 1 : 0;
        if (i == value.text.size()) fail();
        if (value.text[i] == '0' && i + 1 != value.text.size()) fail();
        for (; i < value.text.size(); ++i) if (value.text[i] < '0' || value.text[i] > '9') fail();
        value.kind = Json::Number; return value;
    }
};
Json readImportJson(const std::filesystem::path& file, size_t maximum, const char* error,
        ImportProgress& progress, const ImportCallback& callback) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input || input.tellg() <= 0 || input.tellg() > static_cast<std::streamoff>(maximum))
        throw std::runtime_error(error);
    progress.total_bytes = static_cast<size_t>(input.tellg());
    notifyImport(callback, progress);
    std::string text(progress.total_bytes, '\0'); input.seekg(0);
    while (progress.bytes < text.size()) {
        const auto count = std::min<size_t>(65536, text.size() - progress.bytes);
        if (!input.read(text.data() + progress.bytes, static_cast<std::streamsize>(count)))
            throw std::runtime_error("Cannot read complete import file");
        progress.bytes += count; notifyImport(callback, progress);
    }
    if (input.peek() != std::char_traits<char>::eof()) throw std::runtime_error("Import file changed while reading");
    if (text.compare(0, 3, "\xef\xbb\xbf") == 0) text.erase(0, 3);
    progress.phase = ImportPhase::Validating; progress.bytes = 0; notifyImport(callback, progress);
    auto json = JsonReader(std::move(text), [&](size_t at) {
        progress.bytes = at; notifyImport(callback, progress);
    }).read();
    progress.bytes = progress.total_bytes;
    return json;
}
std::string escaped(const std::string& text) {
    static const char hex[] = "0123456789abcdef";
    std::string result = "\"";
    for (unsigned char c : text) {
        if (c == '"' || c == '\\') { result += '\\'; result += static_cast<char>(c); }
        else if (c < 32) { result += "\\u00"; result += hex[c >> 4]; result += hex[c & 15]; }
        else result += static_cast<char>(c);
    }
    return result + '"';
}
}
namespace {
std::vector<ImageImportEntry> imageEntries(const Json& json, ImportProgress& progress, const ImportCallback& callback) {
    const auto& entries = json.field("entries");
    if (json.field("schemaVersion").integer() != 1 || json.field("imageFormat").string() != "url" ||
        entries.kind != Json::Array || entries.array.size() > 1000 ||
        json.field("entryCount").integer() != static_cast<int64_t>(entries.array.size()))
        throw std::runtime_error("Invalid image manifest schema/count (maximum 1000 images)");
    progress.total = entries.array.size();
    std::vector<ImageImportEntry> result; result.reserve(entries.array.size());
    for (const auto& item : entries.array) {
        notifyImport(callback, progress);
        ImageImportEntry entry{item.field("faceId").string(), item.optional("group"), item.optional("tag"), item.field("imageUrl").string(), 0};
        if (item.object.count("updateTimeMillis")) entry.updated = item.field("updateTimeMillis").integer();
        EnrollmentDraft::validateMetadata(entry.id, entry.group, entry.tag);
        if (entry.updated < 0 || entry.url.size() > 8192 || entry.url.compare(0, 8, "https://") != 0 ||
            std::any_of(entry.url.begin(), entry.url.end(), [](unsigned char c) { return c <= 32 || c == 127; }))
            throw std::runtime_error("Image URLs must use HTTPS and valid metadata");
        const auto authority_end=entry.url.find_first_of("/?",8);
        const auto authority=entry.url.substr(8,authority_end==std::string::npos?std::string::npos:authority_end-8);
        if(authority.empty() || authority.find('@')!=std::string::npos || entry.url.find_first_of("\\#")!=std::string::npos)
            throw std::runtime_error("Image URLs must have a host and no credentials, backslashes or fragments");
        result.push_back(std::move(entry));
    }
    return result;
}
}
std::vector<ImageImportEntry> readImageDataset(const std::filesystem::path& file) {
    ImportProgress progress;
    return imageEntries(readImportJson(file, 4 * 1024 * 1024, "Expected an image URL manifest of at most 4 MiB", progress, {}), progress, {});
}
ImportProgress importImageDataset(Gallery& database, const std::filesystem::path& file,
        const std::function<std::string(const std::string&)>& extract, const ImportCallback& callback, const ImportSavedCallback& saved, ImportOptions options) {
    ImportProgress progress;
    try {
        const auto entries = imageEntries(readImportJson(file, 4 * 1024 * 1024,
            "Expected an image URL manifest of at most 4 MiB", progress, callback), progress, callback);
        progress.phase = ImportPhase::Saving;
        for (const auto& entry : entries) {
            if (callback && !callback(progress)) { progress.stopped = true; break; }
            if (!options.overwrite && database.contains(entry.id)) { ++progress.skipped; ++progress.processed; continue; }
            std::optional<Person> person;
            const char* image_error = nullptr;
            try {
                auto feature = extract(entry.url); decodeFeature(feature);
                person = Person{entry.id, entry.group, entry.tag, std::move(feature), entry.updated};
            } catch (const std::bad_alloc&) { throw; }
            catch (const SdkError& error) {
                if (error.status != HIFACE_STATUS_IMAGE_NO_FACE && error.status != HIFACE_STATUS_IMAGE_FACE_TOO_SMALL &&
                    error.status != HIFACE_STATUS_INVALID_ARGUMENT && error.status != HIFACE_STATUS_UNSUPPORTED_FORMAT) throw;
                image_error = uiText(u8"图片或人脸特征无效");
            } catch (const std::exception&) { image_error = uiText(u8"图片读取或提取失败"); }
            if (callback && !callback(progress)) { progress.stopped = true; break; }
            if (image_error) failedRow(progress, progress.processed + 1, image_error);
            // Database errors escape: an inaccessible/corrupt library is not a bad image to skip.
            if (person) {
                try { database.save({*person}, options.overwrite); ++progress.saved; if (saved) saved(person->id); }
                catch (const SdkError& error) {
                    if (options.overwrite || error.status != HIFACE_STATUS_ALREADY_EXISTS) throw;
                    ++progress.skipped; // Another writer inserted this ID after contains().
                }
            }
            ++progress.processed;
        }
    } catch (const ImportStopped&) { progress.stopped = true; }
    progress.phase = ImportPhase::Finished;
    if (callback) callback(progress);
    return progress;
}
ImportProgress importDataset(Gallery& database, const std::filesystem::path& file,
        const ImportCallback& callback, const ImportSavedCallback& saved, ImportOptions options) {
    ImportProgress progress;
    try {
        const auto json = readImportJson(file, 64 * 1024 * 1024, "Expected a dataset JSON file of at most 64 MiB", progress, callback);
        if (json.field("schemaVersion").integer() != 1 || json.field("featureFormat").string() != "HF1"
            || json.field("featureSpaceId").string() != HIFACE_FEATURE_SPACE_ID) throw std::runtime_error("Dataset schema or feature space does not match this SDK");
        const auto& entries = json.field("entries");
        if (entries.kind != Json::Array || entries.array.size() > HIFACE_SEARCH_MAX_ENTRIES
            || json.field("entryCount").integer() != static_cast<int64_t>(entries.array.size())) throw std::runtime_error("Invalid dataset entry count");
        progress.total = entries.array.size(); progress.phase = ImportPhase::Saving;
        constexpr size_t batch_size = 256;
        std::vector<Person> batch;
        std::vector<size_t> rows; batch.reserve(batch_size); rows.reserve(batch_size);
        bool stop_requested = false;
        const auto emit = [&] { if (callback && !callback(progress)) stop_requested = true; return !stop_requested; };
        // Core validates and atomically writes a batch. Isolate only malformed/duplicate
        // rows after an atomic rejection; authorization, I/O, BUSY and capacity errors escape.
        // This avoids a second licensed decode call for every valid HF1 row.
        //
        // Core 校验并原子写批次；仅在整批拒绝后拆分坏行或重复 ID，授权、I/O、BUSY、容量错误直接上报。
        // 正常 HF1 不再逐条重复调用有授权门禁的解码接口。
        std::function<void(size_t,size_t)> save_range = [&](size_t first, size_t last) {
            try {
                if (!first && last == batch.size()) database.save(batch, options.overwrite);
                else database.save(std::vector<Person>(batch.begin() + first, batch.begin() + last), options.overwrite);
            } catch (const SdkError& error) {
                if (error.status != HIFACE_STATUS_INVALID_ARGUMENT && (options.overwrite || error.status != HIFACE_STATUS_ALREADY_EXISTS)) throw;
                if (last - first == 1) {
                    if (error.status == HIFACE_STATUS_ALREADY_EXISTS) ++progress.skipped;
                    else failedRow(progress, rows[first], uiText(u8"HF1 特征无效"));
                    emit();
                } else {
                    const auto middle = first + (last - first) / 2;
                    save_range(first, middle); save_range(middle, last);
                }
                return;
            }
            progress.saved += last - first;
            if (saved) for (size_t i = first; i < last; ++i) saved(batch[i].id);
            // Report each committed subrange: a later fatal error must not hide earlier saves.
            emit();
        };
        auto commit = [&] {
            if (!batch.empty()) { save_range(0, batch.size()); batch.clear(); rows.clear(); }
        };
        for (const auto& entry : entries.array) {
            // A stop flushes only the already validated tail batch; unread entries are untouched.
            //
            // 停止仅提交已经验证的尾批，尚未读取的条目保持不变。
            if (!emit()) { commit(); progress.stopped = true; break; }
            std::optional<Person> person;
            try {
                person = Person{entry.field("faceId").string(), entry.optional("group"), entry.optional("tag"), entry.field("feature").string(), 0};
                if (entry.object.count("updateTimeMillis")) person->updated = entry.field("updateTimeMillis").integer();
                EnrollmentDraft::validateMetadata(person->id, person->group, person->tag);
                if (person->updated < 0) throw std::runtime_error("Invalid update time");
                if (person->feature.size() != HIFACE_FEATURE_TEXT_LENGTH) {
                    failedRow(progress, progress.processed + 1, uiText(u8"HF1 特征长度不符")); person.reset();
                }
            } catch (const std::bad_alloc&) { throw; }
            catch (const std::exception&) { failedRow(progress, progress.processed + 1, uiText(u8"人员资料无效")); person.reset(); }
            if (person) {
                if (!options.overwrite && database.contains(person->id)) ++progress.skipped;
                else { batch.push_back(std::move(*person)); rows.push_back(progress.processed + 1); }
            }
            ++progress.processed;
            if (batch.size() == batch_size) commit();
        }
        commit();
    } catch (const ImportStopped&) { progress.stopped = true; }
    progress.phase = ImportPhase::Finished;
    if (callback) callback(progress); return progress;
}
size_t exportDataset(const Gallery& database, const std::filesystem::path& file, const std::string& group, const std::string& tag) {
    auto temporary = file; temporary += ".tmp-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count());
    // Remove the sibling temporary export file if writing or final destination replacement does not
    // consume it.
    //
    // 若写入或最终目标替换未消耗临时文件，清理同目录导出临时文件。
    struct Cleanup { std::filesystem::path path; ~Cleanup() { std::error_code ignored; std::filesystem::remove(path, ignored); } } cleanup{temporary};
    const auto total = database.count(group, tag);
    std::ofstream output(temporary, std::ios::binary);
    if (!output) throw std::runtime_error("Cannot create JSON export");
    output << "{\"schemaVersion\":1,\"featureFormat\":\"HF1\",\"featureSpaceId\":" << escaped(HIFACE_FEATURE_SPACE_ID)
        << ",\"entryCount\":" << total << ",\"entries\":[";
    size_t written = 0;
    for (uint32_t offset = 0;;) {
        const auto page = database.list(offset, 1000, group, tag, true);
        if (page.empty()) break;
        for (const auto& person : page) {
            if (written++) output << ',';
            output << "{\"faceId\":" << escaped(person.id) << ",\"group\":" << escaped(person.group) << ",\"tag\":" << escaped(person.tag)
                << ",\"feature\":" << escaped(person.feature) << ",\"updateTimeMillis\":" << person.updated << '}';
        }
        offset += static_cast<uint32_t>(page.size());
    }
    if (written != total) throw std::runtime_error("Gallery changed during export; retry when other writers are idle");
    output << "]}\n"; output.close(); if (!output) throw std::runtime_error("Cannot finish JSON export");
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) throw std::runtime_error("Cannot commit JSON export");
#else
    std::filesystem::rename(temporary, file);
#endif
    return written;
}
}
