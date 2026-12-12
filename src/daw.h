// DeskEngine - a clean-room engine for the Desktop Adventures data format.
// Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// Loads a DESKTOP.DAW data file into plain C++ structures.
// The data file itself is never bundled; the player supplies their own copy.
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>
#include <array>

namespace da {

constexpr int kTileSize = 32;
constexpr int kTilePixels = kTileSize * kTileSize;
constexpr uint16_t kNoTile = 0xFFFF;

// Tile flag bits (low word = kind, high word = subtype).
enum TileFlag : uint32_t {
    TF_Transparent = 0x00000001,
    TF_Floor       = 0x00000002,
    TF_Object      = 0x00000004,
    TF_Overhead    = 0x00000010,
    TF_Weapon      = 0x00000040,
    TF_Item        = 0x00000080,
    TF_Character   = 0x00000100,
    // item subtypes
    TF_ItemKey      = 0x00010000,
    TF_ItemTool     = 0x00020000,
    TF_ItemPart     = 0x00040000,
    TF_ItemValuable = 0x00080000,
};

struct Tile {
    uint32_t flags = 0;
    std::array<uint8_t, kTilePixels> pixels{};   // 8-bit palette indices
    std::string name;                             // from TNAM, may be empty
};

enum class ZoneType : uint16_t {
    Empty = 1, BlockTop = 2, BlockBottom = 3, BlockRight = 4, BlockLeft = 5,
    TravelStart = 6, TravelEnd = 7, Room = 8, Load = 9, Goal = 10, Town = 11,
    Win = 13, Lose = 14, Obstacle = 15, Trade = 16, Find = 17, FindWeapon = 18,
};

enum class HotspotType : uint32_t {
    DropPuzzleItem = 0, NpcSpot = 1, WeaponSpot = 2, TravelTo = 3, TravelBack = 4,
    MapSpot = 5, DropItem = 6, FixedNpc = 7, ItemSpot = 8, DoorIn = 9, DoorOut = 10,
    OptionalPickup = 11, Lock = 12, Teleporter = 13,
};

struct Hotspot {
    uint32_t type = 0;
    uint16_t x = 0, y = 0;
    uint16_t enabled = 0;   // as loaded by 1010:151e: 0 for types 0/1/2/5 until the generator fills them
    int16_t arg = -1;
};

struct Monster {
    uint16_t character = 0, x = 0, y = 0;
};

struct Op {                 // one script condition or instruction
    uint16_t opcode = 0;
    std::array<int16_t, 5> args{};
    std::string text;
};

struct Action {
    std::string name;       // developer name from ANAM (editor leftover; informational only)
    std::vector<Op> conditions;
    std::vector<Op> instructions;
};

struct Zone {
    uint16_t id = 0;
    std::string name;       // developer name from ZNAM (informational only)
    uint16_t width = 0, height = 0;
    ZoneType type = ZoneType::Empty;
    std::vector<uint16_t> cells;          // width*height*3 tile ids: [floor, object, overhead]
    uint16_t auxFlag = 0;                 // first word of IZAX
    std::vector<Monster> monsters;
    std::vector<uint16_t> accepts;        // IZAX: items this zone can demand
    std::vector<uint16_t> provides;       // IZX2: items this zone can hand out
    std::vector<uint16_t> npcs;           // IZX3: characters available for trades
    std::vector<Hotspot> hotspots;
    std::vector<Action> actions;

    uint16_t tileAt(int x, int y, int layer) const {
        if (x < 0 || y < 0 || x >= width || y >= height || layer < 0 || layer > 2) return kNoTile;
        return cells[(y * width + x) * 3 + layer];
    }
};

enum class PuzzleType : int32_t { Trade = 0, Key = 1, GoalWay = 2, GoalObject = 3, Unused = -1 };

struct Puzzle {
    uint16_t id = 0;
    std::string name;
    PuzzleType type = PuzzleType::Trade;
    uint32_t itemClass = 0;     // stored but unused by the original engine
    uint16_t editorField = 0;   // stored but unused by the original engine
    std::array<std::string, 5> strings;
    uint16_t item = kNoTile;
};

struct Character {
    uint16_t id = 0;
    std::string name;
    std::vector<uint8_t> raw;   // ICHA body after the name, as stored
    uint16_t kind = 0;          // ICHA: 1 hero, 2 enemy, 4 weapon (and others)
    uint16_t movement = 0;      // ICHA: movement style for enemies (milestone 5)
    // 24 frame tile ids (-1 = none), loaded by 1010:069c. Three sets of 8:
    // set 0 standing, set 1 and 2 the two walking poses. Within a set:
    // 0 up, 1 down, 2 up-left, 3 left, 4 down-left, 5 up-right, 6 right, 7 down-right.
    // Weapons use 10/12/13/15 and 18/20/21/23 for the swing (1010:0840).
    std::array<int16_t, 24> frames{};
    int16_t weaponOrSound = -1; // CHWP value 1 (+0x38): weapons = sound number, enemies = the weapon character whose shot they fire (1018:1018)
    int16_t health = 0;         // CHWP value 2: enemy hit points
    int16_t damage = 0;         // CAUX: damage per hit
};

struct GameData {
    uint32_t version = 0;
    std::vector<uint8_t> startupImage;    // 288x288 8-bit
    std::vector<std::string> sounds;      // paths as stored; we use the file name only
    std::vector<Tile> tiles;
    std::vector<Zone> zones;
    std::vector<Puzzle> puzzles;
    std::vector<Character> characters;
    // Text from the player's DESKADV.EXE string table (map hints, Brody's lines
    // after a win), by resource id. Empty until loadExeStrings fills it.
    std::map<int, std::string> exeStrings;

    bool load(const std::string& path, std::string& error);
    // Reads the string table (RT_STRING) of the original 16-bit executable.
    bool loadExeStrings(const std::string& exePath, std::string& error);
    std::string exeString(int id) const;
    // The mouse cursors in the player's DESKADV.EXE (RT_GROUP_CURSOR by id, e.g. 0x6a),
    // as 32-bit ARGB pixels with 0 for transparent. Filled by loadExeCursors.
    struct Cursor { int hotX = 0, hotY = 0, w = 0, h = 0; std::vector<uint32_t> argb; };
    std::map<int, Cursor> exeCursors;
    // Also fills exeWaves: the EXE's own "WAVE" resources by id (102 is the joke's).
    std::map<int, std::vector<uint8_t>> exeWaves;
    bool loadExeCursors(const std::string& exePath);
};

} // namespace da
