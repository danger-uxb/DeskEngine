// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// Walking the hero round a generated world, and the scripts that bring it to life.
// A port of the original's movement routine (1018:733e) and the routines it
// calls: edges (1010:17a2), hotspot lookup (1010:172e), sliding round
// obstacles (1010:2708), walking frames (1010:076e), the camera (1010:bc8c),
// doors (1018:2e48), travel (1018:2bf0) and the zone switch (1018:0000).
// Milestone 4 adds the script interpreter (1010:2910 / 1010:2eb6), the inventory,
// picking items up, using them, talking to characters and the scripted rides.
// Milestone 5 adds the monsters (1018:0eb8 set-up, 1018:1018 their tick), the
// hero's weapons and attack (1018:09fe / 1018:a628) and health (1018:a172).
// Milestone 6 adds the sounds (1010:e43c), the win and lose screens (1018:20a8 /
// 1018:2384) with the score (1018:e514), the map and its hints (1018:8a54,
// 1018:518e) and Brody's lines once the game is won (1018:37ec).
#pragma once
#include <cstdint>
#include <array>
#include <deque>
#include <string>
#include <vector>
#include "daw.h"
#include "worldfill.h"
#include "worldgen.h"

namespace da {

// Edge test for a cell (1010:17a2): 0 inside the zone, 1 outside a room (rooms
// have no exits), 2 off the top, 3 off the bottom, 4 off the left, 5 off the
// right, 0x63 off a corner.
int edgeCode(const Zone& z, int x, int y);

// First enabled hotspot at (x, y), as an index into the list, or -1 (1010:172e).
int hotspotAt(const std::vector<Hotspot>& hs, int x, int y);

// Sliding round an obstacle (1010:2708). objectAt(x, y) returns the object-layer
// tile there (-1 = none). `odd` stands in for the original's GetTickCount() & 1,
// which picks the side to try first. Returns -1 off the zone, 0 no way round,
// 1 the target is free, 2/3 step right/left as well, 4/5 step down/up as well.
template <class F>
int slideDir(int w, int h, int x, int y, int dx, int dy, bool flag, bool odd, F objectAt);

// Index into Character::frames for a step (1010:076e). anim is the 0..3 tick
// counter (0/2 standing, 1 first walking pose, 3 second); dx/dy the direction.
int walkFrameIndex(int anim, int dx, int dy);

// The 288 x 288 pixel view's top-left corner for a hero at tile (hx, hy) (1010:bc8c).
void cameraFor(int zoneWidth, int hx, int hy, int& camX, int& camY);
// 1018:699c's walking direction for the mouse at x, y with the hero's top-left at
// hx, hy, all in the play area's pixels at the original's size (0-287).
void mouseDirection(int x, int y, int hx, int hy, int& dx, int& dy);

enum class PlayEvent {
    None, Walked, Idle, NoGo, Edge, DoorIn, DoorOut, Travel, Teleporter, Teleported,
    Pushed, ItemHere, Character, Blocked,
    ItemShown, ItemTaken, Talked, UsedItem, NothingHappens, Won, Lost,
    Hurt, Attack, Armed, Healed, MapHint,
};
const char* eventName(PlayEvent e);

// Script events (the last argument of 1010:2910).
enum ScriptEvent { EvWalkOn = 1, EvBump = 2, EvUseItem = 3, EvSetUp = 4, EvArrived = 5 };

// Game states (doc +0x4a). Play uses the ones walking needs.
constexpr int kFruitSound = 20;           // the EXE's WAVE resource 102 (1018:3ffd)

enum class GameState { Walking = 2, Standing = 3, Map = 7, Attacking = 8, ItemShown = 9 };

// A monster as the original's zone object holds it (1010:13e2, 0x24 bytes).
// The fields change meaning with the character's movement style (1018:1018).
struct MonsterState {
    int16_t character = -1;     // +0x04: character, -1 once killed
    int16_t x = -1, y = -1;     // +0x06 / +0x08
    int16_t hits = 0;           // +0x0a: damage taken so far
    int16_t on = 1;             // +0x0c: enabled (script instructions 22-25)
    int16_t chase = 0;          // +0x0e: movement 6, chasing (1) or keeping away (0)
    int16_t sx = 0, sy = 0;     // +0x10 / +0x12: its shot's cell; movement 5: where it starts
    int16_t count = 0;          // +0x14
    int16_t placed = 0;         // +0x16: movement 5, back at the start
    int16_t flee = 0;           // +0x18: movement 1, backing off after a hit
    int16_t unused1a = 0;       // +0x1a: never used, but saved
    int16_t sdx = 0, sdy = 0;   // +0x1c / +0x1e: its shot's direction
    int16_t shot = 0;           // +0x20: steps the shot has flown; movement 5: start saved
    int16_t anim = 0;           // +0x22: movement 5, frame turn
};

// Per-zone state the game keeps while playing (fields of the original's zone object).
struct ZoneState {
    std::array<uint16_t, 18 * 18 * 3> grid{};  // +0x0e: tiles, always 18 x 18 (rooms use the top-left 9 x 9)
    bool visited = false;                      // +0x08
    int16_t counter = 0;                       // +0x7fa
    int16_t dice = -1;                         // +0x7fc
    std::vector<uint8_t> actionOff;            // action +0x20: switched off for good
    std::vector<MonsterState> mon;             // +0x7c6 / +0x7ca: the monsters
    int doorX = 0, doorY = 0;                  // +0x7fe / +0x800: where its door was used
};

// Per-cell flags the game adds to the generator's world cells.
struct CellState {
    bool visited = false;   // +0x0c
    bool used = false;      // +0x0e: the cell's item has been used here (or a ride has arrived)
    bool solved = false;    // +0x10
};

// What the screen shows during a script: the back buffer the original draws into
// (1010:e934 and friends) as copied to the window (1018:0670).
struct ShowFrame {
    int zone = -1, camX = 0, camY = 0;
    std::array<uint16_t, 18 * 18 * 3> layers{};
    std::array<int16_t, 18 * 18> overlay{};    // tile drawn straight onto the screen (instruction 16), -1 none
    std::array<int16_t, 18 * 18> hero{};       // hero frame drawn in this cell, -1 none
};

// One step of a script's playback: show a frame, wait, or show speech until dismissed.
struct ShowStep {
    enum Kind { Frame, Wait, Speech, Sound } kind = Frame;
    int frame = -1;                            // index into the frames
    int ms = 0;
    std::string text;
    int x = -1, y = -1;                        // speaker's cell; -1 = the hero
    bool onMap = false;                        // x, y are a map cell (the map's hints)
};

class Play {
public:
    Play(const GameData& data, const World& world);

    // Game start (1010:9b20): the start cell's zone, hero on tile (11, 5).
    void start();
    // For testing: start on map cell (mx, my), hero at (hx, hy) of its zone.
    void startAt(int mx, int my, int hx, int hy);

    // One tick of the original's game timer (1018:2042). With a direction it is
    // the walking state (2): one step (1018:733e). Without, the standing state
    // (3): idle frame, items under the hero, walk-on scripts, rides.
    // `drag` is Shift: push or pull a movable block.
    void tick(int dx, int dy, bool drag);

    // Real-time driving, for the viewer: runs ticks every `tickMs` and plays back
    // scripts. Direction keys: keyDown on press, keyUp on release.
    void update(uint32_t ms, bool drag);
    void keyDown(int dx, int dy);
    void keyUp(int dx, int dy);
    // Space: take a shown item (1018:877c, state 9) or close the speech shown.
    void confirm();
    // The teleporter's map (state 7, 1018:4f2e with view+0x64 set): choosing a
    // visited empty screen with a pad takes the hero there; anything else closes it.
    // Returns true if the hero teleported.
    bool mapChoose(int mx, int my);
    void mapCancel();
    // The map (state 7, sub-state 4): opened from a teleporter pad (teleport mode)
    // or with M when the map is the first item carried (1018:8a54).
    bool mapOpen() const { return state_ == GameState::Map && sub_ == 4; }
    bool teleportMap() const { return mapOpen() && teleportMode_; }
    bool openMap();                            // M (1018:8a54); false if it can't
    // Hint for a visited map cell (1018:549c ... 57b2), as the map shows it; empty
    // when the original says nothing. `ids` gets the string ids, for tests.
    std::string mapHint(int mx, int my, std::vector<int>* ids = nullptr) const;
    // The win and lose screens (state 7, sub-states 2 and 3).
    bool winScreen() const { return state_ == GameState::Map && sub_ == 2; }
    bool loseScreen() const { return state_ == GameState::Map && sub_ == 3; }
    int score() const { return score_; }       // doc +0x54, shown on the win screen
    // Palette cycling calls so far (1018:8e40); cyclePalette() turns it into colours.
    uint32_t paletteCalls() const { return paletteCalls_; }
    // Left click on the win screen once it has been up for 51 ticks (1018:50d6):
    // back to where the hero was. Returns true if it went back.
    bool leaveWinScreen();
    // Map cells that would take the hero somewhere if chosen now.
    bool teleportTarget(int mx, int my) const;
    // Use inventory item `slot` on cell (x, y) of the current zone (1018:3e48).
    // On the hero himself, a weapon is taken in hand and food or medicine eaten.
    void useItem(int slot, int x, int y);
    // Strike with the weapon in hand (Space, Insert or the right mouse button in
    // the standing state: 1018:877c / 1018:6f44). Returns true if the swing started.
    bool attack();
    uint32_t tickMs = 140;                     // the original's default game speed (doc +0x109c)

    // Tests: scripts' waits and speech pass at once.
    bool headless = false;

    // ---- what there is to draw
    int zone() const { return zone_; }
    int mapX() const { return mapX_; }
    int mapY() const { return mapY_; }
    int heroX() const { return hx_; }
    int heroY() const { return hy_; }
    int heroTile() const { return heroTile_; }
    bool heroHidden() const { return heroHidden_; }
    int camX() const { return camX_; }           // pixels, multiples of 32
    int camY() const { return camY_; }
    bool inRoom() const;
    GameState state() const { return state_; }
    PlayEvent event() const { return event_; }
    int eventArg() const { return eventArg_; }   // tile, zone or hotspot type, by event
    uint32_t zoneChanges() const { return zoneChanges_; }
    // The screen changes the original draws while the game waits: the scroll over
    // an edge (1018:47b8: 18 steps of 16 pixels, 50 ms apart) and the wipe for
    // doors, rides and Open (1018:0000: steps 0-10, one a tick). The serial goes up
    // with each one; the viewer animates it and holds the game meanwhile.
    enum class Transition { None, Scroll, Wipe };
    uint32_t transitionSerial() const { return transSerial_; }
    Transition transition() const { return trans_; }
    int transitionDx() const { return transDx_; }
    int transitionDy() const { return transDy_; }
    // The mouse (1018:699c, WM_MOUSEMOVE and the button): x, y in the play
    // area's pixels at the original's size (0-287). Holding the left button walks
    // towards the pointer; any mouse move takes over from the keys.
    void mouseMove(int x, int y, bool leftButton);
    void mouseUp();
    void keyRepeat(int dx, int dy) { if (heldDx_ == 0 && heldDy_ == 0) { heldDx_ = dx; heldDy_ = dy; } }
    bool mouseWalking() const { return mouseHeld_; }
    bool keyWalking() const { return heldDx_ != 0 || heldDy_ != 0; }    // view +0x42
    // 1018:68f0 (in OnSetCursor): with the pointer over the play area the hero turns
    // to face it, using the walking frame while walking, else the standing one.
    void faceMouse() {
        if (!show_.empty() || (state_ != GameState::Standing && state_ != GameState::Walking)) return;
        setFrame(state_ == GameState::Walking ? anim_ : 0);
    }
    bool visited(int z) const { return z >= 0 && z < int(zs_.size()) && zs_[z].visited; }
    bool cellVisited(int x, int y) const { return cells_[y * 10 + x].visited; }
    const CellState& cellState(int x, int y) const { return cells_[y * 10 + x]; }
    const std::vector<int>& inventory() const { return inv_; }
    int won() const { return won_; }             // doc +0x50: 1 won, -1 lost
    // Health (doc +0x1096 / +0x1098): `level` 1-3 (the meter's colour) and the
    // damage within it, 1-100. Dead at level 3, damage 100.
    int healthLevel() const { return health98_; }
    int healthDamage() const { return health96_; }
    int health() const { return 0x191 - 100 * health98_ - health96_; }   // as script condition 22 reads it
    int difficulty = 50;                         // doc +0x109a: 0-100, from the options (default 50)
    // The weapon in hand (doc +0xc2e): a character, or -1.
    int weapon() const { return weapon_; }
    int weaponTile() const;                      // its inventory item, or -1
    // The swing being drawn (state 8): frame 0-3 and direction; -1 when not attacking.
    int attackFrame() const { return state_ == GameState::Attacking ? attackShown_ : -1; }
    int attackDx() const { return atkDx_; }
    int attackDy() const { return atkDy_; }
    // Tile of a weapon's frame (1010:0840): part 0 the shot or blade ahead, 1 the
    // hero holding it, 2 the cell ahead; anim 1 or 2. -1 when it has none.
    int weaponFrame(int character, int part, int dx, int dy, int anim) const;
    // Every sound asked for, in order (sound numbers as the original's 1010:e43c
    // takes them). Scripts' sounds also sit on the playback timeline, where they
    // belong to a moment of the script; this list is the plain record.
    std::vector<int> sounds;
    // The sounds to play now, for the viewer: everything except scripts' sounds,
    // which join this queue when their moment on the playback timeline comes
    // (so none is played twice). The viewer empties it.
    std::vector<int> liveSounds;
    // Sound and music switched on (doc +0x1092 / +0x1094, the INI's PlaySound and
    // PlayMusic). Play only records them; the viewer's player checks them.
    bool soundOn = true, musicOn = true;
    // Games won (doc +0x10a0, the INI's [OPTIONS] Count); a win adds one, up to 11.
    int gamesWon = 0;
    // When the world was built (doc +0x58, seconds) and, for tests, the time now
    // (-1: the clock). The score's time part counts from it.
    int64_t startTime = 0, timeNow = -1;
    // Difficulty each time sound 0 was asked for (doc +0x16a; 1010:e43c), which
    // the score averages.
    const std::vector<int16_t>& schwingLog() const { return schwing_; }
    std::vector<int16_t>& schwingLogRef() { return schwing_; }
    int computeScore() const;                  // 1018:e514
    // Facing (view +0x9a / +0x9c): the last direction walked.
    int faceX() const { return fdx_; }
    int faceY() const { return fdy_; }
    // An item on show (state 9): tile and cell, blinking until taken.
    int shownItem() const { return state_ == GameState::ItemShown ? showItem_ : -1; }
    int shownX() const { return showX_; }
    int shownY() const { return showY_; }
    bool blinkOn() const { return (blink_ & 2) == 0; }

    // Script playback: while showing(), draw frame() instead of the live zone,
    // and the speech when speech() isn't empty.
    bool showing() const { return !show_.empty(); }
    const ShowFrame* frame() const { return curFrame_ >= 0 ? &frames_[curFrame_] : nullptr; }
    const ShowStep* speech() const;
    // Speech outside scripts (talking to a character), shown the same way.

    // Tile at (x, y, layer) of a zone as it is now (items placed, blocks moved).
    uint16_t tileAt(int z, int x, int y, int layer) const;
    const std::vector<Hotspot>& hotspots(int z) const { return world_.hotspots[z]; }
    const World& world() const { return world_; }
    const ZoneState& zoneState(int z) const { return zs_[z]; }

    // ---- test hooks (scripts against the original)
    ZoneState& zoneStateRef(int z) { return zs_[z]; }
    CellState& cellStateRef(int x, int y) { return cells_[y * 10 + x]; }
    std::vector<Hotspot>& hotspotsRef(int z) { return world_.hotspots[z]; }
    std::vector<int>& inventoryRef() { return inv_; }
    void setHero(int x, int y) { hx_ = x; hy_ = y; }
    void refreshCamera() { camera(); setFrame(0); }
    void setZone(int z, int mx, int my) { zone_ = z; mapX_ = mx; mapY_ = my; }
    void setUsedItem(int t) { usedItem_ = t; }
    MsRand& rng() { return rng_; }
    uint32_t runEvent(int event, int x, int y, int dx, int dy);   // 1010:2910
    int pendingZone() const { return pendingZone_; }
    int over() const { return over_; }
    std::vector<std::pair<int, int>> invCalls;  // tests: (0 add / 1 remove, tile) for every call
    void setArrivalPass(bool on) { arrivalPass_ = on; }
    void monsterTick();                        // 1018:1018
    void monsterSetup();                       // 1018:0eb8
    void changeHealth(int delta);              // 1018:a172
    void attackStep(int frame);                // 1018:09fe's logic, ending in 1018:a628
    int monsterAt(int x, int y) const;         // 1018:0fa2: its character, or -1
    void setHealth(int level, int dmg) { health98_ = level; health96_ = dmg; }
    void setWeapon(int character) { weapon_ = character; }
    void setFacing(int dx, int dy) { fdx_ = dx; fdy_ = dy; }
    void setState(GameState s) { state_ = s; }
    void setWon(int w) { won_ = w; }
    void setOver(int o) { over_ = o; }
    // Tests: leave a win or lose screen at once, back where the hero was.
    void testResume() {
        if ((!winScreen() && !loseScreen()) || savedZone_ < 0) return;
        zone_ = savedZone_; hx_ = savedX_; hy_ = savedY_; camera();
        heroHidden_ = false; state_ = GameState::Standing; sub_ = 0;
    }
    int sub() const { return sub_; }
    int endTicks() const { return endTicks_; }
    int savedZone() const { return savedZone_; }
    void clearOver() { over_ = 0; }
    void setTickParity(int p) { parityOverride_ = p; }
    int16_t& monsterClock() { return monTick_; }

private:
    friend class SaveGame;                     // savegame.cpp: the .WLD files
    const GameData& data_;
    World world_;                              // this game's copy; play changes its hotspots
    std::vector<ZoneState> zs_;
    std::array<CellState, 100> cells_{};
    std::vector<int> inv_;                     // doc +0x7c: inventory, tile ids in order
    int zone_ = -1, mapX_ = 0, mapY_ = 0;      // doc +0x1a2, +0xc28, +0xc2a
    int hx_ = 0, hy_ = 0;                      // doc +0x10a2 / +0x10a4, in tiles
    bool heroHidden_ = false;                  // doc +0xc38
    int fdx_ = 0, fdy_ = 0;                    // view +0x9a / +0x9c: the key's direction
    int anim_ = 0;                             // view +0x98
    int heroTile_ = -1;                        // doc +0x10ae
    int hero_ = 0;                             // doc +0x10b2: the hero character
    int camX_ = 0, camY_ = 0;
    int usedItem_ = -1;                        // doc +0x10c0: item being used, or tile bumped
    int over_ = 0;                             // doc +0x4e: 1 won, -1 lost, until handled
    int sub_ = 0;                              // doc +0x4c: state 7's screen (2 win, 3 lose, 4 map)
    bool teleportMode_ = false;                // view +0x64: the map was opened from a pad
    int mapZone_ = -1;                         // view +0xa0: zone under the map
    int savedZone_ = -1, savedX_ = 0, savedY_ = 0;   // doc +0x108e, +0x108a / +0x108c
    int endTicks_ = 0;                         // view +0x92: ticks the win screen has been up
    int score_ = 0;                            // doc +0x54
    uint32_t paletteCalls_ = 0;                // view +0x50 and the cycled entries' state
    bool enterPending_ = false;                // state 11 after Open (1018:291a): enter the zone on the next tick
    std::vector<int16_t> schwing_;             // doc +0x16a
    int won_ = 0;                              // doc +0x50
    int health96_ = 1, health98_ = 1;          // doc +0x1096 / +0x1098, as a new game sets them (1010:49c4)
    int weapon_ = -1;                          // doc +0xc2e: the weapon character in hand
    int16_t monTick_ = 0;                      // view +0x5c: the monsters' tick counter
    int atkDx_ = 0, atkDy_ = 0;                // view +0x80 / +0x82: the swing's direction
    int attackFrame_ = 0, attackShown_ = 0;    // view +0x84
    int parityOverride_ = -1;                  // tests: GetTickCount() & 1
    GameState state_ = GameState::Standing;
    MsRand rng_;
    uint32_t ticks_ = 0, zoneChanges_ = 0;
    PlayEvent event_ = PlayEvent::None;
    int eventArg_ = -1;
    // state 9: item on show
    int showItem_ = -1, showX_ = 0, showY_ = 0, showHotspot_ = -1, blink_ = 0;
    // input
    int heldDx_ = 0, heldDy_ = 0, pendDx_ = 0, pendDy_ = 0;
    bool mouseHeld_ = false;                   // view +0x3a
    int mouseDx_ = 0, mouseDy_ = 0;            // view +0x9a / +0x9c
    Transition trans_ = Transition::None;
    uint32_t transSerial_ = 0;
    int transDx_ = 0, transDy_ = 0;
    bool pending_ = false;
    uint32_t clock_ = 0;
    // script playback
    std::vector<ShowFrame> frames_;
    std::deque<ShowStep> show_;
    int curFrame_ = -1;
    uint32_t waitLeft_ = 0;
    ShowFrame back_;                           // the back buffer scripts draw into
    bool arrivalPass_ = false;                 // view +0x44: first arrival pass, cut short by "move hero"
    int pendingZone_ = -1;                     // instruction 34: zone to go to after the script

    int obj(int x, int y) const;               // object layer, -1 = none (1010:183c)
    void setObj(int x, int y, int t);          // 1010:1896
    int16_t grid(int idx) const;               // raw zone memory, as scripts address it
    void setGrid(int idx, int v);
    std::vector<Hotspot>& hs() { return world_.hotspots[zone_]; }
    void setFrame(int anim);                   // 1010:076e
    void camera() { cameraFor(data_.zones[zone_].width, hx_, hy_, camX_, camY_); }
    void step(bool drag);                      // 1018:733e
    void standing();                           // 1018:2042, state 3
    void pickUpUnderHero();                    // 1018:3198
    void travelCheck();                        // 1018:30a8
    bool enterNeighbour(int edge, int tx, int ty);
    bool travel(const Hotspot& h);             // 1018:2bf0
    void door(const Hotspot& h);               // 1018:2e48
    void switchZone(int z, bool setUpMonsters = true);   // 1018:0000, step 5
    void placeItems(int z);                    // 1020:07ae on the play grid
    void showItem(int tile, int x, int y, int hotspot);
    void takeItem();                           // 1018:877c, state 9
    void addItem(int tile);                    // 1018:afba
    void removeItem(int tile);                 // 1018:b1ea
    void talk(int tx, int ty, int tile);       // 1018:37ec
    void say(const std::string& text, int x, int y);
    void afterScript(uint32_t flags);
    void sound(int n, bool fromScript = false);   // 1010:e43c
    void gameOver();                           // 1018:20a8 / 1018:2384
    bool odd() const { return parityOverride_ >= 0 ? parityOverride_ != 0 : (ticks_ & 1) != 0; }   // GetTickCount() & 1
    int frameFacing(int character, int dx, int dy) const;   // 1010:0754
    // script machinery (play_script.cpp)
    bool condition(const Op& c, int event, int x, int y, int dx, int dy);
    uint32_t instructions(int action);         // 1010:2eb6
    std::string substitute(const std::string& text) const;
    void renderCell(int x, int y);             // 1010:e934 into the back buffer
    void renderAll();                          // 1010:eb1c
    void present();                            // 1018:0670: copy the back buffer to the screen
    void beginScript();
    void endScript();
    void advanceShow();
    bool scripting_ = false;
};

// ---- template body ----------------------------------------------------------
template <class F>
int slideDir(int w, int h, int x, int y, int dx, int dy, bool flag, bool odd, F objectAt) {
    int tx = x + dx, ty = y + dy;
    if (tx < 0 || ty < 0 || tx >= w || ty >= h) return -1;
    const int s = odd ? -1 : 1;                // GetTickCount() & 1
    const int ox = tx, oy = ty;
    int found = 0;
    if (objectAt(tx, ty) < 0) return 1;
    if (dx == 0 && dy != 0) {                  // straight up or down: try the sides
        int c = tx - s;
        if (c >= 0 && (objectAt(c, ty) < 0 || flag)) { tx = c; found = 1; }
        if (!found) {
            c = tx + s;
            if (c < w && (objectAt(c, ty) < 0 || flag)) { tx = c; ++found; }
        }
    } else if (dy == 0 && dx != 0) {           // straight left or right
        int c = ty - s;
        if (c >= 0 && (objectAt(tx, c) < 0 || flag)) { ty = c; found = 1; }
        if (!found) {
            c = ty + s;
            if (c < h && (objectAt(tx, c) < 0 || flag)) { ty = c; ++found; }
        }
    } else {                                   // diagonal: try each straight part
        int c = dx < 0 ? tx + 1 : tx - 1;
        if (objectAt(c, ty) < 0 || flag) { tx = c; found = 1; }
        if (!found) {
            c = dy < 0 ? ty + 1 : ty - 1;
            if (objectAt(tx, c) < 0 || flag) { ty = c; ++found; }
        }
    }
    if (!found) return 0;
    if (oy > ty) return 5;
    if (oy < ty) return 4;
    if (ox > tx) return 3;
    if (ox < tx) return 2;
    return 0;
}

} // namespace da
