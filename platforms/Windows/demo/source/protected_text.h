#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <type_traits>

namespace hiface_demo::protection {

// Encode internal literals at compile time and retain a runtime decoder with
// state dispatch. This raises static-analysis cost; it is not data encryption.
template <typename Character, std::size_t Size, std::uint32_t Seed>
class ProtectedText {
public:
    constexpr explicit ProtectedText(const Character (&text)[Size]) : bytes_{} {
        for (std::size_t index = 0; index < Size; ++index) {
            bytes_[index] = static_cast<std::make_unsigned_t<Character>>(text[index]) ^ mask(index);
        }
    }

#if defined(_MSC_VER)
    __declspec(noinline)
#else
    __attribute__((noinline))
#endif
    std::basic_string<Character> reveal() const {
        std::basic_string<Character> result(Size - 1, Character{});
        const volatile std::uint32_t* encoded = bytes_.data();
        volatile std::uint32_t discriminator = Seed | 1u;
        std::uint32_t state = discriminator ^ 0x51e3u;
        std::size_t index = 0;
        for (;;) {
            switch (state ^ discriminator) {
                case 0x51e3u:
                    index = 0;
                    state = discriminator ^ 0x9c47u;
                    break;
                case 0x9c47u:
                    if (index == Size - 1) {
                        state = discriminator ^ 0x2ab9u;
                    } else {
                        result[index] = static_cast<Character>(encoded[index] ^ mask(index));
                        state = discriminator ^ 0x71d5u;
                    }
                    break;
                case 0x71d5u:
                    ++index;
                    state = discriminator ^ 0x9c47u;
                    break;
                case 0x2ab9u:
                    return result;
                default:
                    // Fail closed if memory corruption changes the dispatch state.
                    return {};
            }
        }
    }

private:
    static constexpr std::uint32_t mask(std::size_t index) {
        const auto mixed = Seed ^ (0x9e3779b9u * static_cast<std::uint32_t>(index + 1));
        return ((mixed << 13) | (mixed >> 19)) ^ 0xa5d24e73u;
    }
    std::array<std::uint32_t, Size> bytes_;
};

template <std::uint32_t Seed, typename Character, std::size_t Size>
constexpr auto protect(const Character (&text)[Size]) {
    return ProtectedText<Character, Size, Seed>(text);
}

}  // namespace hiface_demo::protection

#define HIFACE_DEMO_TEXT(value) [] { \
    static constexpr auto encoded = ::hiface_demo::protection::protect< \
        0x62c731d9u ^ (static_cast<std::uint32_t>(__LINE__) * 0x45d9f3bu)>(value); \
    return encoded.reveal(); \
}()
