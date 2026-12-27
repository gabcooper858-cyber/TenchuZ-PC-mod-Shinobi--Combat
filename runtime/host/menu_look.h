#pragma once
// The F1 menu's look: its palette (the colors this fork's menu has always had) and, in the upstream project, the disc's menu lettering and logo
// read once at startup. This copy is header-only (no CMake change) and has no disc art: art() is null, so the menu keeps the system font and no
// logo. If a real host/menu_look.h/.cpp comes with a merge of the upstream project, delete this file and use that one.
#include <cstdint>
#include <vector>

namespace menu_look {

// 0xRRGGBB
constexpr uint32_t kBg = 0x0F0F12;            // window
constexpr uint32_t kSurface = 0x1A1A1F;       // panels
constexpr uint32_t kSurface2 = 0x2B2B33;      // fields, buttons, headers
constexpr uint32_t kFocusSurface = 0x546685;  // hovered / focused / pressed
constexpr uint32_t kBorder = 0x4D4D5C;
constexpr uint32_t kText = 0xF2F0EB;
constexpr uint32_t kMuted = 0x94949E;
constexpr uint32_t kAccent = 0xF2C24D;        // gold: values, highlights
constexpr uint32_t kAccentFocus = 0xFFD76A;
constexpr uint32_t kOnAccent = 0x14110A;
constexpr uint32_t kDanger = 0xB8171F;        // problems

struct Art {
    std::vector<uint8_t> font;  // the game's menu lettering (a TTF), empty = keep the system font
    std::vector<uint8_t> logo;  // RGBA8, logoWidth x logoHeight, empty = no logo
    int logoWidth = 0, logoHeight = 0;
};

inline const Art* art() { return nullptr; }  // the disc's art, once read
inline void start() {}                        // starts reading it (nothing to read here)

}  // namespace menu_look
