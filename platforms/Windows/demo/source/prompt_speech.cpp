#include "prompt_speech.h"
#include <windows.h>
#include <mmsystem.h>
#include <sapi.h>
#include <wrl/client.h>
#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <vector>

namespace hiface_demo {
namespace {
using Microsoft::WRL::ComPtr;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

struct VoiceChoice {
    int rank;
    ComPtr<ISpObjectToken> token;
};

void collectVoices(const wchar_t* category_id, std::uint16_t preferred, std::vector<VoiceChoice>& choices) {
    ComPtr<ISpObjectTokenCategory> category;
    ComPtr<IEnumSpObjectTokens> tokens;
    if (FAILED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&category))) ||
        FAILED(category->SetId(category_id, FALSE)) || FAILED(category->EnumTokens(nullptr, nullptr, &tokens))) return;
    ComPtr<ISpObjectToken> token;
    while (tokens->Next(1, token.ReleaseAndGetAddressOf(), nullptr) == S_OK) {
        ComPtr<ISpDataKey> attributes;
        wchar_t* languages = nullptr;
        if (FAILED(token->OpenKey(L"Attributes", &attributes)) ||
            FAILED(attributes->GetStringValue(L"Language", &languages))) continue;
        const int rank = voiceLanguageRank(languages, preferred);
        CoTaskMemFree(languages);
        if (rank) choices.push_back({rank, token});
    }
}

class InstalledSpeech {
public:
    bool select() {
        if (selected_) return true;
        if (!voice_ && FAILED(CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&voice_)))) return false;
        if (choices_.empty()) {
            const auto preferred = preferredSpeechLanguage(uiLanguage(), GetUserDefaultUILanguage());
            collectVoices(SPCAT_VOICES, preferred, choices_);
            collectVoices(L"HKEY_LOCAL_MACHINE\\SOFTWARE\\Microsoft\\Speech_OneCore\\Voices", preferred, choices_);
            std::stable_sort(choices_.begin(), choices_.end(), [](const VoiceChoice& a, const VoiceChoice& b) {
                return a.rank > b.rank;
            });
        }
        while (index_ < choices_.size()) {
            if (SUCCEEDED(voice_->SetVoice(choices_[index_].token.Get()))) {
                selected_ = true;
                return true;
            }
            ++index_;
        }
        reset();
        return false;
    }

    HRESULT speak(const std::wstring& text) {
        return voice_->Speak(text.c_str(), SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML, nullptr);
    }

    HRESULT completion() const {
        const HRESULT done = voice_->WaitUntilDone(0);
        if (done != S_OK) return done;
        SPVOICESTATUS status{};
        return SUCCEEDED(voice_->GetStatus(&status, nullptr)) ? status.hrLastResult : S_OK;
    }

    void stop() {
        if (voice_) voice_->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
    }

    bool skipFailedVoice() {
        stop();
        selected_ = false;
        if (++index_ < choices_.size()) return true;
        reset();
        return false;
    }

private:
    void reset() {
        voice_.Reset();
        choices_.clear();
        index_ = 0;
        selected_ = false;
    }
    ComPtr<ISpVoice> voice_;
    std::vector<VoiceChoice> choices_;
    size_t index_ = 0;
    bool selected_ = false;
};
}

struct PromptSpeech::Impl {
    struct Utterance {
        std::wstring text;
        std::uint32_t step;
    };
    std::mutex mutex;
    std::condition_variable changed;
    std::shared_ptr<const Utterance> wanted;
    bool closing = false;
    std::thread worker;

    void run() {
        struct Apartment {
            bool ready = false;
            ~Apartment() { if (ready) CoUninitialize(); }
        } apartment;
        InstalledSpeech output;
        std::shared_ptr<const Utterance> current;
        bool playing = false;
        auto next = Clock::time_point::max();
        std::unique_lock<std::mutex> lock(mutex);
        while (!closing) {
            auto newRequest = [&] { return closing || wanted != current; };
            if (next == Clock::time_point::max()) changed.wait(lock, newRequest);
            else changed.wait_until(lock, next, newRequest);
            if (closing) break;
            const bool check_completion = wanted == current && playing;
            current = wanted;
            lock.unlock();
            next = Clock::time_point::max();
            if (!current) {
                output.stop();
                playing = false;
            } else {
                HRESULT status = S_OK;
                if (check_completion) {
                    status = output.completion();
                    playing = status == S_FALSE;
                } else {
                    if (!apartment.ready) apartment.ready = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
                    bool available = false;
                    try { available = apartment.ready && output.select(); }
                    catch (const std::bad_alloc&) { output = InstalledSpeech{}; }
                    // Opening a voice can take time. Drop a prompt canceled or replaced during that work.
                    lock.lock();
                    const bool stale = newRequest();
                    lock.unlock();
                    playing = false;
                    if (available && !stale) {
                        status = output.speak(current->text);
                        playing = SUCCEEDED(status);
                    } else if (!stale) next = Clock::now() + 3s;
                }
                if (FAILED(status)) next = output.skipFailedVoice() ? Clock::now() : Clock::now() + 3s;
                if (playing) next = Clock::now() + 150ms;
            }
            lock.lock();
        }
        lock.unlock();
        output.stop();
    }
};

PromptSpeech::PromptSpeech() : impl_(std::make_unique<Impl>()) {}
PromptSpeech::~PromptSpeech() {
    {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        impl_->closing = true;
    }
    impl_->changed.notify_one();
    if (impl_->worker.joinable()) impl_->worker.join();
}
void PromptSpeech::speak(const std::wstring& text, std::uint32_t step) noexcept {
    if (text.empty()) return;
    try {
        std::lock_guard<std::mutex> lock(impl_->mutex);
        if (impl_->wanted && impl_->wanted->text == text && impl_->wanted->step == step) return;
        if (!impl_->worker.joinable()) impl_->worker = std::thread([this] {
            try { impl_->run(); } catch (...) { /* Speech is optional during a camera flow. */ }
        });
        impl_->wanted = std::make_shared<const Impl::Utterance>(Impl::Utterance{text, step});
        impl_->changed.notify_one();
    } catch (...) { /* Keep the visual prompt available when resources are exhausted. */ }
}
void PromptSpeech::stop() noexcept {
    std::lock_guard<std::mutex> lock(impl_->mutex);
    if (!impl_->wanted) return;
    impl_->wanted.reset();
    impl_->changed.notify_one();
}
}
