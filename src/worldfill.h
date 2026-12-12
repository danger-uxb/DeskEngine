// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// World generation, part 3: filling the laid-out map with real zones.
// A faithful port of the original engine's zone, puzzle and item selection,
// so that one seed produces the same world as the original, screen for screen.
#pragma once
#include <array>
#include <cstdint>
#include <vector>
#include "daw.h"
#include "worldgen.h"

namespace da {

// One map cell of a generated world (the original's 22-byte world record).
struct WorldCell {
    int16_t zone = -1;          // zone id, -1 = nothing here
    int16_t type = -1;          // role this zone plays (a ZoneType value)
    int16_t step = -1;          // puzzle step solved here, -1 = none
    int16_t needsItem = -1;     // item this screen asks for
    int16_t givesItem = -1;     // item this screen hands out
    int16_t npc = -1;           // character who trades here
};

// Mutable hotspot state; generation fills in hotspot arguments
// (which item or character appears where).
using HotspotState = std::vector<std::vector<Hotspot>>;   // [zone][hotspot]

struct World {
    // Tile id at (x, y, layer) of a zone as it looks in this world.
    uint16_t tileAt(const GameData& d, int zone, int x, int y, int layer) const;

    WorldLayout layout;
    std::array<WorldCell, 100> cells{};
    HotspotState hotspots;          // per-zone hotspots after generation
    std::vector<std::vector<uint16_t>> zoneTiles;   // per-zone tiles with items placed; empty = unchanged
    std::vector<int> chain;         // puzzle id per step; chain.back() is the goal puzzle
    int goal = -1;                  // goal puzzle id
    int goalItem = -1;
    int startX = 0, startY = 0;
    int par = 0;                    // doc +0x48: 2 x (blockades + tunnels) + puzzles; the score's pace
    uint32_t seed = 0;              // seed that produced this world
    uint32_t randState = 0;         // rand() state after generating (1020:06ca); the INI writers go on from it
    int attempts = 0;               // seeds tried before one succeeded
    bool ok = false;
};

// State that the original keeps between worlds within one session.
struct GenSession {
    std::vector<int> recentGoals;   // goal puzzles of recent games (kept to 10)
    int gamesWon = 0;               // the original's win count; unlocks the extra goal at 10
    int forcedGoal = -1;            // a specific goal puzzle, -1 = random
    int flagC40 = 0;                // carried over between worlds, as in the original
    // Zones the previous world used (the INI's [GameData] Hawaii lists, read by
    // 1018:eb1e): a random-goal world avoids them, as the original does.
    std::vector<int> priorZones;
    // Out: the zones this world used that aren't plain screens (1020:06ca), the
    // list the original writes back for the next world (1020:0380).
    std::vector<int> lastZones;
};

// Draws the items a zone's hotspots hold into its object layer (1020:07ae),
// only where that spot is empty.
void placeHotspotTiles(const GameData& data, World& world, int zone);

// One attempt with one seed, exactly as the original's generator (1010:8524).
// Returns false if this seed doesn't produce a valid world, as the original
// sometimes does; the game then simply tries another seed.
bool generateWorldOnce(const GameData& data, uint32_t seed, WorldSize size,
                       GenSession& session, World& out, MsRand& rng);

// Keeps trying seeds until one works. The original draws a fresh seed from the
// clock and cursor; this uses a deterministic sequence so seeds are repeatable.
World generateWorld(const GameData& data, uint32_t seed, WorldSize size, GenSession& session);

} // namespace da
