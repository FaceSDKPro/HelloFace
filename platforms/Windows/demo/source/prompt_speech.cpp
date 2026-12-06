#include "prompt_speech.h"
#include "ui_language.h"
#include <windows.h>
#include <mmsystem.h>
#include <sapi.h>
#include <wrl/client.h>

namespace hiface_demo {
using Microsoft::WRL::ComPtr;
struct PromptSpeech::Impl {
    ComPtr<ISpVoice> voice;
    std::wstring last;
    bool attempted = false;
};
PromptSpeech::PromptSpeech() : impl_(std::make_unique<Impl>()) {}
PromptSpeech::~PromptSpeech() { stop(); }
void PromptSpeech::speak(const std::wstring& text) noexcept {
    if (text.empty() || text == impl_->last) return;
    try {
        if (!impl_->attempted) {
            impl_->attempted = true;
            ComPtr<ISpObjectTokenCategory> category;
            ComPtr<IEnumSpObjectTokens> tokens;
            ComPtr<ISpObjectToken> token;
            // Use an installed voice matching the selected UI language. Text
            // prompts remain available when no matching offline voice exists.
            const auto attributes = uiLanguage() == UiLanguage::Chinese
                ? L"Language=804;Vendor=Microsoft" : L"Language=409;Vendor=Microsoft";
            if (FAILED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&category))) ||
                FAILED(category->SetId(SPCAT_VOICES, FALSE)) ||
                FAILED(category->EnumTokens(attributes, nullptr, &tokens)) ||
                tokens->Next(1, &token, nullptr) != S_OK) return;
            ComPtr<ISpVoice> voice;
            if (FAILED(CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&voice))) ||
                FAILED(voice->SetVoice(token.Get()))) return;
            impl_->voice = std::move(voice);
        }
        if (impl_->voice && SUCCEEDED(impl_->voice->Speak(text.c_str(), SPF_ASYNC | SPF_PURGEBEFORESPEAK | SPF_IS_NOT_XML, nullptr)))
            impl_->last = text;
    } catch (...) { stop(); }
}
void PromptSpeech::stop() noexcept {
    if (impl_->voice) impl_->voice->Speak(nullptr, SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
    impl_->last.clear();
}
}
