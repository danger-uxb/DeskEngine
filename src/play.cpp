// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// Port of the original's hero movement and the game states around it. Methods
// are named after the routines they port (segment:offset in DESKADV.EXE). The
// script interpreter itself is in play_script.cpp.
#include "play.h"
#include <cmath>
#include <ctime>

namespace da {

namespace {
constexpr uint32_t kHsTravelTo = 3, kHsTravelBack = 4, kHsDoorIn = 9, kHsDoorOut = 10,
                   kHsLock = 12, kHsTeleporter = 13;
constexpr int kMapTile = 0x1BB;                                            // the Map (tile 443)
constexpr int kGrid = 18;               // every zone is stored as an 18 x 18 grid
constexpr int kBrodyDesk = 0x31A;       // tile 794, "Marcus Desk": Brody in the town (1018:37ec)
}

int edgeCode(const Zone& z, int x, int y) {                                     // 1010:17a2
    const int w = z.width, h = z.height;
    if (x >= 0 && x < w && y >= 0 && y < h) return 0;
    if (z.type == ZoneType::Room) return 1;
    if (x < 0 && y >= 0 && y < h) return 4;
    if (x >= w && y >= 0 && y < h) return 5;
    if (y < 0 && x >= 0 && x < w) return 2;
    if (y >= h && x >= 0 && x < w) return 3;
    return 0x63;
}

int hotspotAt(const std::vector<Hotspot>& hs, int x, int y) {                    // 1010:172e
    for (size_t i = 0; i < hs.size(); ++i)
        if (hs[i].x == x && hs[i].y == y && hs[i].enabled == 1) return int(i);
    return -1;
}

int walkFrameIndex(int anim, int dx, int dy) {                                  // 1010:076e
    int base = 0;
    if (anim & 1) base = anim == 1 ? 8 : anim == 3 ? 16 : 0;
    if (dx == 1) return dy + base + 6;
    if (dx == -1) return dy + base + 3;
    return dy == -1 ? base : base + 1;
}

void cameraFor(int zoneWidth, int hx, int hy, int& camX, int& camY) {           // 1010:bc8c
    if (zoneWidth == 9) { camX = camY = 0; return; }
    auto axis = [](int p) { return p < 0x81 ? 0 : p < 0x1A1 ? p - 0x80 : 0x120; };
    camX = axis(hx * 32);
    camY = axis(hy * 32);
}

const char* eventName(PlayEvent e) {
    switch (e) {
        case PlayEvent::None: return "";
        case PlayEvent::Walked: return "WALKED";
        case PlayEvent::Idle: return "STANDING";
        case PlayEvent::NoGo: return "NO WAY THROUGH";
        case PlayEvent::Edge: return "NEXT SCREEN";
        case PlayEvent::DoorIn: return "THROUGH A DOOR";
        case PlayEvent::DoorOut: return "BACK OUTSIDE";
        case PlayEvent::Travel: return "TRAVELLED";
        case PlayEvent::Teleporter: return "TELEPORTER PAD";
        case PlayEvent::Teleported: return "TELEPORTED";
        case PlayEvent::Pushed: return "MOVED A BLOCK";
        case PlayEvent::ItemHere: return "AN ITEM IS HERE";
        case PlayEvent::Character: return "SOMEONE IS THERE";
        case PlayEvent::Blocked: return "BLOCKED";
        case PlayEvent::ItemShown: return "FOUND SOMETHING";
        case PlayEvent::ItemTaken: return "TAKEN";
        case PlayEvent::Talked: return "";
        case PlayEvent::UsedItem: return "USED";
        case PlayEvent::NothingHappens: return "NOTHING HAPPENS";
        case PlayEvent::Won: return "YOU HAVE WON";
        case PlayEvent::Lost: return "YOU HAVE LOST";
        case PlayEvent::Hurt: return "OUCH";
        case PlayEvent::Attack: return "";
        case PlayEvent::Armed: return "WEAPON READY";
        case PlayEvent::Healed: return "FEELING BETTER";
        case PlayEvent::MapHint: return "MAP HINT";
    }
    return "";
}

Play::Play(const GameData& data, const World& world) : data_(data), world_(world) {
    if (world_.hotspots.size() < data_.zones.size())
        for (size_t z = world_.hotspots.size(); z < data_.zones.size(); ++z) world_.hotspots.push_back(data_.zones[z].hotspots);
    // The zone objects as the loader leaves them (checked against the original's memory):
    // unused grid cells 0xFFFF, counter 0, dice -1, actions and monsters on.
    zs_.resize(data_.zones.size());
    for (size_t z = 0; z < data_.zones.size(); ++z) {
        const Zone& zn = data_.zones[z];
        ZoneState& s = zs_[z];
        s.grid.fill(kNoTile);
        for (int y = 0; y < zn.height && y < kGrid; ++y)
            for (int x = 0; x < zn.width && x < kGrid; ++x)
                for (int l = 0; l < 3; ++l)
                    s.grid[(y * kGrid + x) * 3 + l] = world_.tileAt(data_, int(z), x, y, l);
        s.actionOff.assign(zn.actions.size(), 0);
        for (auto& m : zn.monsters) {                                           // 1010:2462 / 1010:13e2
            MonsterState ms; ms.character = int16_t(m.character); ms.x = int16_t(m.x); ms.y = int16_t(m.y);
            s.mon.push_back(ms);
        }
    }
    for (size_t i = 0; i < data_.characters.size(); ++i)
        if (data_.characters[i].kind == 1) { hero_ = int(i); break; }
    rng_.seed(world_.seed);
}

bool Play::inRoom() const { return zone_ >= 0 && data_.zones[zone_].type == ZoneType::Room; }

uint16_t Play::tileAt(int z, int x, int y, int layer) const {                   // 1010:183c
    const Zone& zn = data_.zones[z];
    if (x < 0 || y < 0 || x >= zn.width || y >= zn.height || layer < 0 || layer > 2) return kNoTile;
    return zs_[z].grid[(y * kGrid + x) * 3 + layer];
}

int Play::obj(int x, int y) const {
    uint16_t t = tileAt(zone_, x, y, 1);
    return t == kNoTile ? -1 : int(t);
}

void Play::setObj(int x, int y, int t) {                                       // 1010:1896
    const Zone& z = data_.zones[zone_];
    if (x < 0 || y < 0 || x >= z.width || y >= z.height) return;
    zs_[zone_].grid[(y * kGrid + x) * 3 + 1] = t < 0 ? kNoTile : uint16_t(t);
}

// Scripts address the zone's tiles directly: ((y * 18 + x) * 3 + layer). An index
// outside the grid would reach other fields of the zone object; Play reads those
// as empty and ignores writes there.
int16_t Play::grid(int idx) const {
    if (idx < 0 || idx >= kGrid * kGrid * 3) return -1;
    return int16_t(zs_[zone_].grid[idx]);
}

void Play::setGrid(int idx, int v) {
    if (idx < 0 || idx >= kGrid * kGrid * 3) return;
    zs_[zone_].grid[idx] = uint16_t(v);
}

void Play::setFrame(int anim) {
    const auto& c = data_.characters[hero_];
    int i = walkFrameIndex(anim, fdx_, fdy_);
    heroTile_ = (i >= 0 && i < 24 && c.frames[i] >= 0) ? c.frames[i] : c.frames[1];
}

// 1020:07ae on the play grid: draw the items a zone's hotspots hold, where empty.
void Play::placeItems(int z) {
    const Zone& zn = data_.zones[z];
    auto put = [&](const Hotspot& h, uint16_t tile) {
        if (h.x >= zn.width || h.y >= zn.height) return;
        uint16_t& t = zs_[z].grid[(h.y * kGrid + h.x) * 3 + 1];
        if (t == kNoTile) t = tile;
    };
    for (auto& h : world_.hotspots[z]) {
        uint32_t t = h.type;
        if (t == 11) {
            if (h.enabled == 1) { h.arg = 0x2B8; put(h, 0x2B8); }
        } else if (t < 12 && (t <= 2 || (t >= 5 && t <= 8)) && h.enabled == 1 && h.arg >= 0) {
            put(h, uint16_t(h.arg));
        }
    }
}

void Play::start() {                                                            // 1010:9b20
    mapX_ = world_.startX; mapY_ = world_.startY;
    zone_ = world_.cells[mapY_ * 10 + mapX_].zone;
    hx_ = 11; hy_ = 5;
    fdx_ = fdy_ = 0; anim_ = 0;
    setFrame(0);
    zs_[zone_].visited = true;
    cells_[mapY_ * 10 + mapX_].visited = true;
    camera();
    state_ = GameState::Standing;
    sub_ = 0; over_ = 0; won_ = 0;
    event_ = PlayEvent::None;
    sound(14);                                                                  // 1020:0fa9: FLOURISH as a game starts
}

void Play::startAt(int mx, int my, int hx, int hy) {
    start();
    if (mx < 0 || my < 0 || mx > 9 || my > 9 || world_.cells[my * 10 + mx].zone < 0) return;
    mapX_ = mx; mapY_ = my;
    hx_ = hx; hy_ = hy;
    switchZone(world_.cells[my * 10 + mx].zone);     // entered as through a door: scripts run
}

// ---------------------------------------------------------------- game timer

void Play::tick(int dx, int dy, bool drag) {                                    // 1018:2042
    ++ticks_;
    event_ = PlayEvent::None; eventArg_ = -1;
    if (zone_ < 0) return;
    if (over_ == 1 || over_ == -1) { gameOver(); return; }                     // doc +0x4e (1018:2098)
    if (enterPending_) {                                                        // state 11 after Open (1018:291a)
        // The door transition into the saved zone (1018:0000): set-up and arrival
        // scripts run; the monsters stay as saved (the replay flag doc +0x10c6
        // skips 1018:04c8's set-up).
        enterPending_ = false;
        heroHidden_ = false;
        switchZone(zone_, false);
        event_ = PlayEvent::None;
        return;
    }
    if (state_ != GameState::Map) ++paletteCalls_;                              // 1018:8e40, first thing in states 2, 3, 8, 9
    if (state_ == GameState::ItemShown) { ++blink_; return; }                  // state 9: wait for Space
    if (state_ == GameState::Map) {                                             // state 7 (1018:2756)
        if (sub_ == 2 && ++endTicks_ > 0x33) endTicks_ = 0x33;                  // the win screen's clock
        return;
    }
    if (state_ == GameState::Attacking) {                                       // state 8 (1018:2832)
        monsterTick();
        attackShown_ = attackFrame_;
        attackStep(attackFrame_);                                               // 1018:09fe
        if (++attackFrame_ > 3 && state_ != GameState::ItemShown) state_ = GameState::Standing;
        return;
    }
    if (dx || dy) {
        state_ = GameState::Walking;
        monsterTick();                                                          // 1018:1018
        if (++anim_ > 3) anim_ = 0;
        fdx_ = dx; fdy_ = dy;                                                   // view +0x9a / +0x9c: kept as the facing
        step(drag);
    } else {
        state_ = GameState::Standing;
        monsterTick();                                                          // 1018:1018
        standing();
    }
}

// State 3 (1018:2632): idle frame, items under the hero, walk-on scripts and,
// on a ride screen, the ride itself once the hero stands on its hotspot.
void Play::standing() {
    setFrame(0);                                                                // 1018:8706
    event_ = PlayEvent::Idle;
    pickUpUnderHero();                                                          // 1018:3198
    if (state_ == GameState::ItemShown) return;
    const uint32_t f = runEvent(EvWalkOn, hx_, hy_, 0, 0);
    afterScript(f);
    const ZoneType zt = data_.zones[zone_].type;
    if (zt == ZoneType::TravelStart || zt == ZoneType::TravelEnd) travelCheck();
}

// 1018:3198. Every idle tick: an item lying on a spot the hero stands on is taken,
// and spots whose item has gone are drawn again.
void Play::pickUpUnderHero() {
    auto& list = hs();
    for (size_t i = 0; i < list.size(); ++i) {
        Hotspot& h = list[i];
        if (h.enabled == 0) continue;
        const bool here = h.x == hx_ && h.y == hy_;
        auto take = [&](int t) {
            addItem(t);
            setObj(h.x, h.y, -1);
            h.enabled = 0;
            event_ = PlayEvent::ItemTaken; eventArg_ = t;
        };
        switch (h.type) {
            case 0: case 2: case 6: case 8:
                if (here) {
                    const int t = obj(h.x, h.y);
                    if (t < 0 || !(data_.tiles[t].flags & 0xC0)) return;
                    take(t);
                } else if (obj(h.x, h.y) < 0) {
                    setObj(h.x, h.y, h.arg);
                }
                break;
            case 1:
                if (obj(h.x, h.y) < 0) {
                    const int npc = world_.cells[mapY_ * 10 + mapX_].npc;
                    if (npc >= 0) setObj(h.x, h.y, npc);
                }
                break;
            case 5:
                if (!here) {
                    if (obj(h.x, h.y) < 0) setObj(h.x, h.y, h.arg);
                } else {
                    const int t = obj(h.x, h.y);
                    if (t >= 0 && (data_.tiles[t].flags & 0x100080)) take(t);
                }
                break;
            default: break;
        }
    }
}

void Play::travelCheck() {                                                      // 1018:30a8
    for (size_t i = 0; i < hs().size(); ++i) {
        const Hotspot h = hs()[i];
        if (h.enabled && (h.type == kHsTravelTo || h.type == kHsTravelBack) && h.x == hx_ && h.y == hy_)
            if (travel(h)) return;
    }
}

// 1018:733e. x, y stay where the hero stands; dx, dy can change when the hero
// slides round an obstacle, and the loop then tries again.
void Play::step(bool drag) {
    const int x = hx_, y = hy_;
    int dx = fdx_, dy = fdy_;
    const bool dragStraight = drag && (fdx_ == 0 || fdy_ == 0);          // bVar17
    for (int guard = 0; guard < 8; ++guard) {
        const int tx = x + dx, ty = y + dy;
        if (dx == 0 && dy == 0) { setFrame(0); event_ = PlayEvent::Idle; return; }   // 1018:8706
        const int o = obj(tx, ty);
        if (o == -1) {
            const int e = edgeCode(data_.zones[zone_], tx, ty);
            if (e < 1) {
                const int hi = hotspotAt(hs(), tx, ty);
                if (hi < 0 || hs()[hi].type == kHsLock) {
                    hx_ = tx; hy_ = ty; setFrame(anim_); camera();
                    event_ = PlayEvent::Walked;
                    if (dragStraight) {                                         // pull the block behind
                        const int bx = x - fdx_, by = y - fdy_;
                        const int behind = obj(bx, by), here = obj(x, y);
                        if (behind >= 0 && here < 0 && (data_.tiles[behind].flags & 0x8)) {
                            setObj(bx, by, -1); setObj(x, y, behind);
                            sound(1);                                           // 1018:8520
                            event_ = PlayEvent::Pushed; eventArg_ = behind;
                        }
                    }
                    return;
                }
                const Hotspot h = hs()[hi];
                switch (h.type) {
                    case 0: case 2: case 5: case 6: case 8: case 11:
                        // An item spot stops the hero; with an item it is shown for taking.
                        setFrame(anim_);
                        if (h.arg >= 0) showItem(h.arg, tx, ty, hi);
                        else { event_ = PlayEvent::Blocked; eventArg_ = int(h.type); }
                        return;
                    case kHsTravelTo: case kHsTravelBack:
                        hx_ = tx; hy_ = ty; setFrame(anim_); camera();
                        event_ = PlayEvent::Walked;
                        travel(h);
                        return;
                    case kHsDoorIn: case kHsDoorOut:
                        hx_ = tx; hy_ = ty; setFrame(anim_); camera();
                        event_ = PlayEvent::Walked;
                        door(h);
                        return;
                    case kHsTeleporter:                                         // 1018:807e
                        hx_ = tx; hy_ = ty; setFrame(anim_); camera();
                        event_ = PlayEvent::Teleporter;
                        // Only with the map first in the inventory: open it to choose.
                        if (!inv_.empty() && inv_[0] == kMapTile) {
                            teleportMode_ = true;                               // view +0x64
                            mapZone_ = zone_;
                            sound(0);                                           // 1018:8161
                            state_ = GameState::Map; sub_ = 4;                  // 1018:822d
                        }
                        return;
                    default:                                                    // 1, 7: a character's spot
                        event_ = PlayEvent::Blocked; eventArg_ = int(h.type);
                        return;
                }
            }
            if (e >= 2 && e <= 5) {
                if (!enterNeighbour(e, tx, ty)) { event_ = PlayEvent::NoGo; sound(8); }   // 1018:79b2
                return;
            }
            if (e == 1) { event_ = PlayEvent::NoGo; sound(8); }                // a room has no exits (1018:77f8)
            return;                                                             // 0x63: off a corner
        }

        // Something is on the object layer.
        if (o >= int(data_.tiles.size())) return;
        const Tile& t = data_.tiles[o];
        const uint32_t sf = runEvent(EvBump, x, y, dx, dy);                    // 1018:74b2
        const ZoneType zt = data_.zones[zone_].type;
        if (zt == ZoneType::TravelStart || zt == ZoneType::TravelEnd) {        // 1018:30a8
            const auto list = hs();
            for (const Hotspot& h : list)
                if (h.enabled && (h.type == kHsTravelTo || h.type == kHsTravelBack) && h.x == x && h.y == y)
                    if (travel(h)) { afterScript(sf); return; }
        }
        if (sf & 0x2A) {                                                        // the script changed things
            if (state_ == GameState::Walking) state_ = GameState::Standing;     // 1018:8654: only from 2, so a dropped item stays shown
            afterScript(sf);
            return;
        }
        afterScript(sf);
        if (t.flags & TF_Character) {
            if (!(t.flags & 0x20000)) { talk(tx, ty, o); return; }             // 1018:37ec
            // Walking into an enemy hurts (1018:83e0): its damage, whatever is in hand.
            sound(4);
            event_ = PlayEvent::Character; eventArg_ = o;
            const int c = monsterAt(tx, ty);                                    // 1018:0fa2
            if (c >= 0 && c < int(data_.characters.size())) {
                changeHealth(-data_.characters[c].damage);
                event_ = PlayEvent::Hurt;
            }
            return;
        }
        if (dragStraight && (t.flags & 0x8)) {                                 // push the block ahead
            const int nx = tx + fdx_, ny = ty + fdy_;
            if (obj(nx, ny) < 0) {
                uint16_t floor = tileAt(zone_, nx, ny, 0);
                if (floor != kNoTile) {
                    setObj(tx, ty, -1);
                    setObj(nx, ny, o);
                    sound(1);                                                   // 1018:837f
                    pickUpUnderHero();
                    const int hi = hotspotAt(hs(), tx, ty);
                    if (hi < 0 || hs()[hi].type == kHsLock) { hx_ = tx; hy_ = ty; }
                    setFrame(anim_); camera();
                    event_ = PlayEvent::Pushed; eventArg_ = o;
                    return;
                }
            }
            event_ = PlayEvent::Blocked; eventArg_ = o;
            return;
        }
        if (dragStraight) { event_ = PlayEvent::Blocked; eventArg_ = o; return; }
        {
            const int hi = hotspotAt(hs(), tx, ty);
            if (hi >= 0 && !(t.flags & TF_Object)) {
                const Hotspot& h = hs()[hi];
                switch (h.type) {
                    case 0: case 2: case 5: case 6: case 8: case 11:
                        setFrame(anim_);
                        if (h.arg >= 0) {                                       // take it: state 9
                            setObj(tx, ty, -1);
                            showItem(h.arg, tx, ty, hi);
                            return;
                        }
                        break;
                    default: break;
                }
            }
        }
        if (sf & 4) return;                                                     // a script moved the hero
        const Zone& z = data_.zones[zone_];
        const int r = slideDir(z.width, z.height, x, y, dx, dy, false, (ticks_ & 1) != 0,
                               [&](int ax, int ay) { return obj(ax, ay); });
        switch (r) {
            case 1:                                       // unreachable here: the target is occupied
                hx_ = tx; hy_ = ty; setFrame(anim_); event_ = PlayEvent::Walked; return;
            case 2: ++dx; break;
            case 3: --dx; break;
            case 4: ++dy; break;
            case 5: --dy; break;
            default:
                setFrame(0); event_ = PlayEvent::Blocked; eventArg_ = o;      // 1018:8706
                return;
        }
    }
}

// Leaving the screen over an edge (the 17a2 cases 2-5 in 1018:733e), then the
// scroll routine 1018:47b8: set-up scripts with the hero hidden, no arrival.
bool Play::enterNeighbour(int edge, int tx, int ty) {
    int nx = mapX_, ny = mapY_;
    if (edge == 2) --ny; else if (edge == 3) ++ny; else if (edge == 4) --nx; else ++nx;
    if (nx < 0 || ny < 0 || nx > 9 || ny > 9) return false;                   // 1018:e758
    const int nz = world_.cells[ny * 10 + nx].zone;
    if (nz < 0 || nz >= int(data_.zones.size())) return false;
    const Zone& z = data_.zones[nz];
    int lx = tx, ly = ty;
    if (edge == 2) ly = z.height - 1;
    else if (edge == 3) ly = 0;
    else if (edge == 4) lx = z.width - 1;
    else lx = 0;
    if (tileAt(nz, lx, ly, 1) != kNoTile) return false;
    zone_ = nz; mapX_ = nx; mapY_ = ny;
    hx_ = lx; hy_ = ly;
    setFrame(anim_); camera();
    ++zoneChanges_;
    trans_ = Transition::Scroll; ++transSerial_;                                // 1018:47b8, direction doc +0x10b6 / +0x10b8
    transDx_ = edge == 4 ? -1 : edge == 5 ? 1 : 0;
    transDy_ = edge == 2 ? -1 : edge == 3 ? 1 : 0;
    event_ = PlayEvent::Edge; eventArg_ = zone_;
    const bool hidden = heroHidden_;
    heroHidden_ = true;
    const uint32_t f = runEvent(EvSetUp, -1, -1, -1, -1);
    heroHidden_ = hidden;
    if (!zs_[zone_].visited) monsterSetup();                                    // 1018:489a: first visit only
    zs_[zone_].visited = true;
    cells_[mapY_ * 10 + mapX_].visited = true;
    state_ = GameState::Standing;
    afterScript(f);
    return true;
}

bool Play::travel(const Hotspot& h) {                                           // 1018:2bf0
    if (!h.enabled) return false;
    if (h.type != kHsTravelTo && h.type != kHsTravelBack) return false;
    const int dest = h.arg;
    if (dest < 0 || dest >= int(data_.zones.size())) return false;
    bool onMap = false;                                                         // 1020:08c0
    for (auto& c : world_.cells) if (c.zone == dest) { onMap = true; break; }
    if (!onMap) return false;
    const uint32_t want = h.type == kHsTravelTo ? kHsTravelBack : kHsTravelTo;
    for (auto& p : world_.hotspots[dest]) {
        if (p.type != want) continue;
        if (h.type == kHsTravelTo && !zs_[dest].visited) placeItems(dest);
        hx_ = p.x; hy_ = p.y;
        switchZone(dest);
        event_ = PlayEvent::Travel; eventArg_ = dest;
        return true;
    }
    return false;
}

void Play::door(const Hotspot& h) {                                             // 1018:2e48
    if (!h.enabled) return;
    if (h.type == kHsDoorIn) {
        const int room = h.arg;
        if (room < 0 || room >= int(data_.zones.size())) return;
        zs_[zone_].doorX = h.x; zs_[zone_].doorY = h.y;
        const int from = zone_;                                                 // 1010:bb18
        for (auto& p : world_.hotspots[room]) {
            if (p.type != kHsDoorOut) continue;
            p.arg = int16_t(from);
            if (!zs_[room].visited) placeItems(room);
            hx_ = p.x; hy_ = p.y;
            switchZone(room);
            event_ = PlayEvent::DoorIn; eventArg_ = room;
            return;
        }
    } else if (h.type == kHsDoorOut) {
        const int dest = h.arg;
        if (dest < 0 || dest >= int(data_.zones.size())) return;
        hx_ = zs_[dest].doorX; hy_ = zs_[dest].doorY;
        switchZone(dest);
        event_ = PlayEvent::DoorOut; eventArg_ = dest;
    }
}

// 1018:0000, the screen wipe used by doors and rides. At its middle step (5) the
// zone changes, the set-up scripts run and the arrival scripts run a first time,
// cut short by their first "move hero"; at the last step (10) the arrival
// scripts run again in full. The original keeps the last map row holding the
// zone; a room isn't on the map, so the map position stays.
void Play::switchZone(int z, bool setUpMonsters) {
    zone_ = z;
    trans_ = Transition::Wipe; ++transSerial_; transDx_ = transDy_ = 0;
    int fx = -1, fy = -1;
    for (int yy = 0; yy < 10; ++yy)
        for (int xx = 0; xx < 10; ++xx)
            if (world_.cells[yy * 10 + xx].zone == z) { fx = xx; fy = yy; break; }
    if (fx >= 0 && fy >= 0) {
        mapX_ = fx; mapY_ = fy;
        if (world_.cells[fy * 10 + fx].type == 7) cells_[fy * 10 + fx].used = true;
    }
    camera();
    ++zoneChanges_;
    uint32_t f = runEvent(EvSetUp, 0, 0, 0, 0);
    arrivalPass_ = true;
    f |= runEvent(EvArrived, 0, 0, 0, 0);
    arrivalPass_ = false;
    zs_[z].visited = true;
    if (setUpMonsters) monsterSetup();                                          // 1018:04c8: every time, unless replaying
    if (fx >= 0 && fy >= 0) cells_[fy * 10 + fx].visited = true;
    f |= runEvent(EvArrived, 0, 0, 0, 0);
    if (f & 4) camera();
    state_ = GameState::Standing;
    afterScript(f);
}

// ---------------------------------------------------------------- items

void Play::showItem(int tile, int x, int y, int hotspot) {
    showItem_ = tile; showX_ = x; showY_ = y; showHotspot_ = hotspot; blink_ = 0;
    state_ = GameState::ItemShown;
    event_ = PlayEvent::ItemShown; eventArg_ = tile;
    if (headless) takeItem();
}

void Play::takeItem() {                                                         // 1018:8942
    if (state_ != GameState::ItemShown || showItem_ < 0) return;
    addItem(showItem_);
    WorldCell& c = world_.cells[mapY_ * 10 + mapX_];
    if (c.givesItem >= 0 && c.givesItem == showItem_) cells_[mapY_ * 10 + mapX_].solved = true;
    if (showHotspot_ >= 0 && showHotspot_ < int(hs().size())) {
        hs()[showHotspot_].enabled = 0;
        setObj(showX_, showY_, -1);
    }
    event_ = PlayEvent::ItemTaken; eventArg_ = showItem_;
    showItem_ = -1; showHotspot_ = -1;
    state_ = GameState::Standing;
}

void Play::addItem(int tile) {                                                  // 1018:afba
    invCalls.push_back({0, tile});
    if (tile < 0 || tile >= int(data_.tiles.size())) return;
    const uint32_t f = data_.tiles[tile].flags;
    bool held = false;
    for (int t : inv_) if (t == tile) held = true;
    if (held && (f & 0x100000)) return;                                         // one of a kind
    if (f == 0x100081) inv_.insert(inv_.begin(), tile);                         // the map goes first
    else if (inv_.size() < 2) inv_.push_back(tile);
    else inv_.insert(inv_.begin() + 2, tile);
}

void Play::removeItem(int tile) {                                               // 1018:b1ea
    invCalls.push_back({1, tile});
    for (size_t i = 0; i < inv_.size(); ++i)
        if (inv_[i] == tile) { inv_.erase(inv_.begin() + long(i)); return; }
}

// ---------------------------------------------------------------- talking

void Play::talk(int tx, int ty, int tile) {                                     // 1018:37ec
    const int ci = mapY_ * 10 + mapX_;
    const WorldCell& c = world_.cells[ci];
    CellState& cs = cells_[ci];
    const auto& chain = world_.chain;
    auto puzzle = [&](int step) -> const Puzzle* {
        if (step < 0 || step >= int(chain.size())) return nullptr;
        int id = chain[step];
        for (auto& p : data_.puzzles) if (p.id == id) return &p;
        return nullptr;
    };
    event_ = PlayEvent::Talked; eventArg_ = tile;
    if (tile == kBrodyDesk) {
        if (c.type != 11) return;
        const Puzzle* goal = puzzle(int(chain.size()) - 1);
        if (!cs.used) {
            // The briefing: the goal's extra line. Then Brody hands over the item
            // the first puzzle needs.
            if (goal) say(goal->strings[3], tx, ty);
            cs.used = true;
            const Puzzle* first = puzzle(0);
            if (first && first->item != kNoTile) showItem(first->item, tx, ty, -1);
            cs.solved = true;
        } else if (goal) {
            // After the briefing, the goal's offer line. Once the game is won the
            // line is replaced (1018:38fc): Brody standing at (4, 1) says "Well
            // done, Indy!" (0xe00b); where he isn't, Indy says 0xe00c.
            std::string text = goal->strings[2];
            const bool brody = obj(4, 1) == 0x317;
            if (won_ == 1) text = data_.exeString(brody ? 0xe00b : 0xe00c);
            if (brody) say(text, tx, ty); else say(text, -1, -1);
        }
        return;
    }
    if (c.step < 0 || c.npc < 0 || c.npc != tile) return;
    if (!cs.used) {
        const Puzzle* now = puzzle(c.step);
        const Puzzle* next = puzzle(c.step + 1);
        if (!now) return;
        std::string text = now->strings[0];
        text += " ";
        if (next) text += next->strings[2];
        say(text, tx, ty);
    } else if (const Puzzle* now = puzzle(c.step)) {
        say(now->strings[1], tx, ty);
    }
}

// ---------------------------------------------------------------- using items

void Play::useItem(int slot, int x, int y) {                                    // 1018:3e48
    if (slot < 0 || slot >= int(inv_.size()) || state_ == GameState::ItemShown || showing()) return;
    const int item = inv_[slot];
    usedItem_ = item;
    const uint32_t f = data_.tiles[item].flags;
    event_ = PlayEvent::UsedItem; eventArg_ = item;
    if (x < hx_ - 1 || x > hx_ + 1 || y < hy_ - 1 || y > hy_ + 1) {           // not next to the hero
        event_ = PlayEvent::NothingHappens;
        sound(8);                                                               // 1018:478a
        return;
    }
    if (x == hx_ && y == hy_) {                                                 // on the hero himself
        if (f & TF_Weapon) {                                                    // take it in hand (1018:40f0)
            int found = -1;
            for (size_t i = 0; i < data_.characters.size(); ++i) {
                const int16_t t = data_.characters[i].frames[7];                // +0x12: the item it is
                if (t >= 0 && t == item) { found = int(i); break; }
            }
            if (found < 0) { weapon_ = -1; return; }
            if (weapon_ != found) sound(0);
            weapon_ = found;
            event_ = PlayEvent::Armed;
            return;
        }
        if (!(f & 0x400000)) {
            if (f & 0x200000) {                                                 // harmful: -35 health
                changeHealth(-35);
                removeItem(item);
                sound(4);
                event_ = PlayEvent::Hurt;
                return;
            }
            sound(8);
            event_ = PlayEvent::NothingHappens;
            return;
        }
        if (health98_ == 1 && health96_ == 1) {                                 // already in full health: kept
            sound(8);
            event_ = PlayEvent::NothingHappens;
            return;
        }
        // 1018:3fc7, the hidden joke: Bananas used on Indy standing at 3,4 in zone 113
        // (the wooden hut, left of the fire) play the EXE's own WAVE resource 102
        // straight through WaveMix (not 1010:e43c, so it isn't in the sound log) and
        // Indy says so. Then the bananas are eaten as usual.
        if (item == 0x46D && hx_ == 3 && hy_ == 4 && zone_ == 113 && !data_.exeString(0x9702).empty()) {
            liveSounds.push_back(kFruitSound);
            say(data_.exeString(0x9702), hx_, hy_);                             // read from the player's DESKADV.EXE
        }
        // First Aid Kit 75, Yerba Buena 50, Bananas 25 (1018:3f9b); any other such item heals nothing.
        const int heal = item == 0x2B8 ? 50 : item == 0x43D ? 75 : item == 0x46D ? 25 : 0;
        changeHealth(heal);
        removeItem(item);
        sound(0);
        event_ = PlayEvent::Healed;
        return;
    }
    int result = 8;                                                             // 8: the "no" sound
    const int ci = mapY_ * 10 + mapX_;
    const WorldCell& c = world_.cells[ci];
    CellState& cs = cells_[ci];
    if (c.step < 0 || cs.used) {
        if (c.needsItem >= 0 && c.needsItem == item) {                          // a lock
            const int hi = hotspotAt(hs(), x, y);
            if (hi >= 0 && hs()[hi].type == kHsLock) {
                result = 0;
                cs.used = true;
                if (!(f & 0x10000)) removeItem(item);
            }
        }
    } else {
        const int step = c.step;
        const Puzzle* pz = nullptr;
        if (step < int(world_.chain.size()))
            for (auto& p : data_.puzzles) if (p.id == world_.chain[step]) { pz = &p; break; }
        if (pz && c.needsItem == item) {
            if (pz->type == PuzzleType::Trade) {                                // give it to the character
                const int t = obj(x, y);
                const int hi = hotspotAt(hs(), x, y);
                if (c.npc == t && hi >= 0) {
                    result = 0;
                    if (c.givesItem >= 0) {
                        removeItem(item);
                        cs.used = true;
                        say(pz->strings[1], x, y);
                        showItem(c.givesItem, x, y, -1);
                        cs.solved = true;
                    }
                }
            } else if (pz->type == PuzzleType::Key) {                           // use it on the lock
                bool found = false;
                for (auto& h : hs())
                    if (h.x == x && h.y == y && h.enabled && h.type == kHsLock) { cs.used = true; found = true; }
                if (found) {
                    result = 0;
                    if (!(f & 0x10000)) removeItem(item);
                    if (c.givesItem >= 0)
                        for (size_t i = 0; i < hs().size(); ++i) {
                            const Hotspot& h = hs()[i];
                            if (h.x == x && h.y == y && h.enabled && h.type == 0 && h.arg == c.givesItem) {
                                cs.solved = true;
                                showItem(c.givesItem, x, y, -1);
                            }
                        }
                }
            }
        }
    }
    const GameState before = state_;
    const uint32_t sf = runEvent(EvUseItem, x, y, 0, 0);
    const ZoneType zt = data_.zones[zone_].type;
    if (zt == ZoneType::TravelStart || zt == ZoneType::TravelEnd) travelCheck();
    if (state_ != GameState::ItemShown) state_ = before == GameState::ItemShown ? GameState::Standing : before;
    if (!(sf & 1) && result == 8 && sf == 0) event_ = PlayEvent::NothingHappens;
    if (!(sf & 1)) sound(result);                                               // 1018:4773: unless a script made one
    afterScript(sf);
}

// ---------------------------------------------------------------- teleporter map

// The pad a teleport to map cell (mx, my) would land on, or -1 (1018:518e, 532a).
static int padFor(const World& w, const std::array<CellState, 100>& cells, int mx, int my) {
    if (mx < 0 || my < 0 || mx > 9 || my > 9) return -1;
    const int ci = my * 10 + mx;
    const WorldCell& c = w.cells[ci];
    if (c.zone < 0 || !cells[ci].visited || c.type != 1) return -1;
    const auto& list = w.hotspots[c.zone];
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].type == 13 && list[i].enabled == 1) return int(i);
    return -1;
}

bool Play::teleportTarget(int mx, int my) const {
    return teleportMap() && !inv_.empty() && inv_[0] == kMapTile && padFor(world_, cells_, mx, my) >= 0;
}

// M in the standing state with the map first in the inventory (1018:8a54 / 8ad8).
bool Play::openMap() {
    if (state_ != GameState::Standing || showing() || inv_.empty() || inv_[0] != kMapTile) return false;
    teleportMode_ = false;                                                      // view +0x64
    mapZone_ = zone_;                                                           // view +0xa0
    state_ = GameState::Map; sub_ = 4;                                          // 1018:8bc4
    return true;
}

// A click on the map (1018:518e): closes it, teleports, or shows the cell's hint
// with the map left open (jump table 1018:529a on the cell's type).
bool Play::mapChoose(int mx, int my) {
    if (!mapOpen()) return false;
    if (mx < 0 || my < 0 || mx > 9 || my > 9) { mapCancel(); return false; }    // 1018:5868
    const int ci = my * 10 + mx;
    if (!cells_[ci].visited) { mapCancel(); return false; }                    // 1018:520e
    const int type = world_.cells[ci].type;
    if (type == 1) {                                                            // 1018:532a
        const int pad = (teleportMode_ && !inv_.empty() && inv_[0] == kMapTile) ? padFor(world_, cells_, mx, my) : -1;
        if (pad < 0) { mapCancel(); return false; }
        // 1018:53ce: the hero stands on the pad of the chosen screen. No scripts run.
        const Hotspot& h = world_.hotspots[world_.cells[ci].zone][pad];
        zone_ = world_.cells[ci].zone;
        mapX_ = mx; mapY_ = my;
        hx_ = h.x; hy_ = h.y;
        heroHidden_ = false;
        state_ = GameState::Standing; sub_ = 0; teleportMode_ = false;
        camera();
        ++zoneChanges_;
        event_ = PlayEvent::Teleported;
        return true;
    }
    const bool hinted = (type >= 2 && type <= 7) || type == 10 || type == 11 || (type >= 15 && type <= 17);
    if (!hinted) { mapCancel(); return false; }                                 // 1018:52bc
    const std::string text = mapHint(mx, my);
    if (!text.empty() && !headless) {
        ShowStep st; st.kind = ShowStep::Speech; st.text = text; st.x = mx; st.y = my; st.onMap = true;
        const bool idle = show_.empty();
        show_.push_back(st);
        if (idle) advanceShow();
    }
    event_ = PlayEvent::MapHint; eventArg_ = type;
    return false;
}

// The hint texts (1018:549c, 55b2, 55e4, 5618, 56d8, 57b2), built from the
// executable's strings 0xe00d...0xe01a. The original's CString::LoadString
// (1000:4a66) replaces the text, operator+= (1000:6d94) appends.
std::string Play::mapHint(int mx, int my, std::vector<int>* ids) const {
    if (mx < 0 || my < 0 || mx > 9 || my > 9) return {};
    const int ci = my * 10 + mx;
    const WorldCell& c = world_.cells[ci];
    const CellState& cs = cells_[ci];
    std::string out;
    auto load = [&](int id) { if (ids) ids->push_back(id); out = data_.exeString(id); };
    auto add = [&](int id) { if (ids) ids->push_back(id); out += data_.exeString(id); };
    auto tileHi = [&](int t) -> uint32_t { return (t >= 0 && t < int(data_.tiles.size())) ? data_.tiles[t].flags >> 16 : 0; };
    auto tileLo = [&](int t) -> uint32_t { return (t >= 0 && t < int(data_.tiles.size())) ? data_.tiles[t].flags & 0xFFFF : 0; };
    auto requires = [&]() {                                                     // 1018:54d1 / 5650
        const int t = c.needsItem;
        if (t < 0) return;
        load(0xe00e);                                                           // "requires "
        const uint32_t hi = tileHi(t);
        int kind = 0;
        if (hi & 2) kind = 0xe016;                                              // a tool
        else if (hi & 4) kind = 0xe017;                                         // a part
        else if (hi & 8) kind = 0xe018;                                         // a valuable
        else if (hi & 1) kind = (t == 0x213 || t == 0x285 || t == 0x43f || t == 0x433) ? 0xe016 : 0xe019;   // a key
        if (kind) add(kind);
    };
    switch (c.type) {
        case 2: case 3: case 4: case 5: case 6: case 7:                         // 1018:549c
            if (cs.used) load(0xe01a); else requires();                         // "...open! "
            break;
        case 10:                                                                // 1018:55b2
            load(cs.solved ? 0xe014 : 0xe015);
            break;
        case 11:                                                                // 1018:55e4
            load(0xe013);
            break;
        case 15:                                                                // 1018:5618
            if (cs.used && cs.solved) load(0xe00d); else requires();            // "...solved! "
            break;
        case 16:                                                                // 1018:56d8
            if (c.needsItem < 0) return {};
            if (cs.used) load(0xe00d);
            else {
                load(0xe00e);
                if (ids) ids->push_back(-c.needsItem);                          // the tile's name
                if (c.needsItem < int(data_.tiles.size())) out += data_.tiles[c.needsItem].name;
                out += "...";
            }
            break;
        case 17: {                                                              // 1018:57b2
            if (cs.solved) { load(0xe00d); break; }
            const int t = c.givesItem;
            if (t < 0) return {};
            load(0xe00f);                                                       // "find "
            if (tileHi(t) & 0x10) add(0xe010);                                  // a map...
            else if (tileLo(t) & 0x40) add(0xe012);                             // a weapon...
            else if (tileLo(t) & 0x80) add(0xe011);                             // something useful...
            break;
        }
        default: return {};
    }
    return out;
}

void Play::mapCancel() {                                                        // 1018:52bc / 5868
    if (!mapOpen()) return;
    if (mapZone_ >= 0) zone_ = mapZone_;
    heroHidden_ = false;
    state_ = GameState::Standing; sub_ = 0; teleportMode_ = false;
}

// ---------------------------------------------------------------- the end of a game

// 1010:e43c. Sound n: 0-13 the DAW's waves, 14-18 music, 19 EEP.WAV. Sound 0
// first adds the difficulty to doc +0x16a (1000:0ee6), whether sound is on or not.
void Play::sound(int n, bool fromScript) {
    if (n == 0) schwing_.push_back(int16_t(difficulty));
    sounds.push_back(n);
    if (!fromScript) liveSounds.push_back(n);
}

// 1018:e514: the time part (0-300, best when the seconds equal 10 x par squared)
// plus the difficulty part (4 x the average difficulty logged by sound 0, 1-400).
int Play::computeScore() const {
    const int64_t now = timeNow >= 0 ? timeNow : int64_t(std::time(nullptr));
    const double secsF = std::fabs(double(int32_t(now)) - double(int32_t(startTime)));   // difftime of 32-bit time_t, fabs
    const int32_t secs = int32_t(secsF);                                        // 1008:8330 (ftol)
    const int32_t par = int16_t(world_.par);
    const int32_t v = (par != 0 ? secs / par : 0) - par * 10;
    int32_t t = v < 0 ? v / 4 + 300 : 300 - v / 4;
    if (t < 0) t = 0;
    if (t > 600) t = 600;
    int16_t avg = 1;
    if (!schwing_.empty()) {
        int16_t sum = 0;
        for (int16_t x : schwing_) sum = int16_t(sum + x);
        avg = int16_t(sum / int16_t(schwing_.size()));
        if (avg > 100) avg = 100;
    }
    int32_t d = int32_t(avg) * 4;
    if (d > 400) d = 400;
    if (d < 1) d = 1;
    return int16_t(d + t);
}

// The tick after the over flag is set (1018:2098). Won: 1018:20b8; lost: 1018:2394.
void Play::gameOver() {
    const bool win = over_ == 1;
    won_ = win ? 1 : -1;                                                        // doc +0x50
    savedZone_ = zone_;                                                         // doc +0x108e
    heroHidden_ = true;                                                         // doc +0xc38
    showItem_ = -1;
    if (win) {
        if (++gamesWon > 11) gamesWon = 11;                                     // doc +0x10a0 (then INI Count)
        int winZone = -1;                                                       // 1018:e6bc: first zone of type 13
        for (size_t i = 0; i < data_.zones.size(); ++i)
            if (data_.zones[i].type == ZoneType::Win) { winZone = int(i); break; }
        savedX_ = hx_; savedY_ = hy_;                                           // doc +0x108a / +0x108c
        hx_ = hy_ = 0;
        over_ = 0;
        sound(17);                                                              // VICTORY.MID
        if (winZone >= 0) switchZone(winZone);                                  // 1018:0000, 11 steps
        trans_ = Transition::None;                                              // 1018:21de: all 11 at once, no wait
        heroHidden_ = true;
        state_ = GameState::Map; sub_ = 2;                                      // set before the steps in the original
        int sc = computeScore();                                                // doc +0x54
        if (sc > 1000) sc = 1000;
        if (sc < 0) sc = int16_t(-sc);
        score_ = sc;
        endTicks_ = 0;                                                          // view +0x92 (1018:2825)
        event_ = PlayEvent::Won;
    } else {
        for (size_t i = 0; i < data_.zones.size(); ++i)                         // 1018:e708: first zone of type 14
            if (data_.zones[i].type == ZoneType::Lose) { zone_ = int(i); break; }
        savedX_ = hx_; savedY_ = hy_;
        hx_ = hy_ = 0;
        camera();                                                               // 1010:bc8c; no scripts
        state_ = GameState::Map; sub_ = 3;
        over_ = 0;
        sound(16);                                                              // DEFEAT.MID
        event_ = PlayEvent::Lost;
    }
}

// 1018:50d6: a left click once the win screen has been up for 51 ticks puts the
// hero back where he was, unless the game was won aboard zone 338 (Ending15H).
bool Play::leaveWinScreen() {
    if (!winScreen() || endTicks_ <= 0x32 || savedZone_ == 0x152 || savedZone_ < 0) return false;
    zone_ = savedZone_;
    hx_ = savedX_; hy_ = savedY_;
    camera();
    heroHidden_ = false;
    state_ = GameState::Standing; sub_ = 0;
    return true;
}

// ---------------------------------------------------------------- real time

void Play::keyDown(int dx, int dy) {
    heldDx_ = dx; heldDy_ = dy;
    pendDx_ = dx; pendDy_ = dy; pending_ = true;
}

void Play::keyUp(int dx, int dy) {
    if (dx == heldDx_ && dy == heldDy_) heldDx_ = heldDy_ = 0;
    if (state_ == GameState::Walking) state_ = GameState::Standing;           // 1018:8dc1: released, so Space strikes at once
}

// 1018:699c. The direction is worked out against one of three boxes round the
// hero (32 pixels square): inside the box shrunk by 4 he stays put; inside the box
// it is the shrunk box; within 8 pixels of it, the box; further away, the box grown
// by 8. Within 16 pixels of the view's edge the edge decides.
void mouseDirection(int x, int y, int hx, int hy, int& dx, int& dy) {
    dx = dy = 0;
    bool edge = false;
    if (x < 16) { dx = -1; edge = true; } else if (x > 288 - 16) { dx = 1; edge = true; }
    if (y < 16) { dy = -1; edge = true; } else if (y > 288 - 16) { dy = 1; edge = true; }
    if (edge) return;
    auto in = [&](int l, int t, int r, int b) { return x >= l && x < r && y >= t && y < b; };   // PtInRect
    int l, t, r, b;
    if (in(hx + 4, hy + 4, hx + 28, hy + 28)) return;
    if (in(hx, hy, hx + 32, hy + 32)) { l = hx + 4; t = hy + 4; r = hx + 28; b = hy + 28; }
    else if (in(hx - 8, hy - 8, hx + 40, hy + 40)) { l = hx; t = hy; r = hx + 32; b = hy + 32; }
    else { l = hx - 8; t = hy - 8; r = hx + 40; b = hy + 40; }
    dx = x < l ? -1 : x > r ? 1 : 0;
    dy = y < t ? -1 : y > b ? 1 : 0;
}

void Play::mouseMove(int x, int y, bool leftButton) {
    heldDx_ = heldDy_ = 0; pending_ = false;                                    // +0x40 = 0, +0x46 = -1
    if (state_ == GameState::Walking && !mouseHeld_) state_ = GameState::Standing;   // +0x42: walking by keys stops
    const bool inView = x >= 0 && y >= 0 && x < 288 && y < 288;                // PtInRect(doc +0x104e)
    if (!inView && !mouseHeld_) return;
    mouseHeld_ = leftButton;
    mouseDirection(x, y, hx_ * kTileSize - camX_, hy_ * kTileSize - camY_, mouseDx_, mouseDy_);   // doc +0x10a2 / +0x10a4
    fdx_ = mouseDx_; fdy_ = mouseDy_;                                           // +0x9a / +0x9c are also the facing
}

void Play::mouseUp() {
    mouseHeld_ = false;
    if (state_ == GameState::Walking) state_ = GameState::Standing;
}

void Play::confirm() {
    if (!show_.empty() && show_.front().kind == ShowStep::Speech) {
        show_.pop_front();
        advanceShow();
        return;
    }
    if (show_.empty() && state_ == GameState::ItemShown) { takeItem(); return; }
    if (show_.empty()) attack();                                                // Space in state 3: strike (1018:87e2)
}

void Play::update(uint32_t ms, bool drag) {
    if (!show_.empty()) {                                                       // scripts block the game
        if (show_.front().kind == ShowStep::Wait) {
            if (waitLeft_ > ms) { waitLeft_ -= ms; return; }
            show_.pop_front();
            advanceShow();
        }
        clock_ = 0;
        return;
    }
    clock_ += ms;
    while (clock_ >= tickMs) {
        clock_ -= tickMs;
        int dx = heldDx_, dy = heldDy_;
        if (pending_) { dx = pendDx_; dy = pendDy_; pending_ = false; }
        else if (dx == 0 && dy == 0 && mouseHeld_) { dx = mouseDx_; dy = mouseDy_; }   // 1018:2079 / 260a
        tick(dx, dy, drag);
        if (!show_.empty()) { clock_ = 0; break; }
    }
}

const ShowStep* Play::speech() const {
    if (!show_.empty() && show_.front().kind == ShowStep::Speech) return &show_.front();
    return nullptr;
}

void Play::advanceShow() {
    while (!show_.empty()) {
        ShowStep& s = show_.front();
        if (s.kind == ShowStep::Frame) { curFrame_ = s.frame; show_.pop_front(); continue; }
        if (s.kind == ShowStep::Sound) { liveSounds.push_back(s.ms); show_.pop_front(); continue; }   // its moment
        if (s.kind == ShowStep::Wait) { waitLeft_ = uint32_t(s.ms); if (waitLeft_ == 0) { show_.pop_front(); continue; } return; }
        return;                                                                 // speech: wait for Space
    }
    curFrame_ = -1;
    frames_.clear();
}

void Play::say(const std::string& text, int x, int y) {
    if (headless || text.empty()) return;
    ShowStep s; s.kind = ShowStep::Speech; s.text = text; s.x = x; s.y = y;
    const bool idle = show_.empty();
    show_.push_back(s);
    if (idle) advanceShow();
}

// Results of a script run (1010:2910's flags) that Play acts on afterwards.
void Play::afterScript(uint32_t flags) {
    (void)flags;
    if (pendingZone_ >= 0) {                                                    // instruction 34
        const int z = pendingZone_;
        pendingZone_ = -1;
        if (z < int(data_.zones.size())) switchZone(z);
    }
}

} // namespace da
