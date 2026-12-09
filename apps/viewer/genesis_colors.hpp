#pragma once

#include <cstdint>
#include <iterator>
#include <string_view>

namespace ase::viewer::genesis_colors {

inline std::uint32_t ground(std::string_view g) {
    if (g == "water") return 0x6FA3D2;
    if (g == "forest") return 0x5D8A55;
    if (g == "rock") return 0xA19F98;
    if (g == "bush") return 0x93AE63;
    if (g == "bare") return 0xCDB98F;
    return 0xB3CC8F;
}

inline std::uint32_t matter(std::string_view m) {
    if (m == "wood") return 0x8A5A2E;
    if (m == "stone") return 0x6E727A;
    if (m == "earth") return 0xA4703F;
    if (m == "leaves") return 0x4E9A3A;
    if (m == "fiber") return 0xD9BF6A;
    if (m == "food") return 0xD4544C;
    return 0xA57C5B;
}

inline std::uint32_t person(std::int32_t id) {
    static constexpr std::uint32_t k[] = {0x2563EB, 0xDB2777, 0x059669, 0xD97706, 0x7C3AED,
                                          0x0891B2, 0xDC2626, 0x65A30D, 0xC026D3, 0x475569};
    return k[static_cast<std::size_t>(id < 0 ? 0 : id) % std::size(k)];
}

}  // namespace ase::viewer::genesis_colors
