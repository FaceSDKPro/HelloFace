#pragma once
#include <memory>
#include <string>

namespace hiface_demo {
// UI-apartment owner of optional installed Microsoft SAPI speech. Missing voices/audio never affect
// SDK outcomes; only the newest distinct prompt is retained, with no downloads or network fallback.
class PromptSpeech {
public:
    PromptSpeech();
    ~PromptSpeech();
    PromptSpeech(const PromptSpeech&) = delete;
    PromptSpeech& operator=(const PromptSpeech&) = delete;
    void speak(const std::wstring& text) noexcept;
    void stop() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
