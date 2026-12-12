// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// The settings file. The original keeps its options and its memory of past games
// in DESKADV.INI (WriteProfileString / GetProfileString through MFC's CWinApp):
//   [OPTIONS]  PlaySound, PlayMusic, Difficulty, GameSpeed, Count (games won)
//   [GameData] Wyoming0, Wyoming1, ...  the last goal puzzles (1020:0000, read by 1018:e79e)
//              Hawaii0, Hawaii1, ...    the zones the last world used (1020:0380, read by 1018:eb1e)
// DeskEngine keeps a file of the same name and layout in its own settings folder,
// written and read exactly as the original does, so a world built from the same
// history is the same world.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace da {

class IniFile {
public:
    bool load(const std::string& path);         // false if missing (then empty)
    bool save(const std::string& path) const;
    // As GetProfileString: section and key ignore case; `def` when missing.
    std::string get(const std::string& section, const std::string& key, const std::string& def) const;
    int getInt(const std::string& section, const std::string& key, int def) const;   // GetProfileInt
    void set(const std::string& section, const std::string& key, const std::string& value);
    void setInt(const std::string& section, const std::string& key, int value);
private:
    struct Entry { std::string key, value; };
    struct Section { std::string name; std::vector<Entry> entries; };
    std::vector<Section> sections_;
    Section* find(const std::string& name);
    const Section* find(const std::string& name) const;
};

// One list as the original writes it: keys <name>0, <name>1, ... in [GameData], ten
// numbers to a key. Each value is "<seed>,<k>,<count>,<n1+k>,...,<nN+k>" with a
// fresh k = rand() % 255 + 1 for the whole list (1020:0000 / 1020:0380).
// `rand15` is the original's rand(): one call per list.
std::vector<std::pair<std::string, std::string>> encodeIniList(const std::string& name, const std::vector<int>& list,
                                                               int32_t seed, int rand15);
// Reads <name>0, <name>1, ... until a key is missing or starts with '0' (1018:e79e / eb1e).
std::vector<int> decodeIniList(const IniFile& ini, const std::string& name);

// The goal list's own adjustments before it is written (1020:0000): more than 10
// drops the oldest, none becomes the extra goal 0x86.
void trimGoalList(std::vector<int>& goals);

} // namespace da
