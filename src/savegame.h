// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// Saved worlds in the original's own .WLD format, so DeskEngine opens the
// original's saves and the original opens DeskEngine's. Port of the original's
// File > Save World (1010:c3aa, zones by 1020:0a22 / 1010:2108) and Open
// (1010:cb72, zones by 1020:0af0). Little-endian words throughout:
//
//   "INDYSAV44"                    9 bytes
//   seed                           4  the generator's seed (doc +0x1ac)
//   n, puzzle[n]                   the puzzle chain; the last is the goal
//   100 world cells, row by row    9 words each: visited, used, solved, zone,
//                                  step, needs, gives, npc, type
//   for each cell with a zone:     row, column, then the zone record:
//     zone, flag                   flag = the cell has been visited
//     [flag] counter, dice, door x, door y, then `width` rows of the 18 x 18
//            x 3 tile grid (108 bytes a row)
//     zone visited, hotspot count, (enabled, argument) per hotspot
//     [flag] monster count, 16 words per monster; action count, switched-off
//            word per action
//     ...then the zone record of every room behind a door (hotspot type 9), with
//     the same flag
//   -1, -1
//   inventory count, tile per item
//   zone, map x, map y, weapon character (-1 none), hero x and y in pixels
//   health damage, health level, difficulty
//   start minus now in seconds (4 bytes; the original's sign), par
//   count and sum of the difficulty log (the score's), restored as the average
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include "play.h"

namespace da {

class SaveGame {
public:
    // The original refuses to save during its start-up, the map, a transition,
    // after the game is over, or at the moment of death (1010:c3d4). `now` is the
    // clock in seconds.
    static bool canSave(const Play& p);
    static std::vector<uint8_t> save(const Play& p, int64_t now);
    // Rebuilds the world and the game from a file. The game stands where it was
    // saved; FLOURISH plays as the original's 1020:0ed0 does.
    static std::unique_ptr<Play> load(const GameData& data, const std::vector<uint8_t>& file, int64_t now,
                                      std::string& error);
};

} // namespace da
