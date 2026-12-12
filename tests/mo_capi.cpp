// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
// C wrapper around the monster, health and attack code (src/play_combat.cpp) for
// tests/compare_monsters.py. Every case starts from a fresh Play on the same world,
// with the zone's tiles and monsters copied in from the original's memory.
#include <memory>
#include "../src/play.h"
using namespace da;

static GameData g;
static World w;
static std::unique_ptr<Play> p;
static int zone = 0;

extern "C" int mo_load(const char* path) { std::string e; return g.load(path, e) ? 1 : 0; }
extern "C" int mo_world(uint32_t seed, int size) {
    GenSession s;
    w = generateWorld(g, seed, WorldSize(size), s);
    return w.ok ? 1 : 0;
}
extern "C" void mo_reset() { p = std::make_unique<Play>(g, w); p->headless = true; }

// zone, map cell, hero cell, health, difficulty, won flag, rand state, monster clock,
// GetTickCount parity, weapon character, facing
extern "C" void mo_setup(int z, int mx, int my, int hx, int hy, int level, int dmg, int diff, int won,
                         uint32_t rs, int clock, int parity, int weapon, int fx, int fy) {
    zone = z;
    p->setZone(z, mx, my);
    p->setHero(hx, hy);
    p->setHealth(level, dmg);
    p->difficulty = diff;
    p->setWon(won);
    p->rng().setState(rs);
    p->monsterClock() = int16_t(clock);
    p->setTickParity(parity);
    p->setWeapon(weapon);
    p->setFacing(fx, fy);
    p->setState(GameState::Attacking);
    p->clearOver();
}
extern "C" void mo_set_grid(const uint16_t* in) {
    auto& gr = p->zoneStateRef(zone).grid;
    for (size_t i = 0; i < gr.size(); ++i) gr[i] = in[i];
}
extern "C" void mo_get_grid(uint16_t* out) {
    const auto& gr = p->zoneState(zone).grid;
    for (size_t i = 0; i < gr.size(); ++i) out[i] = gr[i];
}
// The 16 words of a monster from +0x04 to +0x22 (the original's layout; +0x1a unused).
extern "C" int mo_monsters() { return int(p->zoneState(zone).mon.size()); }
extern "C" void mo_set_monster(int i, const int16_t* f) {
    MonsterState& m = p->zoneStateRef(zone).mon[i];
    m.character = f[0]; m.x = f[1]; m.y = f[2]; m.hits = f[3]; m.on = f[4]; m.chase = f[5];
    m.sx = f[6]; m.sy = f[7]; m.count = f[8]; m.placed = f[9]; m.flee = f[10];
    m.sdx = f[12]; m.sdy = f[13]; m.shot = f[14]; m.anim = f[15];
}
extern "C" void mo_get_monster(int i, int16_t* f) {
    const MonsterState& m = p->zoneState(zone).mon[i];
    f[0] = m.character; f[1] = m.x; f[2] = m.y; f[3] = m.hits; f[4] = m.on; f[5] = m.chase;
    f[6] = m.sx; f[7] = m.sy; f[8] = m.count; f[9] = m.placed; f[10] = m.flee; f[11] = 0;
    f[12] = m.sdx; f[13] = m.sdy; f[14] = m.shot; f[15] = m.anim;
}
extern "C" void mo_hero(int hx, int hy) { p->setHero(hx, hy); }
extern "C" void mo_parity(int v) { p->setTickParity(v); }
extern "C" void mo_monster_setup() { p->monsterSetup(); }
extern "C" void mo_monster_tick() { p->monsterTick(); }
extern "C" void mo_health(int delta) { p->changeHealth(delta); }
extern "C" void mo_attack(int frame, int dx, int dy) {
    p->setFacing(dx, dy);
    p->attack();                         // sets the swing's direction (state must be Standing for it to start)
    p->attackStep(frame);
}
extern "C" void mo_set_attack_dir(int dx, int dy) {
    p->setState(GameState::Standing);
    p->setFacing(dx, dy);
    p->attack();
}
extern "C" void mo_attack_step(int frame) { p->attackStep(frame); }
// level, damage, over, rand lo, rand hi, monster clock, state
extern "C" void mo_state(int32_t* out) {
    const uint32_t r = p->rng().state();
    out[0] = p->healthLevel(); out[1] = p->healthDamage(); out[2] = p->over();
    out[3] = int32_t(r & 0xFFFF); out[4] = int32_t(r >> 16); out[5] = p->monsterClock();
    out[6] = int(p->state());
}
extern "C" int mo_sounds(int* out) {
    int n = 0;
    for (int s : p->sounds) out[n++] = s;
    p->sounds.clear();
    return n;
}
extern "C" int mo_hotspots(int16_t* out) {      // enabled, arg pairs
    const auto& hs = p->hotspots(zone);
    for (size_t i = 0; i < hs.size(); ++i) { out[2 * i] = int16_t(hs[i].enabled); out[2 * i + 1] = hs[i].arg; }
    return int(hs.size());
}
