// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// The original's script interpreter: 1010:2910 checks each action's conditions
// for an event and 1010:2eb6 runs the instructions of those that pass.
//
// The logic runs at once, as in the original, which blocks the game until a
// script is done. What the player would see on the way (frames drawn, waits,
// speech) is recorded for playback, so animations play out afterwards with the
// game paused until they finish.
#include "play.h"
#include <algorithm>

namespace da {

namespace {
constexpr int kGrid = 18;
inline int gi(int x, int y, int layer) { return (y * kGrid + x) * 3 + layer; }
}

// 1010:2910. Returns the instructions' flags, or-ed together:
//   1 a sound played   2 speech   4 hero moved   8 an item is on show (state 9)
//   0x10 hotspots changed   0x20 tiles changed   0x40 monsters changed
//   0x80 view redrawn   0x100 hero shown/hidden   0x200 game won or lost
//   0x400 inventory changed   0x800 hero sent to another zone
uint32_t Play::runEvent(int event, int x, int y, int dx, int dy) {
    if (zone_ < 0) return 0;
    const Zone& zn = data_.zones[zone_];
    if (zn.actions.empty()) return 0;
    const int z = zone_;                       // the original keeps the zone it started with
    const bool outer = !scripting_;
    if (outer) beginScript();
    uint32_t flags = 0;
    for (size_t a = 0; a < zn.actions.size(); ++a) {
        if (over_ != 0) break;                 // doc +0x4e: game won or lost
        if (zs_[z].actionOff[a] == 1) continue;
        bool ok = true;
        for (const Op& c : zn.actions[a].conditions)
            if (!condition(c, event, x, y, dx, dy)) { ok = false; break; }
        if (ok && zs_[z].actionOff[a] == 0) {
            const int saved = zone_;
            zone_ = z;
            flags |= instructions(int(a));
            zone_ = saved;
        }
    }
    if (outer) endScript();
    return flags;
}

bool Play::condition(const Op& c, int event, int x, int y, int dx, int dy) {
    const auto& a = c.args;
    const WorldCell& cell = world_.cells[mapY_ * 10 + mapX_];
    const CellState& cs = cells_[mapY_ * 10 + mapX_];
    const ZoneState& s = zs_[zone_];
    switch (c.opcode) {
        case 0:  return false;             // hero at a cell by mouse: needs a mouse walk in progress
        case 1:  return event == EvWalkOn && a[0] == x && a[1] == y && grid(gi(x, y, 0)) == a[2];
        case 2:  return event == EvBump && a[0] - dx == x && a[1] - dy == y &&
                        grid(gi(x + dx, y + dy, 1)) == a[2];
        case 3: {
            if (!(event == EvUseItem && a[0] == x && a[1] == y && grid((y * kGrid + x) * 3 + a[2]) == a[3])) return false;
            const int item = a[4] == -1 ? cell.needsItem : a[4];
            if (item < 0) return true;
            return item == usedItem_;
        }
        case 4: {
            if (event != EvSetUp || s.visited) return false;
            bool onMap = false;                                                 // 1020:08c0
            for (auto& wc : world_.cells) if (wc.zone == zone_) onMap = true;
            if (!onMap) return true;
            return !cs.visited;
        }
        case 5:  return event == EvSetUp;
        case 6:  return s.counter == a[0];
        case 8:  return won_ == -1;
        case 9:  return won_ == 1;
        case 10: {
            const int item = a[0] == -1 ? cell.givesItem : a[0];
            if (item < 0) return false;
            for (int t : inv_) if (t == item) return true;
            return false;
        }
        case 11: return s.dice >= 0;
        case 12: return a[0] < s.dice;
        case 13: return a[0] == s.dice;
        case 14: return a[0] > s.dice;
        case 15: return cs.solved;
        case 16: return event == EvArrived;
        case 17:
            // The original allows a[0] == count and reads one entry past the list.
            if (a[0] < 0 || a[0] >= int(s.mon.size())) return false;
            return s.mon[a[0]].character == -1;
        case 18: {
            for (const MonsterState& m : s.mon) if (m.character >= 0) return false;
            return true;
        }
        case 19: return grid((a[2] * kGrid + a[1]) * 3 + a[3]) == a[0];
        case 20: return cell.needsItem == a[0];
        case 21: return world_.goalItem == a[0];
        case 22: return (0x191 - 100 * health98_ - health96_) < a[0];
        default: return true;              // unknown conditions pass
    }
}

// The item name a speech line's ¢ stands for: this cell's required item, with
// "a" turned into "an" before a vowel (1010:2eb6 case 5).
std::string Play::substitute(const std::string& text) const {
    const size_t at = text.find('\xA2');
    if (at == std::string::npos) return text;
    const int item = world_.cells[mapY_ * 10 + mapX_].needsItem;
    if (item < 0 || item >= int(data_.tiles.size())) return text;
    std::string out = text;
    std::string name = data_.tiles[item].name;
    char first = name.empty() ? 0 : name[0];
    if (first >= 'a' && first <= 'z') first = char(first - 32);
    if ((first == 'A' || first == 'E' || first == 'I' || first == 'O' || first == 'U') && at >= 2) {
        const char before = out[at - 2];
        if (before == 'A' || before == 'a') { out[at - 1] = 'n'; name = " " + name; }
    }
    out.replace(at, 1, name);
    return out;
}

uint32_t Play::instructions(int action) {                                      // 1010:2eb6
    const Zone& zn = data_.zones[zone_];
    ZoneState& s = zs_[zone_];
    const Action& act = zn.actions[action];
    uint32_t flags = 0;
    bool switchOff = false;
    for (const Op& op : act.instructions) {
        const auto& a = op.args;
        switch (op.opcode) {
            case 0: setGrid(gi(a[0], a[1], a[2]), a[3]); flags |= 0x20; break;
            case 1: {
                const int v = grid(gi(a[0], a[1], a[2]));
                setGrid(gi(a[0], a[1], a[2]), -1);
                setGrid(gi(a[3], a[4], a[2]), v);
                flags |= 0x20;
                break;
            }
            case 2: setGrid(gi(a[0], a[1], a[2]), -1); flags |= 0x20; break;
            case 3:
                if (a[0] >= 0 && a[0] < int(hs().size())) hs()[a[0]].enabled = 1;
                flags |= 0x10;
                break;
            case 4:
                if (a[0] >= 0 && a[0] < int(hs().size())) { hs()[a[0]].enabled = 0; flags |= 0x10; }
                break;
            case 5: case 28:
                if (over_ == 0) {
                    if (!headless) {
                        ShowStep st; st.kind = ShowStep::Speech; st.text = substitute(op.text);
                        if (op.opcode == 28) { st.x = a[0]; st.y = a[1]; }
                        show_.push_back(st);
                    }
                    flags |= 2;
                }
                break;
            case 6:
                if (!headless && a[0] > 0) { ShowStep st; st.kind = ShowStep::Wait; st.ms = a[0] * 100; show_.push_back(st); }
                break;
            case 9: s.counter = a[0]; break;
            case 10: s.counter = int16_t(s.counter + a[0]); break;
            case 11:
                sound(a[0], true);                                              // played from the timeline below
                if (!headless) { ShowStep st; st.kind = ShowStep::Sound; st.ms = a[0]; show_.push_back(st); }
                flags |= 1;
                break;
            case 12: present(); flags |= 0x80; break;
            case 13: if (a[0] != 0) s.dice = int16_t(rng_.next() % a[0] + 1); break;
            case 14: case 15:
                heroHidden_ = op.opcode == 14;
                renderCell(hx_, hy_);
                flags |= 0x100;
                break;
            case 16:
                if (a[2] >= 0 && a[2] < int(data_.tiles.size()) && a[0] >= 0 && a[1] >= 0 && a[0] < kGrid && a[1] < kGrid) {
                    back_.overlay[a[1] * kGrid + a[0]] = a[2];
                    flags |= 0x20;
                }
                break;
            case 17: renderCell(a[0], a[1]); renderCell(hx_, hy_); break;
            case 18:
                renderCell(hx_, hy_);
                hx_ = a[0]; hy_ = a[1];
                if (!arrivalPass_) renderCell(hx_, hy_);
                camera();
                flags |= 4;
                if (arrivalPass_) return flags;   // view +0x44: the action stops here
                break;
            case 19: {
                const int x0 = std::min(a[0], a[2]), x1 = std::max(a[0], a[2]);
                const int y0 = std::min(a[1], a[3]), y1 = std::max(a[1], a[3]);
                for (int yy = y0; yy <= y1; ++yy) for (int xx = x0; xx <= x1; ++xx) renderCell(xx, yy);
                renderCell(hx_, hy_);
                break;
            }
            case 20: renderAll(); break;
            case 21: switchOff = true; break;
            case 22: case 23:
                if (a[0] >= 0 && a[0] < int(s.mon.size())) { s.mon[a[0]].on = op.opcode == 22; flags |= 0x40; }
                break;
            case 24:
                for (auto& m : s.mon) { m.on = 1; flags |= 0x40; }
                break;
            case 25:
                for (auto& m : s.mon) m.on = 0;
                flags |= 0x40;
                break;
            case 26: {                                                          // walk the hero cell by cell
                int cx = a[0], cy = a[1];
                for (int guard = 0; guard < 64; ++guard) {
                    flags |= 4;
                    if (cx == a[2] && cy == a[3]) break;
                    if (cy != a[3]) { cy += a[3] < cy ? -1 : 1; hy_ = cy; }
                    if (cx != a[2]) { cx += a[2] < cx ? -1 : 1; hx_ = cx; }
                    camera();
                    present();
                    if (!headless && a[4] > 0) { ShowStep st; st.kind = ShowStep::Wait; st.ms = a[4] * 100; show_.push_back(st); }
                }
                present();
                break;
            }
            case 27: over_ = 1; flags |= 0x200; break;
            case 29: if (a[0] >= 0) { addItem(a[0]); flags |= 0x400; } break;
            case 30: {
                const int item = a[0] < 0 ? world_.cells[mapY_ * 10 + mapX_].givesItem : a[0];
                if (item < 0) break;
                showItem_ = item; showX_ = a[1]; showY_ = a[2]; showHotspot_ = -1; blink_ = 0;
                state_ = GameState::ItemShown;
                flags |= 8;
                break;
            }
            case 31: over_ = -1; flags |= 0x200; break;
            case 32: {
                const int item = a[0] < 0 ? world_.cells[mapY_ * 10 + mapX_].needsItem : a[0];
                if (item >= 0) { removeItem(item); flags |= 0x400; }
                break;
            }
            case 33: {
                CellState& cs = cells_[mapY_ * 10 + mapX_];
                cs.used = true; cs.solved = true;
                break;
            }
            case 34: hx_ = a[1]; hy_ = a[2]; pendingZone_ = a[0]; flags |= 0x800; break;
            case 35: flags |= 1; break;
            default: break;
        }
    }
    if (switchOff) s.actionOff[action] = 1;
    return flags;
}

// ---------------------------------------------------------------- playback

void Play::renderCell(int x, int y) {                                           // 1010:e934
    if (x < 0 || y < 0 || x >= kGrid || y >= kGrid) return;
    for (int l = 0; l < 3; ++l) back_.layers[gi(x, y, l)] = zs_[zone_].grid[gi(x, y, l)];
    back_.overlay[y * kGrid + x] = -1;
}

void Play::renderAll() {                                                        // 1010:eb1c
    back_.layers = zs_[zone_].grid;
    back_.overlay.fill(-1);
}

void Play::present() {                                                          // 1018:0670
    if (headless) return;
    back_.zone = zone_;
    back_.camX = camX_; back_.camY = camY_;
    back_.hero.fill(-1);
    if (!heroHidden_ && hx_ >= 0 && hy_ >= 0 && hx_ < kGrid && hy_ < kGrid) back_.hero[hy_ * kGrid + hx_] = int16_t(heroTile_);
    frames_.push_back(back_);
    ShowStep st; st.kind = ShowStep::Frame; st.frame = int(frames_.size()) - 1;
    show_.push_back(st);
}

void Play::beginScript() {
    scripting_ = true;
    if (headless) return;
    back_.zone = zone_;
    renderAll();
}

void Play::endScript() {
    scripting_ = false;
    if (headless) return;
    if (!show_.empty() && curFrame_ < 0) advanceShow();
}

} // namespace da
