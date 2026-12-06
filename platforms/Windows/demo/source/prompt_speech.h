#pragma once
#include "ui_language.h"
#include <memory>
#include <string>

namespace hiface_demo {
// A SAPI token may advertise several hexadecimal LANGIDs separated by semicolons.
inline int voiceLanguageRank(const wchar_t* languages, std::uint16_t preferred) noexcept {
    int rank = 0;
    while (languages && *languages) {
        const wchar_t* separator = std::wcschr(languages, L';');
        wchar_t* end = nullptr;
        const auto id = std::wcstoul(languages, &end, 16);
        if (end != languages) {
            while (*end == L' ' || *end == L'\t') ++end;
            if ((*end == 0 || end == separator) && id > 0 && id <= 0xffff) {
                if (id == preferred) return 2;
                if (primaryWindowsLanguage(static_cast<std::uint16_t>(id)) == primaryWindowsLanguage(preferred)) rank = 1;
            }
        }
        languages = separator ? separator + 1 : nullptr;
    }
    return rank;
}

// The worker owns SAPI. A new prompt replaces the previous utterance.
class PromptSpeech {
public:
    PromptSpeech();
    ~PromptSpeech();
    PromptSpeech(const PromptSpeech&) = delete;
    PromptSpeech& operator=(const PromptSpeech&) = delete;
    void speak(const std::wstring& text, std::uint32_t step = 0) noexcept;
    void stop() noexcept;
private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
}
