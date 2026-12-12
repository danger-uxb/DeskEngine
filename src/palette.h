// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
#pragma once
#include <array>
#include <cstdint>
#include <string>

namespace da {

struct Rgb { uint8_t r = 0, g = 0, b = 0; };
using Palette = std::array<Rgb, 256>;

// Reads the 256-colour palette from the player's own copy of the original
// game executable (16-bit Windows NE file). The palette is a table of
// 256 Windows RGBQUAD entries (blue, green, red, 0) at offset 0x16 of the
// program's automatic data segment.
bool loadPaletteFromExe(const std::string& exePath, Palette& out, std::string& error);

// Palette cycling (1018:8e40), called once per game tick in the walking, standing,
// attacking and item-shown states. After `calls` calls: entries 160-167, 224-228
// and 229-237 each turn one place up per call (the last colour moves to the
// first); on every second call 238-243 turn one place down and 244/245 swap.
void cyclePalette(const Palette& base, uint32_t calls, Palette& out);
// True for the palette entries cycling touches.
inline bool cyclingIndex(int i) { return i >= 160 && i <= 167 ? true : i >= 224 && i <= 245; }

} // namespace da
