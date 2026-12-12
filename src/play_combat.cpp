// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// Monsters, weapons and health (milestone 5). Ported routine by routine from the
// original; each method names the address it ports. Monsters live on the zone's
// object layer like any other tile: the set-up (1018:0eb8) draws them there and
// their tick (1018:1018) moves them cell by cell, so walking, bumping and scripts
// see them without anything special.
#include "play.h"

namespace da {

namespace {
constexpr uint32_t kEnemy = 0x20000;     // character tile that fights (flag word +0x406 bit 1)
constexpr uint32_t kNoWalk = 0x10000;    // floor a monster won't step onto (+0x406 bit 0)
int iabs(int v) { return v < 0 ? -v : v; }
}

// 1010:0754 (1010:076e with the standing pose): the frame facing (dx, dy); a
// missing frame falls back to the one facing down.
int Play::frameFacing(int ch, int dx, int dy) const {
    const auto& c = data_.characters[ch];
    const int i = walkFrameIndex(0, dx, dy);
    if (i >= 0 && i < 24 && c.frames[i] >= 0) return c.frames[i];
    return c.frames[1];
}

// 1010:0840. The original's argument order is (part, dy, dx, anim); dx wins.
int Play::weaponFrame(int ch, int part, int dx, int dy, int anim) const {
    if (ch < 0 || ch >= int(data_.characters.size())) return -1;
    const auto& f = data_.characters[ch].frames;
    int i = -1;
    auto pick = [&](int p0, int p1a1, int p1a2, int p2a1, int p2a2) {
        if (part == 0) i = p0;
        else if (part == 1) i = anim == 1 ? p1a1 : anim == 2 ? p1a2 : -1;
        else if (part == 2) i = anim == 1 ? p2a1 : anim == 2 ? p2a2 : -1;
    };
    if (dx == -1) pick(3, 11, 19, 13, 21);
    else if (dx == 1) pick(6, 14, 22, 15, 23);
    else if (dy == -1) pick(0, 8, 16, 10, 18);
    else if (dy == 1) pick(1, 9, 17, 12, 20);
    if (i < 0 || f[i] < 0) return -1;
    return f[i];
}

int Play::weaponTile() const {
    if (weapon_ < 0) return -1;
    return data_.characters[weapon_].frames[7];                                 // +0x12: the item it is
}

// 1018:0fa2: the character of the first monster standing on (x, y), alive or not.
int Play::monsterAt(int x, int y) const {
    for (const MonsterState& m : zs_[zone_].mon)
        if (m.x == x && m.y == y) return m.character;
    return -1;
}

// 1018:a172. Damage (delta < 0) is divided by 100 / difficulty and fills the
// current level; past 100 the next level starts. Healing empties it again.
void Play::changeHealth(int delta) {
    int level = health98_;
    int v;
    if (delta < 0) {
        const int div = difficulty != 0 ? 100 / difficulty : 0;
        if (div != 0) delta /= div;
        if (delta >= 0) delta = -1;
        v = health96_ - delta;
        if (v > 100) {
            v -= 100;
            if (++level > 3) { level = 3; v = 100; }
        }
    } else {
        v = health96_ - delta;
        if (v < 1) {
            v += 100;
            if (--level < 1) { v = 1; level = 1; }
        }
    }
    health96_ = v;
    health98_ = level;
    if (v > 99 && level > 2 && won_ != 1) over_ = -1;                           // dead: the game is lost
}

// 1018:0eb8: on entering a zone, each live, enabled monster is drawn facing down.
void Play::monsterSetup() {
    for (MonsterState& m : zs_[zone_].mon) {
        if (m.character < 0 || m.on != 1) continue;
        if (m.character >= int(data_.characters.size())) continue;
        setObj(m.x, m.y, frameFacing(m.character, 0, 0));
    }
}

// 1018:1018, every tick in the walking, standing and attacking states. Kept close
// to the original's control flow; the direction (dx, dy) and two flags carry over
// from one monster to the next as they do there.
void Play::monsterTick() {
    ZoneState& zs = zs_[zone_];
    ++monTick_;
    const int n = int(zs.mon.size());
    if (n < 1) return;
    const Zone& z = data_.zones[zone_];
    const int hx = hx_, hy = hy_;
    bool reset = false;          // [bp-0x20]: movement 5 fell as far as it can
    bool shotStart = false;      // bVar5: the shot was fired this tick
    int dx = 0, dy = 0;          // [bp-0x18] / [bp-0x1a]
    int fdx = 0, fdy = 0;        // [bp-0x2a] / [bp-0x2c]: movement 5's turning frame
    auto slide = [&](int x, int y, int ddx, int ddy) {                         // 1010:2708
        return slideDir(z.width, z.height, x, y, ddx, ddy, false, odd(), [&](int ax, int ay) { return obj(ax, ay); });
    };
    auto floorOk = [&](int x, int y) {
        const uint16_t f = tileAt(zone_, x, y, 0);
        return f != kNoTile && f < data_.tiles.size() && !(data_.tiles[f].flags & kNoWalk);
    };
    auto adjust = [&](int r) {
        switch (r) {
            case 2: ++dx; break;
            case 3: --dx; break;
            case 4: ++dy; break;
            case 5: --dy; break;
            case 0: case -1: dx = dy = 0; break;
            default: break;
        }
    };
    auto towards = [&](int x, int y) { dx = x < hx ? 1 : x > hx ? -1 : 0; dy = y < hy ? 1 : y > hy ? -1 : 0; };
    auto randomDir = [&]() { const int a = rng_.next(); const int b = rng_.next(); dx = a % 3 - 1; dy = b % 3 - 1; };

    for (int i = 0; i < n; ++i) {
        MonsterState& m = zs.mon[i];
        if (m.character < 0 || m.on == 0) {
            // Out of the fight: a shot it had in the air disappears.
            if (m.character >= 0 && m.character < int(data_.characters.size())) {
                const int wc = data_.characters[m.character].weaponOrSound;
                if (wc >= 0) {
                    const int t = weaponFrame(wc, 0, m.sdx, m.sdy, 0);
                    if (obj(m.sx, m.sy) == t) setObj(m.sx, m.sy, -1);
                    m.shot = 0; m.sx = m.x; m.sy = m.y; m.sdx = 0; m.sdy = 0;
                }
            }
            continue;
        }
        if (m.character >= int(data_.characters.size())) break;
        const Character& c = data_.characters[m.character];
        const int wc = (c.weaponOrSound >= 0 && c.weaponOrSound < int(data_.characters.size())) ? c.weaponOrSound : -1;
        bool moved = false;      // bVar6

        // ---- its shot (characters with a weapon, +0x38)
        if (wc >= 0) {
            int t = -1;
            bool fly = false;
            if (m.shot == 0) {
                if (iabs(m.x - hx) < 4 && iabs(m.y - hy) < 4 && m.on != 0) {
                    m.sx = m.x; m.sy = m.y;
                    if (m.x != hx) {
                        bool fire = true;
                        if (m.y == hy) {
                            if (hx < m.x) m.sdx = -1; else if (m.x < hx) m.sdx = 1;
                            m.sdy = 0;
                            const bool no = c.movement == 4 ? (rng_.next() & 3) != 0 : (rng_.next() % 7) != 3;
                            if (no) { m.sdx = 0; fire = false; }
                            else shotStart = true;
                        }
                        if (fire) { t = weaponFrame(wc, 0, m.sdx, m.sdy, 0); fly = true; }
                    } else {
                        if (hy < m.y) m.sdy = -1; else if (m.y < hy) m.sdy = 1;
                        m.sdx = 0;
                        const int r = c.movement == 4 ? (rng_.next() & 3) : (rng_.next() % 7 - 3);
                        if (r == 0) { shotStart = true; t = weaponFrame(wc, 0, m.sdx, m.sdy, 0); fly = true; }
                        else m.sdy = 0;
                    }
                }
            } else {
                t = weaponFrame(wc, 0, m.sdx, m.sdy, 0);
                shotStart = false;
                fly = true;
            }
            if (fly) {                                                          // 1018:12a3
                ++m.shot;
                const int r = slide(m.sx, m.sy, m.sdx, m.sdy);
                if (r == 1) {
                    const int nx = m.sx + m.sdx;
                    if (nx == hx && m.sy + m.sdy == hy) {                       // it hits the hero
                        m.sdx = m.sdy = 0;
                        sound(data_.characters[wc].weaponOrSound);
                        changeHealth(-c.damage);
                        moved = false;
                        sound(4);
                    } else {
                        m.sx = int16_t(nx); m.sy = int16_t(m.sy + m.sdy);
                        moved = true;
                        if (m.shot == 1 && shotStart) sound(data_.characters[wc].weaponOrSound);
                    }
                } else {
                    m.sdx = m.sdy = 0;
                    moved = false;
                }
                if (moved && m.shot < 4) {
                    setObj(m.sx - m.sdx, m.sy - m.sdy, -1);
                    setObj(m.sx, m.sy, t);
                } else {
                    if (obj(m.sx - m.sdx, m.sy - m.sdy) == t) setObj(m.sx - m.sdx, m.sy - m.sdy, -1);
                    m.shot = 0; m.sx = m.x; m.sy = m.y; m.sdx = 0; m.sdy = 0;
                }
            }
        }

        // ---- its own move (1018:14a0), by movement style (+0x36)
        if (m.on == 0) continue;
        bool still = false;      // the 1018:174a exits: no move this tick
        switch (c.movement) {
            case 1:              // charges, backs off after landing a blow
                if (!(monTick_ & 1)) { dx = dy = 0; break; }
                if (m.flee == 0) towards(m.x, m.y);
                else {
                    if ((rng_.next() & 1) == 0) { towards(m.x, m.y); dx = -dx; dy = -dy; }
                    else randomDir();
                    if (++m.count > 3) { m.flee = 0; m.count = 0; }
                }
                adjust(slide(m.x, m.y, dx, dy));
                if (m.x + dx == hx && m.y + dy == hy) {
                    dx = dy = 0;
                    if (wc < 0) { sound(4); changeHealth(-c.damage); }
                    if (++m.count > 1) { m.flee = 1; m.count = 0; }
                }
                if (obj(m.x + dx, m.y + dy) == -1) {
                    moved = false;
                    if (floorOk(m.x + dx, m.y + dy)) moved = true;
                    if (moved) { m.x = int16_t(m.x + dx); m.y = int16_t(m.y + dy); }
                } else dx = dy = 0;
                if (m.flee == 0 && ++m.count > 14) { m.flee = 1; m.count = 0; }
                break;
            case 2:              // wanders, half the time towards the hero
            case 3:              // wanders, closing in when next to the hero
                if (!(monTick_ & 1)) { still = true; break; }
                if (c.movement == 2) {
                    if ((rng_.next() & 1) == 0) randomDir(); else towards(m.x, m.y);
                } else {
                    if (iabs(m.x - hx) < 2 && iabs(m.y - hy) < 2 && (rng_.next() & 1)) towards(m.x, m.y);
                    else randomDir();
                }
                adjust(slide(m.x, m.y, dx, dy));
                if (m.x + dx == hx && m.y + dy == hy) {
                    dx = dy = 0;
                    if (wc < 0) { sound(4); changeHealth(-c.damage); }
                }
                if (obj(m.x + dx, m.y + dy) == -1) {
                    moved = false;
                    if (floorOk(m.x + dx, m.y + dy)) moved = true;
                    if (moved) { m.x = int16_t(m.x + dx); m.y = int16_t(m.y + dy); }
                    break;
                }
                still = true;
                break;
            case 4:              // stands still, turned to the hero
                towards(m.x, m.y);
                moved = false;
                break;
            case 5:              // falls down the screen, then starts again at the top
                if (m.shot == 0) { m.sx = m.x; m.sy = m.y; m.shot = 1; }
                if (m.placed == 0) { m.x = m.sx; m.y = m.sy; m.placed = 1; }
                if (!(monTick_ & 1)) { still = true; break; }
                dx = 0; dy = 1;
                if (((m.x == hx && m.y == hy && hy == 0) || (m.x == hx && m.y - hy == -1)) && wc < 0) {
                    sound(4); changeHealth(-c.damage);
                }
                if (slide(m.x, m.y, 0, 1) == 1) {
                    ++m.y; moved = true;
                } else {
                    const int below = obj(m.x, m.y + 1);
                    if (below != 0) {
                        const bool enemy = below >= 0 && below < int(data_.tiles.size()) && (data_.tiles[below].flags & kEnemy);
                        if (enemy) { ++m.y; moved = true; }
                        else { m.placed = 0; dx = dy = 0; moved = false; reset = true; }
                    }
                }
                break;
            case 6:              // keeps its distance, rushing in now and then
                if (monTick_ % 3 != 0) { still = true; break; }
                if (m.chase == 0) m.chase = (monTick_ % 10 == 0) ? 1 : 0;
                if (m.chase == 0) {
                    dx = m.x < hx ? -1 : (hx < m.x ? 1 : 0);
                    dy = m.y < hy ? -1 : (m.y <= hy ? 0 : 1);
                } else {
                    dx = hx < m.x ? -1 : (m.x < hx ? 1 : 0);
                    dy = hy < m.y ? -1 : (m.y < hy ? 1 : 0);
                }
                if (iabs(m.x - hx) < 6 && iabs(m.y - hy) < 6) randomDir();
                adjust(slide(m.x, m.y, dx, dy));
                if (m.x + dx == hx && m.y + dy == hy) {
                    dx = dy = 0;
                    if (wc < 0) {
                        if (monTick_ % 3 == 0) sound(4);
                        changeHealth(-c.damage);
                    }
                    if (++m.chase > 4) m.chase = 0;
                }
                if (obj(m.x + dx, m.y + dy) == -1) {
                    moved = false;
                    if (floorOk(m.x + dx, m.y + dy)) moved = true;
                    if (moved) { m.x = int16_t(m.x + dx); m.y = int16_t(m.y + dy); }
                    break;
                }
                still = true;
                break;
            default:             // other styles leave dx, dy as they were
                break;
        }
        if (still) dx = dy = 0;

        // ---- draw it where it now is (1018:1d40)
        if (dx == 0 && dy == 0) {
            dx = m.x < hx ? 1 : (hx < m.x ? -1 : 0);
            dy = m.y < hy ? 1 : (hy < m.y ? -1 : 0);
        } else if (moved) {
            setObj(m.x - dx, m.y - dy, -1);
        }
        if (reset) {
            setObj(m.x, m.y, -1);
            m.x = m.sx; m.y = m.sy;
            reset = false;
            m.anim = 0;
        } else if (c.movement == 5) {
            switch (m.anim) {
                case 0: fdx = 0; fdy = -1; break;
                case 1: fdx = 0; fdy = 1; break;
                case 2: fdx = -1; fdy = 0; break;
                case 3: fdx = -1; fdy = 1; break;
                default: break;
            }
            setObj(m.x, m.y, frameFacing(m.character, fdx, fdy));
            if (++m.anim > 3) m.anim = 0;
        } else {
            setObj(m.x, m.y, frameFacing(m.character, dx, dy));
        }
    }
}

// ---------------------------------------------------------------- the hero's attack

// Space / Insert (1018:877c) or the right button (1018:6f44) in state 3: a
// diagonal facing turns into a straight swing, and there must be room on that side.
bool Play::attack() {
    if (state_ != GameState::Standing || weapon_ < 0 || showing()) return false;
    int ax = fdx_, ay = fdy_;
    if (fdx_ != 0 && fdy_ != 0) {
        if (fdx_ < 0 && fdy_ < 0) { ax = 0; ay = -1; }
        else if (fdx_ == 1 && fdy_ < 0) { ax = 0; ay = -1; }
        else if (fdx_ < 0 && fdy_ == 1) { ax = -1; ay = 0; }
        else if (fdx_ == 1 && fdy_ == 1) { ax = 1; ay = 0; }
        else { ax = atkDx_; ay = atkDy_; }
    }
    atkDx_ = ax; atkDy_ = ay;
    const Zone& z = data_.zones[zone_];
    if (ax != 0) {
        if (ax < 0 ? hx_ < 1 : hx_ > z.width - 2) return false;
    } else if (ay != 0) {
        if (ay < 0 ? hy_ < 1 : hy_ > z.height - 2) return false;
    } else return false;
    attackFrame_ = 0;
    state_ = GameState::Attacking;
    event_ = PlayEvent::Attack;
    return true;
}

// 1018:09fe's sound and 1018:a628: what frame `frame` of the swing reaches. The
// weapon's kind comes from its item: the whip (tile 0x1C1) reaches two cells, the
// machete and sword (0x1B6, 0x42A) sweep the three cells in front, and anything
// with a shot frame fires up to three cells. A weapon that is none of these does
// nothing. Each frame then runs the use-item scripts at the cell reached, with
// the weapon as the item used.
void Play::attackStep(int frame) {
    if (weapon_ < 0) return;
    const Character& w = data_.characters[weapon_];
    if (frame == 0) sound(w.weaponOrSound);
    const int hx = hx_, hy = hy_, dx = atkDx_, dy = atkDy_;
    const int saved = usedItem_;
    usedItem_ = w.frames[7];
    int dmg = w.damage;
    if (difficulty < 50) dmg = (difficulty / -5 + 10) * dmg;
    if (dmg < 1) dmg = 1;
    const int tile = w.frames[7];
    int kind = 0;
    if (tile == 0x1C1) kind = 1;
    else if (tile == 0x1B6 || tile == 0x42A) kind = 2;
    else if (weaponFrame(weapon_, 0, -1, 0, 1) >= 0) kind = 3;
    int tx = hx + dx, ty = hy + dy;                                             // iStack_2e, iStack_30
    auto isEnemy = [&](int t) { return t >= 0 && t < int(data_.tiles.size()) && (data_.tiles[t].flags & kEnemy); };
    auto hit = [&](int x, int y) {                                              // 1010:1b16
        for (MonsterState& m : zs_[zone_].mon) {
            if (m.on == 0 || m.x != x || m.y != y) continue;
            if (m.character < 0 || m.character >= int(data_.characters.size())) continue;
            const Character& c = data_.characters[m.character];
            m.hits = int16_t(m.hits + dmg);
            if (m.hits < c.health) return false;
            sound(0x13);
            if (c.weaponOrSound >= 0) {                                         // its shot vanishes with it
                const int t = weaponFrame(c.weaponOrSound, 0, m.sdx, m.sdy, 0);
                if (obj(m.sx, m.sy) == t) setObj(m.sx, m.sy, -1);
            }
            m.character = -1;
            return true;
        }
        return false;
    };
    auto strike = [&](int x, int y) {                                           // hit and clear if it dies
        if (isEnemy(obj(x, y)) && hit(x, y)) setObj(x, y, -1);
    };
    // The sweep's side cells: (offset y, offset x) of the cell checked at frames 1 and 3.
    auto sweep = [&](int side) {                                                // side -1 (frame 1), 0 (frame 2), +1 (frame 3)
        int oy = 0, ox = 0, chk = -1;
        if (dx == 0 || dy != 0) {
            if (dy != 0 && dx == 0) {
                chk = side == 0 ? obj(hx, hy + dy) : obj(hx + side, hy + dy);
                oy = dy; ox = side == 0 ? dx : side;
            } else chk = obj(tx, ty);
        } else {
            chk = side == 0 ? obj(hx + dx, hy) : obj(hx + dx, hy + side);
            oy = side == 0 ? 0 : side; ox = dx;
        }
        if (isEnemy(chk) && hit(hx + ox, hy + oy)) setObj(hx + ox, hy + oy, -1);
        tx = hx + ox; ty = hy + oy;
    };
    bool run = true;
    if (frame == 1) {
        if (kind == 2) sweep(-1);
        else if (kind == 1 || kind == 3) strike(tx, ty);
        else run = false;
    } else if (frame == 2) {
        if (kind == 1) { tx = hx + 2 * dx; ty = hy + 2 * dy; strike(tx, ty); }
        else if (kind == 2) sweep(0);
        else if (kind == 3) {
            const int near = obj(tx, ty);
            tx = hx + 2 * dx; ty = hy + 2 * dy;
            if (near < 0) strike(tx, ty);
        } else run = false;
    } else if (frame == 3) {
        if (kind == 1) strike(tx, ty);
        else if (kind == 2) sweep(1);
        else if (kind == 3) {
            const int a = obj(tx, ty), b = obj(hx + 2 * dx, hy + 2 * dy);
            tx = hx + 3 * dx; ty = hy + 3 * dy;
            if (a < 0 && b < 0) strike(tx, ty);
        } else run = false;
    } else run = false;
    if (run) {
        runEvent(EvUseItem, tx, ty, 0, 0);                                      // 1018:ad71; its flags are ignored
        pendingZone_ = -1;
    }
    usedItem_ = saved;
}

} // namespace da
