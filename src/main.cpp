// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// Viewer (milestone 6):
//   * loads DESKTOP.DAW and the palette from the original DESKADV.EXE (player's own copies)
//   * generates complete worlds with the ported generator - the same world the
//     original makes from the same seed - and draws every screen on the world map
//   * click a screen to open it; arrow keys then walk the map screen by screen
//   * Enter starts walking the hero round the world from the town
//   * the zone browser shows every zone in the data file as stored
//
// Usage: deskengine [folder-with-game-files] [--shot file.bmp world|screen|zone|play [seed|zone] ...]
//        --shot file.bmp play <seed> <moves> [hotspots 0/1] [map x y hero x y]   (moves: U D L R 7 9 1 3 ., lower case = Shift)
// Keys (world map): click  open a screen      N  new world      S  cycle world size
//                   Enter  play               Tab zone browser  F12 screenshot   Esc quit
// Keys (screen):    arrows next screen        H  hotspots        1/2/3 layers
//                   Esc / right-click  back to the map
// Keys (play):      arrows walk; Home/PgUp/End/PgDn or numpad 7/9/1/3 walk diagonally
//                   hold Shift to push or pull a block   Space take an item / close speech
//                   click an inventory item, then the hero or a cell next to him, to use it
//                   M the map (with the Map first in the inventory)   Ctrl+S save   Ctrl+O open
//                   Ctrl+E sound on/off   Ctrl+M music on/off   H hotspots   Esc back to the map
//                   drop a .WLD file on the window to open it
// Keys (zones):     arrows browse             H  hotspots        1/2/3 layers   Tab back to the map
#include <SDL.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include "audio.h"
#include "daw.h"
#include "font5x7.h"
#include "ini.h"
#include "savegame.h"
#include "palette.h"
#include "pixelscale.h"
#include "play.h"
#include "worldfill.h"
#include "worldgen.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO_TGA
#include "third_party/stb_image_write.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shlobj.h>
#undef near
#undef far
#endif

namespace {

constexpr int kViewW = 18 * da::kTileSize;   // 576
constexpr int kViewH = 18 * da::kTileSize;
constexpr int kPanelW = 320;
constexpr int kWinW = kViewW + kPanelW;       // the play area and panel, drawn at twice the original's pixels
constexpr int kWinH = kViewH;
// The window's picture at the original's own size ("1x"): a menu bar over the play
// area and panel at half the coordinates above. Window sizes are whole multiples.
constexpr int kCanvasW = kWinW / 2, kMenuH = 12, kCanvasH = kWinH / 2 + kMenuH;   // 448 x 300
const char* kVersion = "1.0.1";
constexpr int kMapCell = 54;                 // one screen on the map: 18 tiles x 3 px
constexpr int kMapX = 18, kMapY = 18;

enum class View { World, Screen, Zones, Play };
constexpr int kPlayTiles = 9;                   // the original shows 9 x 9 tiles (288 px)
constexpr int kPlayPx = kViewW / kPlayTiles;    // 64: each tile drawn twice its size

std::string joinPath(const std::string& dir, const char* file) {
    if (dir.empty()) return file;
    char last = dir.back();
    return (last == '/' || last == '\\') ? dir + file : dir + "/" + file;
}

bool fileExists(const std::string& p) {
    if (FILE* f = std::fopen(p.c_str(), "rb")) { std::fclose(f); return true; }
    return false;
}

// The program's own folder. DeskEngine is portable: everything it reads or writes
// lives here, in its own subfolder:
//   game\  DESKTOP.DAW, DESKADV.EXE and the sound files   saves\  .WLD files
//   settings\  DESKADV.INI                               screenshots\  F12 pictures
std::string baseFolder() {
    std::string b;
    if (char* p = SDL_GetBasePath()) { b = p; SDL_free(p); }
    return b;
}

// A subfolder of the program's folder, made if missing.
std::string subFolder(const char* name) {
    const std::string d = joinPath(baseFolder(), name);
    std::error_code ec;
    std::filesystem::create_directories(std::filesystem::u8path(d), ec);
    return d;
}

// Finds the folder holding DESKTOP.DAW: the command-line argument, then game\ beside
// the program, then (as before v0.6 fix1) the program's own folder and the current folder.
std::string findGameFolder(int argc, char** argv) {
    std::vector<std::string> candidates;
    if (argc > 1 && std::string(argv[1]).rfind("--", 0) != 0) candidates.push_back(argv[1]);
    const std::string base = baseFolder();
    candidates.push_back(joinPath(base, "game"));
    candidates.push_back(base);
    candidates.push_back("");
    for (auto& c : candidates) if (fileExists(joinPath(c, "DESKTOP.DAW"))) return c;
    return {};
}

// Direction of a movement key (the original's keys 0x21-0x28 in 1018:209f, plus the numpad).
bool directionOf(SDL_Keycode k, int& dx, int& dy) {
    switch (k) {
        case SDLK_LEFT: case SDLK_KP_4: dx = -1; dy = 0; return true;
        case SDLK_RIGHT: case SDLK_KP_6: dx = 1; dy = 0; return true;
        case SDLK_UP: case SDLK_KP_8: dx = 0; dy = -1; return true;
        case SDLK_DOWN: case SDLK_KP_2: dx = 0; dy = 1; return true;
        case SDLK_HOME: case SDLK_KP_7: dx = -1; dy = -1; return true;
        case SDLK_PAGEUP: case SDLK_KP_9: dx = 1; dy = -1; return true;
        case SDLK_END: case SDLK_KP_1: dx = -1; dy = 1; return true;
        case SDLK_PAGEDOWN: case SDLK_KP_3: dx = 1; dy = 1; return true;
        default: return false;
    }
}

// ---------------------------------------------------------------- first run
// The folders DeskEngine keeps beside itself, made at every start if missing.
void makeFolders() {
    for (const char* n : {"game", "saves", "settings", "screenshots"}) subFolder(n);
}

std::string upper(std::string s) {
    for (auto& c : s) c = char(std::toupper(static_cast<unsigned char>(c)));
    return s;
}

// The game's files a folder holds: DESKTOP.DAW, DESKADV.EXE, and the sound files.
struct GameFiles { bool daw = false, exe = false; int waves = 0, songs = 0; };
GameFiles gameFilesIn(const std::string& folder) {
    GameFiles g;
    std::error_code ec;
    for (auto& e : std::filesystem::directory_iterator(std::filesystem::u8path(folder.empty() ? "." : folder), ec)) {
        if (!e.is_regular_file(ec)) continue;
        const std::string n = upper(e.path().filename().u8string());
        if (n == "DESKTOP.DAW") g.daw = true;
        else if (n == "DESKADV.EXE") g.exe = true;
        else if (n.size() > 4 && n.substr(n.size() - 4) == ".WAV") ++g.waves;
        else if (n.size() > 4 && n.substr(n.size() - 4) == ".MID") ++g.songs;
    }
    return g;
}

// Copies the game's files from `from` (and folders below it, three deep) into game\.
// Files already there are kept. Returns how many were copied.
int copyGameFiles(const std::string& from, std::string& report) {
    const auto dest = std::filesystem::u8path(subFolder("game"));
    int copied = 0;
    std::error_code ec;
    std::filesystem::recursive_directory_iterator it(std::filesystem::u8path(from), std::filesystem::directory_options::skip_permission_denied, ec), end;
    for (; !ec && it != end; it.increment(ec)) {
        if (it.depth() > 3) { it.disable_recursion_pending(); continue; }
        if (!it->is_regular_file(ec)) continue;
        const std::string n = upper(it->path().filename().u8string());
        const bool wanted = n == "DESKTOP.DAW" || n == "DESKADV.EXE" ||
                            (n.size() > 4 && (n.substr(n.size() - 4) == ".WAV" || n.substr(n.size() - 4) == ".MID"));
        if (!wanted) continue;
        const auto to = dest / std::filesystem::u8path(n);
        if (std::filesystem::exists(to, ec)) continue;
        std::error_code cec;
        if (std::filesystem::copy_file(it->path(), to, cec)) ++copied;
        else report += "Could not copy " + it->path().u8string() + "\n";
    }
    return copied;
}

#ifdef _WIN32
std::string pickFolder(const char* title) {                                     // the Windows folder picker
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    wchar_t wtitle[256];
    MultiByteToWideChar(CP_UTF8, 0, title, -1, wtitle, 256);
    BROWSEINFOW bi{};
    bi.lpszTitle = wtitle;
    bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE | BIF_NONEWFOLDERBUTTON;
    std::string out;
    if (PIDLIST_ABSOLUTE id = SHBrowseForFolderW(&bi)) {
        wchar_t path[MAX_PATH];
        if (SHGetPathFromIDListW(id, path)) {
            char u8[MAX_PATH * 3];
            WideCharToMultiByte(CP_UTF8, 0, path, -1, u8, sizeof u8, nullptr, nullptr);
            out = u8;
        }
        CoTaskMemFree(id);
    }
    return out;
}
#endif

// When DESKTOP.DAW or DESKADV.EXE can't be found: says which files go where, and
// offers to open game\ or copy them from the original game's folder. Returns the
// folder to use, or empty to quit.
std::string gameSetup(int argc, char** argv) {
    for (;;) {
        std::string folder = findGameFolder(argc, argv);
        GameFiles g = folder.empty() ? GameFiles{} : gameFilesIn(folder);
        if (g.daw && g.exe) return folder;
        const std::string dest = subFolder("game");
        std::string missing;
        if (!g.daw) missing += "DESKTOP.DAW  ";
        if (!g.exe) missing += "DESKADV.EXE";
        const std::string msg =
            "DeskEngine plays the game from your own copy of Indiana Jones and his Desktop Adventures.\n"
            "It needs these files from the original game, copied into this folder:\n\n" + dest + "\n\n"
            "    DESKTOP.DAW    required: the game itself\n"
            "    DESKADV.EXE    required: read for its colours, messages and cursors (never run)\n"
            "    *.WAV, *.MID   optional: the sound effects and music\n\n"
            "Missing now: " + missing + "\n\n"
            "Copy them yourself (Open Folder shows the folder) and choose Try Again,\n"
            "or choose Copy From... and pick the folder the original game is in.";
        std::vector<SDL_MessageBoxButtonData> buttons;
#ifdef _WIN32
        buttons.push_back({0, 1, "Copy From..."});
#endif
        buttons.push_back({0, 2, "Open Folder"});                             // SDL gives each button a fixed width
        buttons.push_back({SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 3, "Try Again"});
        buttons.push_back({SDL_MESSAGEBOX_BUTTON_ESCAPEKEY_DEFAULT, 0, "Quit"});
        SDL_MessageBoxData box{SDL_MESSAGEBOX_INFORMATION | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT, nullptr,
                               "DeskEngine - game files needed", msg.c_str(), int(buttons.size()), buttons.data(), nullptr};
        int choice = 0;
        if (SDL_ShowMessageBox(&box, &choice) != 0) {                           // no window system: say it on the console
            std::fprintf(stderr, "%s\n", msg.c_str());
            return {};
        }
        if (choice == 0) return {};
        if (choice == 2) SDL_OpenURL(("file:///" + dest).c_str());
#ifdef _WIN32
        if (choice == 1) {
            const std::string from = pickFolder("Choose the folder with your copy of the original game (DESKTOP.DAW and DESKADV.EXE)");
            if (from.empty()) continue;
            std::string report;
            const int n = copyGameFiles(from, report);
            const GameFiles now = gameFilesIn(dest);
            std::string done = std::to_string(n) + " file" + (n == 1 ? "" : "s") + " copied into\n" + dest + "\n\n" + report;
            if (!now.daw || !now.exe) done += "\nDESKTOP.DAW and DESKADV.EXE weren't both found there or in the folders below it.";
            else done += "\nFound " + std::to_string(now.waves) + " sound effects and " + std::to_string(now.songs) + " tunes.";
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_INFORMATION, "DeskEngine", done.c_str(), nullptr);
        }
#endif
    }
}

void fail(const std::string& msg) {
    std::fprintf(stderr, "%s\n", msg.c_str());
    SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "DeskEngine", msg.c_str(), nullptr);
}

struct Role { const char* name; SDL_Color colour; };

Role roleOf(int type) {
    switch (type) {
        case 1:  return {"Plain screen", {90, 90, 90, 255}};
        case 2:  return {"Blockade (north)", {215, 60, 50, 255}};
        case 3:  return {"Blockade (south)", {215, 60, 50, 255}};
        case 4:  return {"Blockade (east)", {215, 60, 50, 255}};
        case 5:  return {"Blockade (west)", {215, 60, 50, 255}};
        case 6:  return {"Travel start", {70, 130, 230, 255}};
        case 7:  return {"Travel end", {110, 170, 250, 255}};
        case 10: return {"Goal", {255, 255, 255, 255}};
        case 11: return {"Town (start)", {240, 210, 90, 255}};
        case 15: return {"Obstacle", {240, 140, 30, 255}};
        case 16: return {"Trade", {80, 200, 90, 255}};
        case 17: return {"Find an item", {60, 210, 220, 255}};
        default: return {"Unknown", {90, 90, 90, 255}};
    }
}

struct App {
    da::GameData data;
    da::Palette pal{};
    SDL_Window* win = nullptr;
    SDL_Renderer* ren = nullptr;
    SDL_Texture* atlas = nullptr;      // all tiles, 32 per row
    SDL_Texture* mapTex = nullptr;     // the world map, redrawn when the world changes
    int atlasCols = 32;

    View view = View::World;
    int zone = 0;                      // zone browser position
    int cellX = 0, cellY = 0;          // open screen in Screen view
    int hoverX = -1, hoverY = -1;      // map cell under the mouse
    bool showLayer[3] = {true, true, true};
    bool showHotspots = false;

    da::WorldSize size = da::WorldSize::Medium;
    da::GenSession session;
    da::World world;
    bool mapDirty = true;

    std::unique_ptr<da::Play> play;
    da::AudioPlayer audio;
    da::IniFile ini;                   // DESKADV.INI in the settings folder, as the original keeps it
    std::string iniPath, folder;
    bool soundOn = true, musicOn = true;
    int gamesWon = 0, difficulty = 50;
    bool wonNoted = false;
    bool testKeys = false;             // --test-keys or Developer Tools: F7 win, F8 lose, F11 the Map
    std::string playMsg;
    int playMsgTile = -1;
    int selected = -1;                 // inventory slot picked up with the mouse, to use on a cell
    int invScroll = 0;
    int mouseX = -1, mouseY = -1;
    // The inventory list (2x panel coordinates): 7 rows like the original's, and a
    // Windows 3.1 scroll bar at its right with arrow buttons and a square thumb.
    static constexpr int kInvRows = 7, kInvTop = 128, kInvRow = 34;
    static constexpr int kInvBarW = 28, kInvBarX = kWinW - 10 - kInvBarW;
    int barDrag = -1;                                                           // thumb being dragged: grab offset
    uint32_t barRepeat = 0; int barRepeatDir = 0;                               // an arrow held down

    // ---------------------------------------------------------------- drawing
    bool buildAtlas() {
        int n = int(data.tiles.size());
        int rows = (n + atlasCols - 1) / atlasCols;
        atlas = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC,
                                  atlasCols * da::kTileSize, rows * da::kTileSize);
        if (!atlas) return false;
        SDL_SetTextureBlendMode(atlas, SDL_BLENDMODE_BLEND);
        std::vector<uint32_t> px(size_t(atlasCols) * da::kTileSize * rows * da::kTileSize, 0);
        const int pitch = atlasCols * da::kTileSize;
        for (int t = 0; t < n; ++t) {
            const auto& tile = data.tiles[t];
            const bool transparent = tile.flags & da::TF_Transparent;
            int ox = (t % atlasCols) * da::kTileSize, oy = (t / atlasCols) * da::kTileSize;
            for (int y = 0; y < da::kTileSize; ++y)
                for (int x = 0; x < da::kTileSize; ++x) {
                    uint8_t c = tile.pixels[y * da::kTileSize + x];
                    uint32_t a = (transparent && c == 0) ? 0 : 255;
                    const auto& rgb = pal[c];
                    px[size_t(oy + y) * pitch + ox + x] = (a << 24) | (uint32_t(rgb.b) << 16) | (uint32_t(rgb.g) << 8) | rgb.r;
                }
        }
        SDL_UpdateTexture(atlas, nullptr, px.data(), pitch * 4);
        return true;
    }

    void drawTile(int t, int x, int y, int size = da::kTileSize) {
        if (t < 0 || t == da::kNoTile || t >= int(data.tiles.size())) return;
        SDL_Rect src{(t % atlasCols) * da::kTileSize, (t / atlasCols) * da::kTileSize, da::kTileSize, da::kTileSize};
        SDL_Rect dst{x, y, size, size};
        SDL_RenderCopy(ren, atlas, &src, &dst);
    }

    void text(const std::string& s, int x, int y, SDL_Color c = {225, 225, 225, 255}, int scale = 2, bool lower = false) {
        SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
        for (size_t i = 0; i < s.size(); ++i) {
            const uint8_t* g = da::glyph5x7(s[i], lower);
            for (int row = 0; row < 7; ++row)
                for (int col = 0; col < 5; ++col)
                    if (g[row] & (0x10 >> col)) {
                        SDL_Rect p{x + int(i) * 6 * scale + col * scale, y + row * scale, scale, scale};
                        SDL_RenderFillRect(ren, &p);
                    }
        }
    }
    static int textWidth(const std::string& s, int scale = 2) { return int(s.size()) * 6 * scale; }

    // Draws a zone; in a world the zone's tiles include the items placed in it.
    void drawZone(int z, int ox, int oy, int px, bool inWorld) {
        const auto& zn = data.zones[z];
        for (int layer = 0; layer < 3; ++layer) {
            if (!showLayer[layer]) continue;
            for (int y = 0; y < zn.height; ++y)
                for (int x = 0; x < zn.width; ++x) {
                    int t = inWorld ? world.tileAt(data, z, x, y, layer) : zn.tileAt(x, y, layer);
                    drawTile(t, ox + x * px, oy + y * px, px);
                }
        }
    }

    void drawHotspots(const std::vector<da::Hotspot>& hs, int px) {
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_BLEND);
        static const SDL_Color colours[14] = {
            {255,220,0,140},{0,200,255,140},{255,80,80,140},{160,80,255,140},{160,80,255,140},
            {255,255,255,140},{255,160,0,140},{0,255,120,140},{255,160,0,140},{80,160,255,140},
            {80,160,255,140},{255,0,200,140},{255,40,40,160},{0,255,255,160},
        };
        for (auto& h : hs) {
            SDL_Color c = h.type < 14 ? colours[h.type] : SDL_Color{200,200,200,140};
            SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, h.enabled ? c.a : 60);
            SDL_Rect r{h.x * px + 3, h.y * px + 3, px - 6, px - 6};
            SDL_RenderFillRect(ren, &r);
            text(std::to_string(h.type), r.x + 3, r.y + 3, {0, 0, 0, 255}, 2);
        }
        SDL_SetRenderDrawBlendMode(ren, SDL_BLENDMODE_NONE);
    }

    void rect(int x, int y, int w, int h, SDL_Color c, int thick = 2) {
        SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, c.a);
        SDL_Rect r[4] = {{x, y, w, thick}, {x, y + h - thick, w, thick}, {x, y, thick, h}, {x + w - thick, y, thick, h}};
        SDL_RenderFillRects(ren, r, 4);
    }

    // ------------------------------------------------------------------ world
    // A seed asked for (--seed, S) gets a fresh session, as on a clean install of the
    // original, so it always gives the same world. A new random world (N) is built
    // as the original builds one: avoiding the goals and zones in the INI's history
    // (1018:e79e / eb1e), which it then writes back (1020:0380 / 1020:0000).
    void newWorld(uint32_t seed, bool history = false) {
        session = da::GenSession{};
        if (history) {
            session.recentGoals = da::decodeIniList(ini, "Wyoming");
            session.priorZones = da::decodeIniList(ini, "Hawaii");
            session.gamesWon = gamesWon;
        }
        world = da::generateWorld(data, seed, size, session);
        if (history && world.ok) {
            da::MsRand r; r.setState(world.randState);
            const int r1 = r.next();                                            // 1020:0380's rand()
            for (auto& kv : da::encodeIniList("Hawaii", session.lastZones, int32_t(world.seed), r1)) ini.set("GameData", kv.first, kv.second);
            std::vector<int> goals = session.recentGoals;
            da::trimGoalList(goals);
            const int r2 = r.next();                                            // 1020:0000's rand()
            for (auto& kv : da::encodeIniList("Wyoming", goals, int32_t(world.seed), r2)) ini.set("GameData", kv.first, kv.second);
            saveIni();
        }
        mapDirty = true;
    }

    void saveIni() { if (!iniPath.empty()) ini.save(iniPath); }

    std::string soundName(int n) const {
        if (n == 19) return "EEP.WAV";
        if (n == 20) return "DESKADV.EXE WAVE 102";
        if (n >= 0 && n < int(data.sounds.size())) {
            const std::string& p = data.sounds[n];
            const size_t k = p.find_last_of("\\/:");
            return k == std::string::npos ? p : p.substr(k + 1);
        }
        return n == 18 ? "EERIE (no file: silent)" : "?";
    }

    void loadSettings() {
        iniPath = joinPath(subFolder("settings"), "DESKADV.INI");
        // Once: bring over the settings file v0.6 kept in %APPDATA%\SmallerHammer\DeskEngine.
        if (!fileExists(iniPath))
            if (const char* appdata = std::getenv("APPDATA")) {
                const std::string old = std::string(appdata) + "\\SmallerHammer\\DeskEngine\\DESKADV.INI";
                std::error_code ec;
                if (fileExists(old)) std::filesystem::copy_file(std::filesystem::u8path(old), std::filesystem::u8path(iniPath), ec);
            }
        ini.load(iniPath);
        soundOn = ini.getInt("OPTIONS", "PlaySound", 1) != 0;                   // 1010:47be ...
        musicOn = ini.getInt("OPTIONS", "PlayMusic", 1) != 0;
        difficulty = std::clamp(ini.getInt("OPTIONS", "Difficulty", 50), 0, 100);
        gameSpeed = std::clamp(ini.getInt("OPTIONS", "GameSpeed", 140), 0x5f, 0xb9);   // 1010:484e, kept 95-185 ms
        size = da::WorldSize(std::clamp(ini.getInt("OPTIONS", "WorldSize", 2), 1, 3));   // 1010:488d
        winScale = std::clamp(ini.getInt("DeskEngine", "Scale", 2), 1, 4);
        fullscreen = ini.getInt("DeskEngine", "Fullscreen", 0) != 0;
        smooth = ini.getInt("DeskEngine", "Smooth", 1) != 0;
        stretch = ini.getInt("DeskEngine", "Stretch", 0) != 0;
        volume = std::clamp(ini.getInt("DeskEngine", "SoundVolume", 100), 0, 100);
        continueOn = ini.getInt("DeskEngine", "Continue", 1) != 0;
        miniMap = ini.getInt("DeskEngine", "MiniMap", 1) != 0;
        panelDetails = ini.getInt("DeskEngine", "PanelDetails", 1) != 0;
        fixTypos = ini.getInt("DeskEngine", "CorrectTypos", 1) != 0;
        winX = ini.getInt("DeskEngine", "WindowX", INT32_MIN);
        winY = ini.getInt("DeskEngine", "WindowY", INT32_MIN);
        gamesWon = std::clamp(ini.getInt("OPTIONS", "Count", 0), 0, 11);
    }

    void applySettings() {
        if (!play) return;
        play->soundOn = soundOn; play->musicOn = musicOn;
    }

    // Plays what the game asked for since the last frame (1010:e43c).
    void playSounds() {
        if (!play) return;
        for (int n : play->liveSounds) audio.play(n, soundOn, musicOn);
        play->liveSounds.clear();
        if (play->won() == 1 && !wonNoted) {                                     // 1018:2137: the count goes to the INI at once
            wonNoted = true;
            gamesWon = play->gamesWon;
            ini.setInt("OPTIONS", "Count", gamesWon);
            saveIni();
        }
    }

    std::string savePath() const { return joinPath(subFolder("saves"), "SAVEGAME.WLD"); }
    std::string quickPath() const { return joinPath(subFolder("saves"), "QUICKSAVE.WLD"); }
    std::string autoPath() const { return joinPath(subFolder("saves"), "AUTOSAVE.WLD"); }

    // On the way out: the world for Continue, and the window's place.
    void onExit() {
        if (!iniPath.empty() && play && !title) {            // not before the game has begun
            if (da::SaveGame::canSave(*play)) {
                const std::vector<uint8_t> b = da::SaveGame::save(*play, int64_t(std::time(nullptr)));
                if (FILE* f = std::fopen(autoPath().c_str(), "wb")) { std::fwrite(b.data(), 1, b.size(), f); std::fclose(f); }
            } else if (play->won() != 0 || play->loseScreen()) {
                std::error_code ec;                                             // a finished game isn't continued
                std::filesystem::remove(std::filesystem::u8path(autoPath()), ec);
            }
        }
        if (!iniPath.empty() && win && !fullscreen) {
            int x, y;
            SDL_GetWindowPosition(win, &x, &y);
            ini.setInt("DeskEngine", "WindowX", x); ini.setInt("DeskEngine", "WindowY", y); saveIni();
        }
    }

    void saveGame(const std::string& path) {                                    // File > Save World (1010:c3aa)
        if (!play || !da::SaveGame::canSave(*play)) { playMsg = "CAN'T SAVE NOW"; playMsgTile = -1; return; }
        const std::vector<uint8_t> b = da::SaveGame::save(*play, int64_t(std::time(nullptr)));
        FILE* f = std::fopen(path.c_str(), "wb");
        const bool ok = f && std::fwrite(b.data(), 1, b.size(), f) == b.size();
        if (f) std::fclose(f);
        playMsg = ok ? "WORLD SAVED" : "COULD NOT SAVE"; playMsgTile = -1;
    }

    bool openGame(const std::string& path) {                                    // File > Open (1010:cb72)
        FILE* f = std::fopen(path.c_str(), "rb");
        if (!f) { playMsg = "NO SAVED WORLD"; playMsgTile = -1; return false; }
        std::vector<uint8_t> b;
        uint8_t chunk[4096]; size_t n;
        while ((n = std::fread(chunk, 1, sizeof chunk, f)) > 0) b.insert(b.end(), chunk, chunk + n);
        std::fclose(f);
        std::string err;
        auto p = da::SaveGame::load(data, b, int64_t(std::time(nullptr)), err);
        if (!p) {
            if (view != View::Play) fail(err);
            playMsg = "NOT A SAVED WORLD"; playMsgTile = -1;
            return false;
        }
        play = std::move(p);
        world = play->world();
        mapDirty = true;
        play->gamesWon = gamesWon;
        title = false;
        fxSerial = play->transitionSerial();
        play->tickMs = uint32_t(gameSpeed);
        hasPristine = false;                                                    // an opened world can't be replayed
        applySettings();
        selected = -1; invScroll = 0; wonNoted = false;
        playMsg = "WORLD OPENED"; playMsgTile = -1;
        view = View::Play;
        return true;
    }

    const da::WorldCell& cell(int x, int y) const { return world.cells[y * 10 + x]; }

    void buildMapTexture() {
        if (!mapTex) {
            mapTex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, 10 * kMapCell, 10 * kMapCell);
            if (!mapTex) return;
        }
        SDL_SetRenderTarget(ren, mapTex);
        SDL_SetRenderDrawColor(ren, 10, 12, 20, 255);
        SDL_RenderClear(ren);
        bool layers[3] = {showLayer[0], showLayer[1], showLayer[2]};
        showLayer[0] = showLayer[1] = showLayer[2] = true;
        for (int y = 0; y < 10; ++y)
            for (int x = 0; x < 10; ++x) {
                const auto& c = cell(x, y);
                if (c.zone < 0) continue;
                const auto& zn = data.zones[c.zone];
                drawZone(c.zone, x * kMapCell, y * kMapCell, kMapCell / std::max<int>(1, zn.width), true);
            }
        for (int i = 0; i < 3; ++i) showLayer[i] = layers[i];
        SDL_SetRenderTarget(ren, nullptr);
        mapDirty = false;
    }

    void drawWorldMap() {
        if (mapDirty) buildMapTexture();
        SDL_Rect dst{kMapX, kMapY, 10 * kMapCell, 10 * kMapCell};
        if (mapTex) SDL_RenderCopy(ren, mapTex, nullptr, &dst);
        for (int y = 0; y < 10; ++y)
            for (int x = 0; x < 10; ++x) {
                const auto& c = cell(x, y);
                int px = kMapX + x * kMapCell, py = kMapY + y * kMapCell;
                if (c.zone < 0) continue;
                if (c.type != 1) rect(px, py, kMapCell, kMapCell, roleOf(c.type).colour, 2);
                if (c.step >= 0) {
                    std::string n = std::to_string(c.step + 1);
                    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
                    SDL_Rect bg{px + 3, py + 3, textWidth(n) + 3, 17};
                    SDL_RenderFillRect(ren, &bg);
                    text(n, px + 5, py + 5, roleOf(c.type).colour);
                }
            }
        // The hero starts in the town.
        rect(kMapX + world.startX * kMapCell - 2, kMapY + world.startY * kMapCell - 2, kMapCell + 4, kMapCell + 4, {240, 210, 90, 255}, 1);
        if (hoverX >= 0 && cell(hoverX, hoverY).zone >= 0)
            rect(kMapX + hoverX * kMapCell, kMapY + hoverY * kMapCell, kMapCell, kMapCell, {255, 255, 255, 255}, 3);
    }

    std::string tileName(int t) const {
        if (t < 0 || t >= int(data.tiles.size())) return "";
        std::string n = data.tiles[t].name;
        return n.empty() ? "#" + std::to_string(t) : n;
    }

    // Item line: label, icon and name.
    int itemLine(const char* label, int t, int x, int y, SDL_Color c) {
        text(label, x, y + 9, c);
        if (t < 0) { text("-", x + 84, y + 9, {120, 120, 120, 255}); return y + 34; }
        drawTile(t, x + 80, y, 32);
        std::string n = tileName(t);
        if (n.size() > 14) n = n.substr(0, 14);
        text(n, x + 118, y + 9);
        return y + 36;
    }

    int cellDetails(int cx, int cy, int x, int y) {
        const auto& c = cell(cx, cy);
        Role r = roleOf(c.type);
        text(r.name, x, y, r.colour); y += 22;
        std::string where = "MAP " + std::to_string(cx) + "," + std::to_string(cy) + "  ZONE " + std::to_string(c.zone);
        text(where, x, y, {150, 150, 160, 255}); y += 22;
        if (c.step >= 0) { text("PUZZLE STEP " + std::to_string(c.step + 1) + " OF " + std::to_string(int(world.chain.size()) - 1), x, y); y += 24; }
        if (c.needsItem >= 0 || c.type == 10 || c.type == 15 || c.type == 16 || (c.type >= 2 && c.type <= 7))
            y = itemLine("NEEDS", c.needsItem, x, y, {240, 140, 30, 255});
        if (c.givesItem >= 0 || c.type == 15 || c.type == 16 || c.type == 17)
            y = itemLine("GIVES", c.givesItem, x, y, {80, 200, 90, 255});
        if (c.npc >= 0) y = itemLine("WHO", c.npc, x, y, {100, 170, 255, 255});
        return y;
    }

    // Sound and music, top right of the panel: grey when on, crossed out in red when off.
    void soundIcons() {
        const SDL_Color on{150, 150, 160, 255}, off{90, 90, 100, 255}, red{230, 50, 50, 255};
        const int y = 10, sx = kWinW - 66, mx = kWinW - 32;
        auto fill = [&](int x, int yy, int w, int h) { SDL_Rect r{x, yy, w, h}; SDL_RenderFillRect(ren, &r); };
        // speaker: a box and a cone widening to the right
        SDL_Color c = soundOn ? on : off;
        SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, 255);
        fill(sx, y + 8, 6, 8);
        for (int i = 0; i < 9; ++i) fill(sx + 6 + i, y + 8 - i * 8 / 9, 1, 8 + 2 * (i * 8 / 9));
        // note: a head and a stem with a flag
        c = musicOn ? on : off;
        SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, 255);
        for (int dy = -3; dy <= 3; ++dy) for (int dx = -4; dx <= 4; ++dx)
            if (dx * dx * 9 + dy * dy * 16 <= 144) SDL_RenderDrawPoint(ren, mx + 5 + dx, y + 19 + dy);
        fill(mx + 8, y + 1, 2, 18);
        fill(mx + 10, y + 1, 5, 2); fill(mx + 13, y + 3, 2, 4);
        auto cross = [&](int x0) {
            SDL_SetRenderDrawColor(ren, red.r, red.g, red.b, 255);
            for (int i = 0; i < 22; ++i) { fill(x0 + i, y + i, 3, 3); fill(x0 + 21 - i, y + i, 3, 3); }
        };
        if (!soundOn) cross(sx - 3);
        if (!musicOn) cross(mx - 3);
    }

    void worldPanel() {
        int x = kViewW + 14, y = 14;
        const char* sz = size == da::WorldSize::Small ? "SMALL" : size == da::WorldSize::Large ? "LARGE" : "MEDIUM";
        text("WORLD " + std::to_string(world.seed), x, y, {240, 210, 90, 255}); y += 20;
        text(std::string(sz) + "  " + std::to_string(int(world.chain.size()) - 1) + " PUZZLES", x, y, {150, 150, 160, 255}); y += 26;
        if (!world.ok) { text("NO WORLD - PRESS N", x, y, {255, 90, 90, 255}); return; }
        y = itemLine("GOAL", world.goalItem, x, y, {255, 255, 255, 255});
        y += 6;
        SDL_SetRenderDrawColor(ren, 60, 60, 70, 255);
        SDL_Rect line{x, y, kPanelW - 28, 1}; SDL_RenderFillRect(ren, &line); y += 10;
        if (hoverX >= 0 && cell(hoverX, hoverY).zone >= 0) {
            cellDetails(hoverX, hoverY, x, y);
        } else {
            // The puzzle chain in solving order: what each step needs and gives.
            text("PUZZLE CHAIN", x, y, {150, 150, 160, 255}); y += 22;
            int n = int(world.chain.size()) - 1;
            int rowH = std::min(30, (kWinH - y - 40) / std::max(1, n));
            for (int s = 0; s < n; ++s) {
                for (int i = 0; i < 100; ++i) {
                    const auto& c = world.cells[i];
                    if (c.step != s || c.zone < 0) continue;
                    text(std::to_string(s + 1), x, y + 4, roleOf(c.type).colour);
                    int icon = std::min(26, rowH - 2);
                    drawTile(c.needsItem, x + 34, y, icon);
                    text(">", x + 34 + icon + 6, y + 4, {150, 150, 160, 255});
                    drawTile(c.givesItem, x + 34 + icon + 24, y, icon);
                    text(roleOf(c.type).name, x + 34 + 2 * icon + 34, y + 4, roleOf(c.type).colour);
                    break;
                }
                y += rowH;
            }
        }
        text("CLICK OPEN A SCREEN", x, kWinH - 56, {120, 120, 130, 255});
        text("ENTER PLAY   N NEW", x, kWinH - 38, {120, 120, 130, 255});
        text("S SIZE   TAB ZONES", x, kWinH - 20, {120, 120, 130, 255});
    }

    // ---------------------------------------------------------------- screens
    void openScreen(int x, int y) {
        if (x < 0 || y < 0 || x > 9 || y > 9 || cell(x, y).zone < 0) return;
        cellX = x; cellY = y; view = View::Screen;
    }

    void moveScreen(int dx, int dy) {
        int x = cellX + dx, y = cellY + dy;
        if (x >= 0 && y >= 0 && x <= 9 && y <= 9 && cell(x, y).zone >= 0) { cellX = x; cellY = y; }
    }

    void screenView() {
        const auto& c = cell(cellX, cellY);
        const auto& zn = data.zones[c.zone];
        int px = kViewW / std::max<int>(1, zn.width);
        drawZone(c.zone, 0, 0, px, true);
        if (showHotspots) drawHotspots(world.hotspots[c.zone], px);
        int x = kViewW + 14, y = 14;
        text("WORLD " + std::to_string(world.seed), x, y, {240, 210, 90, 255}); y += 26;
        y = cellDetails(cellX, cellY, x, y) + 10;
        // A small map with this screen highlighted.
        int m = 11, mx = x, my = std::max(y, kWinH - 10 * m - 64);
        for (int yy = 0; yy < 10; ++yy)
            for (int xx = 0; xx < 10; ++xx) {
                const auto& cc = cell(xx, yy);
                if (cc.zone < 0) continue;
                SDL_Color col = roleOf(cc.type).colour;
                if (cc.type == 1) col = {60, 60, 66, 255};
                SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, 255);
                SDL_Rect r{mx + xx * m, my + yy * m, m - 1, m - 1};
                SDL_RenderFillRect(ren, &r);
            }
        rect(mx + cellX * m - 2, my + cellY * m - 2, m + 3, m + 3, {255, 255, 255, 255}, 2);
        text("ARROWS MOVE  H HOTSPOTS", x, kWinH - 38, {120, 120, 130, 255});
        text("ESC BACK TO THE MAP", x, kWinH - 20, {120, 120, 130, 255});
    }

    void zonesView() {
        const auto& z = data.zones[zone];
        int px = kViewW / std::max<int>(1, z.width);
        drawZone(zone, 0, 0, px, false);
        if (showHotspots) drawHotspots(z.hotspots, px);
        int x = kViewW + 14, y = 14;
        text("ZONE " + std::to_string(zone) + " OF " + std::to_string(int(data.zones.size()) - 1), x, y, {240, 210, 90, 255}); y += 22;
        text(roleOf(int(z.type)).name, x, y, roleOf(int(z.type)).colour); y += 30;
        auto row = [&](const char* label, const std::vector<uint16_t>& items, SDL_Color c) {
            text(label, x, y, c); y += 20;
            int xx = x;
            for (auto t : items) {
                if (xx + 32 > kWinW - 4) { xx = x; y += 34; }
                drawTile(t, xx, y);
                xx += 34;
            }
            y += 44;
        };
        row("ACCEPTS", z.accepts, {240, 140, 30, 255});
        row("PROVIDES", z.provides, {80, 200, 90, 255});
        row("CHARACTERS", z.npcs, {100, 170, 255, 255});
        text("ARROWS BROWSE", x, kWinH - 56, {120, 120, 130, 255});
        text("H HOTSPOTS 1/2/3 LAYERS", x, kWinH - 38, {120, 120, 130, 255});
        text("TAB BACK TO THE MAP", x, kWinH - 20, {120, 120, 130, 255});
    }

    // ------------------------------------------------------------------- play
    void startPlay() {
        if (!world.ok) return;
        play = std::make_unique<da::Play>(data, world);
        title = false;
        fxSerial = play->transitionSerial();
        beginFx(Fx::NewGame);                                                   // 1020:0ed0: close the old picture, open the new
        pristine = world;                                                       // Replay Story starts again from here
        hasPristine = true;
        play->gamesWon = gamesWon;
        play->difficulty = difficulty;
        play->tickMs = uint32_t(gameSpeed);
        play->startTime = int64_t(std::time(nullptr));                          // doc +0x58
        applySettings();
        play->start();
        selected = -1; invScroll = 0; wonNoted = false;
        playMsg = panelDetails ? "PRESS ARROWS TO WALK" : ""; playMsgTile = -1;
        view = View::Play;
    }

    // Turns what just happened into the panel's message line.
    void noteEvent() {
        using E = da::PlayEvent;
        const E ev = play->event();
        if (!panelDetails) {                                                    // no running commentary: just clear DeskEngine's own notes
            if (ev != E::Idle && ev != E::None) { playMsg.clear(); playMsgTile = -1; }
            if (ev == E::ItemTaken) {
                const auto& inv = play->inventory();
                for (int i = int(inv.size()) - 1; i >= 0; --i) if (inv[size_t(i)] == play->eventArg()) { showSlot(i); break; }
            }
            if (selected >= int(play->inventory().size())) selected = -1;
            return;
        }
        switch (ev) {
            case E::Walked: playMsg.clear(); playMsgTile = -1; break;
            case E::Idle: case E::None: case E::Talked: case E::UsedItem: case E::Attack: break;
            case E::Hurt: playMsg = "OUCH"; playMsgTile = play->eventArg(); break;
            case E::Armed: playMsg = "WEAPON READY"; playMsgTile = play->weaponTile(); break;
            case E::ItemShown: playMsg = "FOUND - SPACE TO TAKE"; playMsgTile = play->eventArg(); break;
            case E::ItemTaken: {
                playMsg = "TAKEN"; playMsgTile = play->eventArg();
                const auto& inv = play->inventory();
                for (int i = int(inv.size()) - 1; i >= 0; --i) if (inv[size_t(i)] == playMsgTile) { showSlot(i); break; }
                break;
            }
            case E::Character: case E::Pushed:
                playMsg = da::eventName(ev); playMsgTile = play->eventArg(); break;
            case E::Teleporter:
                playMsg = play->teleportMap() ? "TELEPORTER - PICK A PAD" : "TELEPORTER - NEEDS MAP"; playMsgTile = -1; break;
            case E::MapHint: break;
            case E::Edge: case E::DoorIn: case E::DoorOut: case E::Travel: case E::Teleported:
                playMsg = std::string(da::eventName(ev)) + " - ZONE " + std::to_string(play->zone()); playMsgTile = -1; break;
            default:
                playMsg = da::eventName(ev); playMsgTile = -1; break;
        }
        if (selected >= int(play->inventory().size())) selected = -1;
    }

    // Cell of the zone under a point of the play view, or false.
    bool viewCell(int px, int py, int& cx, int& cy) const {
        if (!play || px < 0 || py < 0 || px >= kViewW || py >= kViewH) return false;
        cx = play->camX() / da::kTileSize + px / kPlayPx;
        cy = play->camY() / da::kTileSize + py / kPlayPx;
        return true;
    }

    // ---------------------------------------------------------- the inventory's scroll bar
    struct Bar { SDL_Rect up, down, track, thumb; int maxScroll; };
    Bar invBar() const {
        const int n = play ? int(play->inventory().size()) : 0, top = kInvTop - 2, h = kInvRows * kInvRow + 2;
        Bar b;
        b.maxScroll = std::max(0, n - kInvRows);
        b.up = {kInvBarX, top, kInvBarW, kInvBarW};
        b.down = {kInvBarX, top + h - kInvBarW, kInvBarW, kInvBarW};
        b.track = {kInvBarX, top + kInvBarW, kInvBarW, h - 2 * kInvBarW};
        const int span = b.track.h - kInvBarW;
        b.thumb = {kInvBarX, b.track.y + (b.maxScroll ? span * invScroll / b.maxScroll : 0), kInvBarW, kInvBarW};
        return b;
    }
    void bevel2(const SDL_Rect& r, bool pressed = false) {                    // Windows 3.1 button face, at 2x
        SDL_SetRenderDrawColor(ren, 192, 192, 192, 255); SDL_RenderFillRect(ren, &r);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderDrawRect(ren, &r);
        const SDL_Color hi = pressed ? SDL_Color{128, 128, 128, 255} : SDL_Color{255, 255, 255, 255};
        const SDL_Color lo = pressed ? SDL_Color{192, 192, 192, 255} : SDL_Color{128, 128, 128, 255};
        SDL_Rect a{r.x + 2, r.y + 2, r.w - 4, 2}, b{r.x + 2, r.y + 2, 2, r.h - 4};
        SDL_SetRenderDrawColor(ren, hi.r, hi.g, hi.b, 255); SDL_RenderFillRect(ren, &a); SDL_RenderFillRect(ren, &b);
        SDL_Rect c{r.x + 2, r.y + r.h - 4, r.w - 4, 2}, d{r.x + r.w - 4, r.y + 2, 2, r.h - 4};
        SDL_SetRenderDrawColor(ren, lo.r, lo.g, lo.b, 255); SDL_RenderFillRect(ren, &c); SDL_RenderFillRect(ren, &d);
    }
    void arrow2(const SDL_Rect& r, bool up, bool on) {
        const int cx = r.x + r.w / 2, cy = r.y + r.h / 2 + (up ? -3 : 3);
        SDL_SetRenderDrawColor(ren, on ? 0 : 128, on ? 0 : 128, on ? 0 : 128, 255);
        for (int i = 0; i < 6; ++i) {                                           // a solid triangle, 2x pixels
            SDL_Rect row{cx - i * 2 - 1, up ? cy - 6 + i * 2 : cy + 6 - i * 2 - 2, i * 4 + 2, 2};
            SDL_RenderFillRect(ren, &row);
        }
    }
    void drawInvBar(int) {
        const Bar b = invBar();
        SDL_SetRenderDrawColor(ren, 224, 224, 224, 255); SDL_RenderFillRect(ren, &b.track);   // the track
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_Rect whole{kInvBarX, b.up.y, kInvBarW, b.down.y + b.down.h - b.up.y};
        SDL_RenderDrawRect(ren, &whole);
        bevel2(b.up, barRepeatDir < 0); bevel2(b.down, barRepeatDir > 0);
        arrow2(b.up, true, invScroll > 0); arrow2(b.down, false, invScroll < b.maxScroll);
        if (b.maxScroll > 0) bevel2(b.thumb);                                   // no thumb when everything fits
    }
    void scrollInv(int d) {
        const Bar b = invBar();
        invScroll = std::clamp(invScroll + d, 0, b.maxScroll);
    }
    // A left click in the panel: true if the scroll bar took it.
    bool invBarDown(int px, int py) {
        const Bar b = invBar();
        SDL_Point p{px, py};
        if (SDL_PointInRect(&p, &b.up)) { scrollInv(-1); barRepeatDir = -1; barRepeat = SDL_GetTicks() + 400; return true; }
        if (SDL_PointInRect(&p, &b.down)) { scrollInv(1); barRepeatDir = 1; barRepeat = SDL_GetTicks() + 400; return true; }
        if (!SDL_PointInRect(&p, &b.track)) return false;
        if (b.maxScroll == 0) return true;
        if (SDL_PointInRect(&p, &b.thumb)) barDrag = py - b.thumb.y;            // grab the thumb
        else scrollInv(py < b.thumb.y ? -kInvRows : kInvRows);                  // a page at a time
        return true;
    }
    void invBarMove(int py) {
        if (barDrag < 0) return;
        const Bar b = invBar();
        const int span = b.track.h - kInvBarW;
        if (span <= 0 || b.maxScroll == 0) return;
        const int pos = std::clamp(py - barDrag - b.track.y, 0, span);
        invScroll = (pos * b.maxScroll + span / 2) / span;
    }
    void invBarUp() { barDrag = -1; barRepeatDir = 0; }
    void invBarTick() {                                                         // an arrow held: repeat every 80 ms
        if (barRepeatDir == 0 || SDL_GetTicks() < barRepeat) return;
        scrollInv(barRepeatDir); barRepeat = SDL_GetTicks() + 80;
    }
    // Brings a slot into view (an item just taken).
    void showSlot(int slot) {
        if (slot < invScroll) invScroll = slot;
        else if (slot >= invScroll + kInvRows) invScroll = slot - kInvRows + 1;
    }

    int inventorySlotAt(int px, int py) const {
        if (!play || px < kViewW + 10 || px >= kInvBarX - 4 || py < kInvTop || py >= kInvTop + kInvRows * kInvRow) return -1;
        int slot = invScroll + (py - kInvTop) / kInvRow;
        return slot < int(play->inventory().size()) ? slot : -1;
    }

    // A frame recorded while a script ran: the back buffer as the original drew it.
    void drawShowFrame(const da::ShowFrame& f) {
        const auto& zn = data.zones[f.zone];
        const int cx = f.camX / da::kTileSize, cy = f.camY / da::kTileSize;
        auto cellIdx = [](int x, int y) { return y * 18 + x; };
        for (int layer = 0; layer < 3; ++layer) {
            for (int y = 0; y < kPlayTiles; ++y)
                for (int x = 0; x < kPlayTiles; ++x) {
                    int tx = cx + x, ty = cy + y;
                    if (tx >= zn.width || ty >= zn.height || tx >= 18 || ty >= 18) continue;
                    if (layer == 2 && f.hero[cellIdx(tx, ty)] >= 0) drawTile(f.hero[cellIdx(tx, ty)], x * kPlayPx, y * kPlayPx, kPlayPx);
                    if (showLayer[layer]) drawTile(f.layers[cellIdx(tx, ty) * 3 + layer], x * kPlayPx, y * kPlayPx, kPlayPx);
                }
        }
        for (int y = 0; y < kPlayTiles; ++y)
            for (int x = 0; x < kPlayTiles; ++x) {
                int tx = cx + x, ty = cy + y;
                if (tx < 18 && ty < 18 && f.overlay[cellIdx(tx, ty)] >= 0) drawTile(f.overlay[cellIdx(tx, ty)], x * kPlayPx, y * kPlayPx, kPlayPx);
            }
    }

    // A speech balloon by the speaker (sx, sy: the speaker's cell centre on screen).
    // The four typos in the Windows DESKTOP.DAW that the Macintosh version fixed
    // (listed on The Cutting Room Floor). Options > Correct Typos mends them as the
    // balloon is drawn; the data file and the game's logic are untouched.
    std::string corrected(const std::string& t) const {
        if (!fixTypos) return t;
        static const std::pair<const char*, const char*> kFixes[] = {
            {"undergroud chamber", "underground chamber"}, {"particluarly", "particularly"},
            {"bothhave", "both have"}, {"gurantee", "guarantee"}};
        std::string r = t;
        for (const auto& [from, to] : kFixes)
            for (size_t i = r.find(from); i != std::string::npos; i = r.find(from, i + std::strlen(to))) r.replace(i, std::strlen(from), to);
        return r;
    }

    void drawSpeech(const std::string& raw, int sx, int sy) {
        const std::string msg = corrected(raw);
        const int maxChars = 38;
        std::vector<std::string> lines;
        std::string line, word;
        auto flushWord = [&]() {
            if (word.empty()) return;
            if (!line.empty() && int(line.size() + 1 + word.size()) > maxChars) { lines.push_back(line); line.clear(); }
            while (int(word.size()) > maxChars) { lines.push_back(word.substr(0, maxChars)); word.erase(0, maxChars); }
            line += (line.empty() ? "" : " ") + word; word.clear();
        };
        for (char ch : msg) {
            if (ch == '\r') continue;
            if (ch == '\n') { flushWord(); lines.push_back(line); line.clear(); continue; }
            if (ch == ' ') flushWord(); else word += ch;
        }
        flushWord();
        if (!line.empty()) lines.push_back(line);
        if (lines.empty()) lines.push_back("");
        int wChars = 0;
        for (auto& l : lines) wChars = std::max(wChars, int(l.size()));
        const int w = std::max(wChars, 10) * 12 + 28, h = int(lines.size()) * 18 + 40;
        int bx = std::clamp(sx - w / 2, 8, kViewW - w - 8);
        int by = sy - kPlayPx / 2 - 14 - h;
        bool below = by < 8;
        if (below) by = std::min(sy + kPlayPx / 2 + 14, kViewH - h - 8);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_Rect border{bx - 2, by - 2, w + 4, h + 4};
        SDL_RenderFillRect(ren, &border);
        SDL_SetRenderDrawColor(ren, 250, 248, 238, 255);
        SDL_Rect box{bx, by, w, h};
        SDL_RenderFillRect(ren, &box);
        // the balloon's tail, pointing at the speaker
        const int tx = std::clamp(sx, bx + 12, bx + w - 12);
        for (int i = 0; i < 12; ++i) {
            SDL_Rect r{tx - (12 - i) / 2, below ? by - i - 1 : by + h + i, 12 - i, 1};
            SDL_RenderFillRect(ren, &r);
        }
        for (size_t i = 0; i < lines.size(); ++i) text(lines[i], bx + 14, by + 12 + int(i) * 18, {20, 20, 24, 255}, 2, true);
        text("SPACE", bx + w - 12 - textWidth("SPACE"), by + h - 20, {150, 150, 150, 255});
    }

    // The teleporter's map over the play area: 10 x 10 screens of kTeleCell px.
    static constexpr int kTeleCell = 52, kTeleX = (kViewW - 10 * kTeleCell) / 2, kTeleY = 30;
    bool teleCellAt(int px, int py, int& mx, int& my) const {
        if (px < kTeleX || py < kTeleY) return false;
        mx = (px - kTeleX) / kTeleCell; my = (py - kTeleY) / kTeleCell;
        return mx < 10 && my < 10;
    }
    void teleportOverlay() {
        SDL_SetRenderDrawColor(ren, 10, 12, 20, 255);
        SDL_Rect bg{0, 0, kViewW, kViewH};
        SDL_RenderFillRect(ren, &bg);
        text(play->teleportMap() ? "CHOOSE WHERE TO TELEPORT" : "THE MAP", kTeleX, 10, {240, 210, 90, 255});
        int hmx = -1, hmy = -1;
        teleCellAt(mouseX, mouseY, hmx, hmy);
        for (int yy = 0; yy < 10; ++yy)
            for (int xx = 0; xx < 10; ++xx) {
                const auto& cc = cell(xx, yy);
                if (cc.zone < 0) continue;
                const bool seen = play->cellVisited(xx, yy);
                SDL_Color col = seen ? roleOf(cc.type).colour : SDL_Color{34, 34, 40, 255};
                if (seen && cc.type == 1) col = {90, 90, 98, 255};
                SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, 255);
                SDL_Rect rr{kTeleX + xx * kTeleCell + 2, kTeleY + yy * kTeleCell + 2, kTeleCell - 4, kTeleCell - 4};
                SDL_RenderFillRect(ren, &rr);
                if (play->teleportTarget(xx, yy)) {
                    rect(rr.x + 3, rr.y + 3, rr.w - 6, rr.h - 6, {120, 230, 255, 255}, 3);
                    text("PAD", rr.x + 7, rr.y + 17, {120, 230, 255, 255});
                }
                if (xx == hmx && yy == hmy) rect(rr.x - 2, rr.y - 2, rr.w + 4, rr.h + 4, {255, 255, 255, 255}, 2);
            }
        rect(kTeleX + play->mapX() * kTeleCell, kTeleY + play->mapY() * kTeleCell, kTeleCell, kTeleCell, {255, 220, 90, 255}, 3);
        text(play->teleportMap() ? "CLICK A PAD   ANY OTHER CLICK OR ESC CLOSES" : "CLICK A SCREEN FOR A HINT   M OR ESC CLOSES",
             kTeleX, kTeleY + 10 * kTeleCell + 8, {150, 150, 160, 255});
    }

    // The hero, or during a swing (state 8, drawn by 1018:09fe) the weapon's frames:
    // the hero holding it, the blade in the cell ahead and a shot flying on.
    void drawHero(int vx, int vy, const da::Zone& zn) {
        const int f = play->attackFrame();
        const int wpn = play->weapon();
        if (f < 0 || wpn < 0 || f > 2) { drawTile(play->heroTile(), vx * kPlayPx, vy * kPlayPx, kPlayPx); return; }
        const int dx = play->attackDx(), dy = play->attackDy(), anim = f % 2 + 1;
        const int hold = play->weaponFrame(wpn, 1, dx, dy, anim);
        drawTile(hold >= 0 ? hold : play->heroTile(), vx * kPlayPx, vy * kPlayPx, kPlayPx);
        const int ahead = play->weaponFrame(wpn, 2, dx, dy, anim);
        const int ax = play->heroX() + dx, ay = play->heroY() + dy;
        if (ahead >= 0 && ax >= 0 && ay >= 0 && ax < zn.width && ay < zn.height)
            drawTile(ahead, (vx + dx) * kPlayPx, (vy + dy) * kPlayPx, kPlayPx);
        const int shot = play->weaponFrame(wpn, 0, dx, dy, 0);
        if (shot < 0) return;
        for (int k = 1; k <= f + 1; ++k) {                                      // the shot stops at the first object
            const int sx = play->heroX() + dx * k, sy = play->heroY() + dy * k;
            if (sx < 0 || sy < 0 || sx >= zn.width || sy >= zn.height) return;
            if (play->tileAt(play->zone(), sx, sy, 1) != da::kNoTile) return;
        }
        drawTile(shot, (vx + dx * (f + 1)) * kPlayPx, (vy + dy * (f + 1)) * kPlayPx, kPlayPx);
    }

    // The health meter (1018:a242): a disc in the level's colour, with the damage
    // taken within that level as a slice of the next colour, going round clockwise
    // from the top. Green, yellow, red, then black.
    void healthMeter(int cx, int cy, int r) {
        static const SDL_Color base[4] = {{0, 0, 0, 255}, {0, 200, 0, 255}, {230, 210, 0, 255}, {220, 30, 30, 255}};
        static const SDL_Color slice[4] = {{0, 0, 0, 255}, {230, 210, 0, 255}, {220, 30, 30, 255}, {20, 20, 20, 255}};
        const int lv = std::clamp(play->healthLevel(), 1, 3);
        const double frac = std::clamp(play->healthDamage(), 0, 100) / 100.0;
        for (int y = -r; y <= r; ++y)
            for (int x = -r; x <= r; ++x) {
                const int d2 = x * x + y * y;
                if (d2 > r * r) continue;
                double a = std::atan2(double(x), double(-y));                   // 0 at the top, clockwise
                if (a < 0) a += 2 * 3.14159265358979;
                const bool hurt = a < frac * 2 * 3.14159265358979;
                SDL_Color c = d2 > (r - 2) * (r - 2) ? SDL_Color{20, 20, 20, 255} : hurt ? slice[lv] : base[lv];
                SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, 255);
                SDL_RenderDrawPoint(ren, cx + x, cy + y);
            }
    }

    void playView() {
        const da::ShowFrame* f = play->showing() ? play->frame() : nullptr;
        const int z = f ? f->zone : play->zone();
        const auto& zn = data.zones[z];
        const int camX = f ? f->camX : play->camX(), camY = f ? f->camY : play->camY();
        const int cx = camX / da::kTileSize, cy = camY / da::kTileSize;
        const int hx = play->heroX(), hy = play->heroY();
        if (f) {
            drawShowFrame(*f);
        } else {
            // Layers 0 and 1, the hero, then layer 2 over him (1010:4480, 1020:124a).
            for (int layer = 0; layer < 3; ++layer) {
                if (layer == 2 && !play->heroHidden() && fx != Fx::Scroll) drawHero(hx - cx, hy - cy, zn);
                if (!showLayer[layer]) continue;
                for (int y = 0; y < kPlayTiles; ++y)
                    for (int x = 0; x < kPlayTiles; ++x) {
                        int tx = cx + x, ty = cy + y;
                        if (tx >= zn.width || ty >= zn.height) continue;
                        drawTile(play->tileAt(z, tx, ty, layer), x * kPlayPx, y * kPlayPx, kPlayPx);
                    }
            }
            if (play->shownItem() >= 0 && play->blinkOn())                    // state 9: the item blinks
                drawTile(play->shownItem(), (play->shownX() - cx) * kPlayPx, (play->shownY() - cy) * kPlayPx, kPlayPx);
        }
        if (showHotspots) {
            std::vector<da::Hotspot> shifted;
            for (auto h : play->hotspots(z)) {
                int x = h.x - cx, y = h.y - cy;
                if (x < 0 || y < 0 || x >= kPlayTiles || y >= kPlayTiles) continue;
                h.x = uint16_t(x); h.y = uint16_t(y); shifted.push_back(h);
            }
            drawHotspots(shifted, kPlayPx);
        }
        if (selected >= 0 && !f) {
            // Where the item can go: the hero and the cells round him.
            rect((hx - 1 - cx) * kPlayPx, (hy - 1 - cy) * kPlayPx, kPlayPx * 3, kPlayPx * 3, {255, 220, 90, 255}, 2);
            int mcx, mcy;
            if (viewCell(mouseX, mouseY, mcx, mcy) && std::abs(mcx - hx) <= 1 && std::abs(mcy - hy) <= 1)
                rect((mcx - cx) * kPlayPx, (mcy - cy) * kPlayPx, kPlayPx, kPlayPx, {255, 255, 255, 255}, 3);
        }
        if (play->mapOpen()) teleportOverlay();
        if (play->winScreen()) {
            // The score in the IQ box, white, at (216, 232) of the original's 288-pixel view (1018:22da).
            text(std::to_string(play->score()), 216 * 2, 232 * 2, {255, 255, 255, 255}, 4);
        }
        if (const da::ShowStep* sp = play->speech()) {
            if (sp->onMap) {
                drawSpeech(sp->text, kTeleX + sp->x * kTeleCell + kTeleCell / 2, kTeleY + sp->y * kTeleCell + kTeleCell / 2);
            } else {
                int sx = sp->x, sy = sp->y;
                if (sx < 0) { sx = hx; sy = hy; }
                drawSpeech(sp->text, (sx - cx) * kPlayPx + kPlayPx / 2, (sy - cy) * kPlayPx + kPlayPx / 2);
            }
        }

        // The top lines (fixed places, so the inventory below never moves):
        // y 14 the world, 38 the screen, 58 map and hero, 82 the last note.
        int x = kViewW + 14;
        if (panelDetails) {
            text("PLAYING WORLD " + std::to_string(world.seed), x, 14, {240, 210, 90, 255});
            if (play->inRoom()) {
                text("INSIDE A ROOM", x, 38, {200, 170, 255, 255});
                text("ZONE " + std::to_string(z) + "  HERO " + std::to_string(hx) + "," + std::to_string(hy), x, 58, {150, 150, 160, 255});
            } else {
                const auto& c = cell(play->mapX(), play->mapY());
                Role r = roleOf(c.type);
                text(r.name, x, 38, r.colour);
                text("MAP " + std::to_string(play->mapX()) + "," + std::to_string(play->mapY()) + " ZONE " + std::to_string(z) +
                     " AT " + std::to_string(hx) + "," + std::to_string(hy), x, 58, {150, 150, 160, 255});
            }
        }
        if (play->won() != 0) {                                                 // the end of a game uses the lines above the note
            int y = 34;
            SDL_SetRenderDrawColor(ren, 16, 20, 34, 255);
            SDL_Rect clr{kViewW, 30, kPanelW - 80, 72};
            SDL_RenderFillRect(ren, &clr);
            text(play->won() > 0 ? "THE GAME IS WON" : "THE GAME IS LOST", x, y, {255, 210, 90, 255}); y += 22;
            if (play->winScreen() && play->endTicks() > 0x32) { text("CLICK THE PICTURE", x, y); y += 20; text("TO CARRY ON", x, y); }
            if (play->loseScreen()) {
                if (devStart) text("ESC BACK TO THE MAP", x, y);
                else { text("FILE MENU: NEW WORLD", x, y); y += 20; text("OR REPLAY STORY", x, y); }
            }
        }
        if (!playMsg.empty() && !play->winScreen() && !play->loseScreen()) {
            if (playMsgTile >= 0) {                                             // the item named, at the left
                drawTile(playMsgTile, x, 76, 32);
                std::string n = playMsg + " " + tileName(playMsgTile);
                if (n.size() > 21) n = n.substr(0, 21);
                text(n, x + 40, 85, {255, 255, 255, 255});
            } else text(playMsg.size() > 24 ? playMsg.substr(0, 24) : playMsg, x, 85, {255, 255, 255, 255});
        }
        // The inventory, as the original's list: seven rows and a scroll bar.
        // Click an item, then click the hero or a cell next to him.
        const auto& inv = play->inventory();
        const int maxScroll = std::max(0, int(inv.size()) - kInvRows);
        invScroll = std::clamp(invScroll, 0, maxScroll);
        text("INVENTORY", x, kInvTop - 20, {240, 210, 90, 255});
        const int listW = kInvBarX - x - 6;
        rect(x - 4, kInvTop - 2, listW + 4, kInvRows * kInvRow + 2, {60, 64, 80, 255}, 1);
        for (int i = 1; i < kInvRows; ++i) {
            SDL_SetRenderDrawColor(ren, 34, 38, 52, 255);
            SDL_RenderDrawLine(ren, x - 3, kInvTop + i * kInvRow - 1, x + listW - 2, kInvTop + i * kInvRow - 1);
        }
        if (inv.empty()) text("NOTHING YET", x + 40, kInvTop + 10, {90, 90, 100, 255});
        for (int i = 0; i < kInvRows && invScroll + i < int(inv.size()); ++i) {
            const int slot = invScroll + i, ry = kInvTop + i * kInvRow;
            if (slot == selected) {
                SDL_SetRenderDrawColor(ren, 70, 60, 30, 255);
                SDL_Rect r{x - 3, ry - 1, listW + 1, kInvRow - 1};
                SDL_RenderFillRect(ren, &r);
            }
            drawTile(inv[slot], x, ry, 32);
            std::string n = tileName(inv[slot]);
            if (n.size() > 18) n = n.substr(0, 18);
            text(n, x + 40, ry + 9, slot == selected ? SDL_Color{255, 230, 140, 255} : SDL_Color{225, 225, 225, 255});
        }
        drawInvBar(int(inv.size()));
        // The map: screens seen so far, and where the hero is.
        // DeskEngine's own; View > Mini Map turns it off (the original had none).
        int m = 9, mx = x, my = kWinH - 10 * m - 84;
        if (miniMap) for (int yy = 0; yy < 10; ++yy)
            for (int xx = 0; xx < 10; ++xx) {
                const auto& cc = cell(xx, yy);
                if (cc.zone < 0) continue;
                SDL_Color col = play->cellVisited(xx, yy) ? roleOf(cc.type).colour : SDL_Color{40, 40, 46, 255};
                if (play->cellVisited(xx, yy) && cc.type == 1) col = {110, 110, 118, 255};
                SDL_SetRenderDrawColor(ren, col.r, col.g, col.b, 255);
                SDL_Rect rr{mx + xx * m, my + yy * m, m - 1, m - 1};
                SDL_RenderFillRect(ren, &rr);
            }
        if (miniMap) rect(mx + play->mapX() * m - 2, my + play->mapY() * m - 2, m + 3, m + 3, {255, 255, 255, 255}, 2);
        // Health and the weapon in hand, beside the map.
        text("HEALTH", x + 116, my, {240, 210, 90, 255});
        healthMeter(x + 150, my + 52, 28);
        text("WEAPON", x + 204, my, {240, 210, 90, 255});
        if (play->weaponTile() >= 0) {
            drawTile(play->weaponTile(), x + 224, my + 26, 32);
            std::string n = tileName(play->weaponTile());
            if (n.size() > 8) n = n.substr(0, 8);
            text(n, x + 204, my + 66, {225, 225, 225, 255});
        } else text("NONE", x + 216, my + 36, {90, 90, 100, 255});
        text("ARROWS WALK SHIFT DRAG", x, kWinH - 74, {120, 120, 130, 255});
        text("SPACE TAKE OR STRIKE", x, kWinH - 56, {120, 120, 130, 255});
        text("CLICK USE  M THE MAP", x, kWinH - 38, {120, 120, 130, 255});
        text("ALT MENUS  F1 HELP", x, kWinH - 20, {120, 120, 130, 255});
        if (paused) {
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_Rect pb{kViewW / 2 - 90, kViewH - 80, 180, 48};
            SDL_RenderFillRect(ren, &pb);
            rect(pb.x, pb.y, pb.w, pb.h, {240, 210, 90, 255}, 2);
            text("PAUSED", kViewW / 2 - textWidth("PAUSED", 4) / 2, kViewH - 70, {240, 210, 90, 255}, 4);
        }
        if (selected >= 0 && mouseX >= 0) drawTile(inv[selected], mouseX - 16, mouseY - 16, 32);
    }

    // ================================================================ release UI (milestone 7)
    // Everything above draws in twice-size coordinates (896 x 576). It is drawn into
    // `body` at half scale, which gives the original's own pixels; the menu bar and
    // dialogs are drawn at that size on `canvas` (448 x 300). The canvas is then
    // scaled up for the window: whole multiples, optionally through Scale2x/3x, and
    // optionally stretched smoothly to fill the window.
    SDL_Texture* body = nullptr;
    SDL_Texture* canvas = nullptr;
    SDL_Texture* out = nullptr;
    int outW = 0, outH = 0;
    std::vector<uint32_t> px, scaled;
    int winScale = 2;
    int volume = 100;                                   // sound effects, 0-100
    bool continueOn = true;                             // offer the last world at start-up
    bool miniMap = true;                                // the visited screens in the panel
    bool fixTypos = true;                               // Options > Correct Typos
    bool panelDetails = true;                           // world number, screen role, map place, hero place and event notes
    int winX = INT32_MIN, winY = INT32_MIN;             // the window's last place
    bool titleAsk = false;                              // the continue question is up over the title
    bool fullscreen = false, smooth = true, stretch = false;
    bool devMode = false, paused = false, running = true;
    bool devStart = false;                              // --dev: opens on the world map, Esc goes back to it
    int gameSpeed = 140;
    da::World pristine;
    bool hasPristine = false;
    SDL_Rect dst{0, 0, kCanvasW * 2, kCanvasH * 2};     // where the canvas lands in the window
    // palette cycling
    da::Palette cycled{};
    uint32_t shownCalls = 0;
    std::vector<int> cycTiles;

    enum Cmd {
        C_None, C_NewWorld, C_Replay, C_Load, C_Save, C_Exit, C_Difficulty, C_Speed, C_WorldCtl, C_Sound, C_Music,
        C_Pause, C_Scale1, C_Scale2, C_Scale3, C_Scale4, C_Fullscreen, C_Smooth, C_Stretch, C_Hotspots, C_HowTo,
        C_Keys, C_About, C_DevMap, C_DevZones, C_DoNew, C_DoReplay, C_DoExit,
        C_QuickSave, C_QuickLoad, C_OpenSaves, C_OpenShots, C_Volume, C_Continue, C_DoContinue,
        C_DevTools, C_TestWin, C_TestLose, C_TestMap, C_MiniMap, C_PanelDetails, C_Typos,
    };
    struct MenuItem { const char* label; const char* key; int cmd; };
    struct Menu { const char* title; std::vector<MenuItem> items; int x = 0, w = 0; };
    std::vector<Menu> menus;
    int openMenu = -1, menuSel = -1;

    enum class Dlg { None, Difficulty, Speed, World, Load, Save, Message, About, Help, Volume };
    Dlg dlg = Dlg::None;
    int dlgValue = 0, dlgPage = 0;
    std::string dlgTitle, dlgText;
    int dlgYes = C_None;                                // a Yes / No box: the command Yes runs
    std::vector<std::string> files;
    int fileSel = 0, fileScroll = 0;
    std::string fileName;
    struct Hit { SDL_Rect r; int action; };
    std::vector<Hit> hits;                              // clickable parts of the dialog drawn last
    bool dragSlider = false;
    SDL_Rect sliderTrack{};

    void buildMenus() {
        // The original's menus (resource 0x8002), plus View for DeskEngine's window.
        menus.clear();
        menus.push_back({"File", {{"New World", "Ctrl+N", C_NewWorld}, {"Replay Story", "Ctrl+R", C_Replay},
                                  {"Load World...", "Ctrl+L", C_Load}, {"Save World...", "Ctrl+S", C_Save},
                                  {"-", "", C_None}, {"Quick Save", "F5", C_QuickSave}, {"Quick Load", "F9", C_QuickLoad},
                                  {"-", "", C_None}, {"Open Saves Folder", "", C_OpenSaves},
                                  {"Open Screenshots Folder", "", C_OpenShots},
                                  {"-", "", C_None}, {"Exit", "Ctrl+X", C_Exit}}});
        menus.push_back({"Options", {{"Combat Difficulty...", "Ctrl+C", C_Difficulty}, {"Game Speed...", "Ctrl+G", C_Speed},
                                     {"World Control...", "Ctrl+W", C_WorldCtl}, {"-", "", C_None},
                                     {"Sound On", "Ctrl+E", C_Sound}, {"Music On", "Ctrl+M", C_Music},
                                     {"Sound Volume...", "", C_Volume},
                                     {"-", "", C_None}, {"Continue Last Game", "", C_Continue}, {"Correct Typos", "", C_Typos},
                                     {"-", "", C_None}, {"Pause", "P", C_Pause}}});
        menus.push_back({"View", {{"Window 1x", "", C_Scale1}, {"Window 2x", "", C_Scale2}, {"Window 3x", "", C_Scale3},
                                  {"Window 4x", "", C_Scale4}, {"Full Screen", "Alt+Enter", C_Fullscreen},
                                  {"-", "", C_None}, {"Smooth Pixels", "", C_Smooth}, {"Stretch to Fit", "", C_Stretch},
                                  {"-", "", C_None}, {"Mini Map", "", C_MiniMap}, {"Panel Details", "", C_PanelDetails},
                                  {"Hotspots", "H", C_Hotspots}}});
        menus.push_back({"Help", {{"How to Play", "F1", C_HowTo}, {"Keys", "", C_Keys}, {"-", "", C_None},
                                  {"Developer Tools", "", C_DevTools}, {"-", "", C_None},
                                  {"About DeskEngine...", "Ctrl+A", C_About}}});
        if (devMode) menus.push_back({"Debug", {{"Win Now", "F7", C_TestWin}, {"Lose Now", "F8", C_TestLose},
                                                {"Give the Map", "F11", C_TestMap}, {"-", "", C_None},
                                                {"World Map", "Esc", C_DevMap}, {"Zone Browser", "Tab", C_DevZones}}});
        int x = 4;
        for (auto& m : menus) { m.x = x; m.w = int(std::strlen(m.title)) * 6 + 8; x += m.w; }
    }

    bool checked(int c) const {
        switch (c) {
            case C_Sound: return soundOn;
            case C_Music: return musicOn;
            case C_Pause: return paused;
            case C_Scale1: case C_Scale2: case C_Scale3: case C_Scale4: return !fullscreen && winScale == c - C_Scale1 + 1;
            case C_Fullscreen: return fullscreen;
            case C_Smooth: return smooth;
            case C_Stretch: return stretch;
            case C_Hotspots: return showHotspots;
            case C_Continue: return continueOn;
            case C_DevTools: return devMode;
            case C_MiniMap: return miniMap;
            case C_PanelDetails: return panelDetails;
            case C_Typos: return fixTypos;
            default: return false;
        }
    }
    bool enabled(int c) const {
        if (c == C_Save || c == C_QuickSave) return play && view == View::Play && da::SaveGame::canSave(*play);
        if (c == C_QuickLoad) return fileExists(quickPath());
        if (c == C_TestWin || c == C_TestLose || c == C_TestMap)
            return play && view == View::Play && !play->winScreen() && !play->loseScreen() && !play->mapOpen();
        if (c == C_Replay) return hasPristine;
        if (c == C_Pause) return play && view == View::Play;
        return true;
    }
    bool modal() const { return openMenu >= 0 || dlg != Dlg::None; }
    bool gameInProgress() const { return play && view == View::Play && play->won() == 0; }

    // -------------------------------------------------------------- 1x drawing
    void fill1(int x, int y, int w, int h, SDL_Color c) {
        SDL_SetRenderDrawColor(ren, c.r, c.g, c.b, 255);
        SDL_Rect r{x, y, w, h};
        SDL_RenderFillRect(ren, &r);
    }
    void text1(const std::string& s, int x, int y, SDL_Color c = {0, 0, 0, 255}) { text(s, x, y, c, 1, true); }
    void bevel(int x, int y, int w, int h, bool raised = true) {         // Windows 3.1 style
        fill1(x, y, w, h, {192, 192, 192, 255});
        const SDL_Color hi{255, 255, 255, 255}, lo{128, 128, 128, 255};
        fill1(x, y, w, 1, raised ? hi : lo); fill1(x, y, 1, h, raised ? hi : lo);
        fill1(x, y + h - 1, w, 1, raised ? lo : hi); fill1(x + w - 1, y, 1, h, raised ? lo : hi);
    }
    void button(int x, int y, int w, const char* label, int action, bool def = false) {
        bevel(x, y, w, 13);
        if (def) { SDL_Color k{0, 0, 0, 255}; fill1(x - 1, y - 1, w + 2, 1, k); fill1(x - 1, y + 13, w + 2, 1, k); fill1(x - 1, y - 1, 1, 15, k); fill1(x + w, y - 1, 1, 15, k); }
        text1(label, x + (w - int(std::strlen(label)) * 6) / 2 + 1, y + 3);
        hits.push_back({{x, y, w, 13}, action});
    }

    void drawMenuBar() {
        fill1(0, 0, kCanvasW, kMenuH, {255, 255, 255, 255});
        fill1(0, kMenuH - 1, kCanvasW, 1, {0, 0, 0, 255});
        for (size_t i = 0; i < menus.size(); ++i) {
            const Menu& m = menus[i];
            const bool open = int(i) == openMenu;
            if (open) fill1(m.x, 0, m.w, kMenuH - 1, {0, 0, 128, 255});
            text1(m.title, m.x + 4, 2, open ? SDL_Color{255, 255, 255, 255} : SDL_Color{0, 0, 0, 255});
        }
        if (paused) text1("PAUSED", kCanvasW - 40, 2, {160, 0, 0, 255});
        if (openMenu < 0) return;
        const Menu& m = menus[openMenu];
        int w = 0;
        for (auto& it : m.items) w = std::max(w, int(std::strlen(it.label) + std::strlen(it.key)) * 6 + 34);
        int h = 4;
        for (auto& it : m.items) h += it.label[0] == '-' ? 5 : 11;
        const int x0 = std::min(m.x, kCanvasW - w - 1), y0 = kMenuH - 1;
        fill1(x0, y0, w + 1, h + 1, {0, 0, 0, 255});
        fill1(x0 + 1, y0 + 1, w - 1, h - 1, {255, 255, 255, 255});
        int y = y0 + 2;
        for (size_t k = 0; k < m.items.size(); ++k) {
            const MenuItem& it = m.items[k];
            if (it.label[0] == '-') { fill1(x0 + 1, y + 2, w - 1, 1, {0, 0, 0, 255}); y += 5; continue; }
            const bool sel = int(k) == menuSel, on = enabled(it.cmd);
            if (sel) fill1(x0 + 1, y, w - 1, 11, {0, 0, 128, 255});
            const SDL_Color c = !on ? SDL_Color{128, 128, 128, 255} : sel ? SDL_Color{255, 255, 255, 255} : SDL_Color{0, 0, 0, 255};
            if (checked(it.cmd)) text1("*", x0 + 4, y + 2, c);
            text1(it.label, x0 + 12, y + 2, c);
            if (*it.key) text1(it.key, x0 + w - 4 - int(std::strlen(it.key)) * 6, y + 2, c);
            y += 11;
        }
    }

    // A menu item under a canvas point, or -1.
    int menuItemAt(int cx, int cy) const {
        if (openMenu < 0) return -1;
        const Menu& m = menus[openMenu];
        int w = 0;
        for (auto& it : m.items) w = std::max(w, int(std::strlen(it.label) + std::strlen(it.key)) * 6 + 34);
        const int x0 = std::min(m.x, kCanvasW - w - 1);
        int y = kMenuH + 1;
        for (size_t k = 0; k < m.items.size(); ++k) {
            const int hgt = m.items[k].label[0] == '-' ? 5 : 11;
            if (cx >= x0 && cx < x0 + w && cy >= y && cy < y + hgt) return m.items[k].label[0] == '-' ? -1 : int(k);
            y += hgt;
        }
        return -1;
    }

    void dialogFrame(int w, int h, const std::string& title, int& x, int& y) {
        x = (kCanvasW - w) / 2; y = kMenuH + (kCanvasH - kMenuH - h) / 2;
        fill1(x - 1, y - 1, w + 2, h + 2, {0, 0, 0, 255});
        bevel(x, y, w, h);
        fill1(x + 2, y + 2, w - 4, 10, {0, 0, 128, 255});
        text1(title, x + (w - int(title.size()) * 6) / 2, y + 4, {255, 255, 255, 255});
    }

    void wrapText(const std::string& t, int x, int y, int maxChars, SDL_Color c = {0, 0, 0, 255}) {
        std::string line, word;
        int row = 0;
        auto flush = [&]() { text1(line, x, y + row * 9, c); line.clear(); ++row; };
        for (size_t i = 0; i <= t.size(); ++i) {
            const char ch = i < t.size() ? t[i] : ' ';
            if (ch == '\n' || ch == ' ') {
                if (!line.empty() && int(line.size() + 1 + word.size()) > maxChars) flush();
                if (!word.empty()) { line += (line.empty() ? "" : " ") + word; word.clear(); }
                if (ch == '\n') flush();
            } else word += ch;
        }
        if (!line.empty()) flush();
    }

    static std::vector<std::string> helpPages() {
        return {
            "WALKING\nArrows (or numpad) walk one square a tick; hold to keep going. Home, PgUp, End, PgDn walk diagonally. "
            "Hold Shift to push a block ahead or pull one behind.\n\nTAKING AND TALKING\nWalk into an item to see it, then Space "
            "(or a click) takes it. Walk into a character to talk. Space or Enter closes what is said.",
            "USING ITEMS\nClick an item in the inventory, then click Indy or a square next to him. On Indy a weapon is taken "
            "in hand and food or medicine eaten. Right-click puts the item back.\n\nFIGHTING\nSpace, Insert or the right mouse "
            "button strike the way Indy faces with the weapon in hand.",
            "THE MAP\nWith the Map first in the inventory, M shows it. Click a screen you have visited for a hint. "
            "On a teleporter pad the map lets you pick another pad.\n\nTHE GOAL\nDr. Brody, in the town, says what to find. "
            "Each screen you solve gives what the next one needs. Find the goal and the game is won.",
            "MENUS\nAlt or F10 opens the menus; arrows and Enter choose. Ctrl+N new world, Ctrl+R replay, Ctrl+L load, "
            "Ctrl+S save, F5 quick save, F9 quick load, Ctrl+E sound, Ctrl+M music, P pause, Alt+Enter full screen, F1 this help.\n\nSAVED WORLDS\nThey "
            "go in the saves folder, in the original's .WLD format. You can also drop a .WLD on the window.",
        };
    }

    void drawDialog() {
        hits.clear();
        if (dlg == Dlg::None) return;
        int x, y;
        auto slider = [&](int sx, int sy, int sw, int lo, int hi, const char* a, const char* b, const char* c) {
            sliderTrack = {sx, sy, sw, 8};
            bevel(sx, sy + 2, sw, 4, false);
            const int tx = sx + (dlgValue - lo) * (sw - 6) / std::max(1, hi - lo);
            bevel(tx, sy - 2, 7, 12);
            text1(a, sx, sy + 12);
            text1(b, sx + (sw - int(std::strlen(b)) * 6) / 2, sy + 12);
            text1(c, sx + sw - int(std::strlen(c)) * 6, sy + 12);
            hits.push_back({{sx - 4, sy - 3, sw + 8, 14}, 100});
        };
        switch (dlg) {
            case Dlg::Difficulty:                                                   // dialog 0x806f
                dialogFrame(200, 78, "Combat Difficulty", x, y);
                slider(x + 14, y + 22, 172, 0, 100, "Easy", "Medium", "Hard");
                button(x + 40, y + 56, 50, "OK", 1, true); button(x + 110, y + 56, 50, "Cancel", 0);
                break;
            case Dlg::Volume:                                                       // DeskEngine's own
                dialogFrame(200, 78, "Sound Volume", x, y);
                slider(x + 14, y + 22, 172, 0, 100, "Off", "Half", "Full");
                button(x + 40, y + 56, 50, "OK", 1, true); button(x + 110, y + 56, 50, "Cancel", 0);
                break;
            case Dlg::Speed:                                                        // dialog 0x80d7
                dialogFrame(200, 78, "Game Speed", x, y);
                slider(x + 14, y + 22, 172, 1, 90, "Slow", "Normal", "Fast");
                button(x + 40, y + 56, 50, "OK", 1, true); button(x + 110, y + 56, 50, "Cancel", 0);
                break;
            case Dlg::World: {                                                      // dialog 0x80da
                dialogFrame(200, 84, "World Control", x, y);
                text1("Make NEXT World...", x + 12, y + 18);
                const char* names[3] = {"Small", "Medium", "Large"};
                for (int i = 0; i < 3; ++i) {
                    const int bx = x + 14 + i * 60;
                    bevel(bx, y + 32, 52, 14, dlgValue != i + 1);
                    if (dlgValue == i + 1) fill1(bx + 1, y + 33, 50, 12, {0, 0, 128, 255});
                    text1(names[i], bx + (52 - int(std::strlen(names[i])) * 6) / 2, y + 36,
                          dlgValue == i + 1 ? SDL_Color{255, 255, 255, 255} : SDL_Color{0, 0, 0, 255});
                    hits.push_back({{bx, y + 32, 52, 14}, 200 + i + 1});
                }
                button(x + 40, y + 62, 50, "OK", 1, true); button(x + 110, y + 62, 50, "Cancel", 0);
                break;
            }
            case Dlg::Load: case Dlg::Save: {
                const bool saving = dlg == Dlg::Save;
                dialogFrame(240, 156, saving ? "Save World" : "Load World", x, y);
                text1("saves folder:", x + 10, y + 16);
                const int rows = 8, ly = y + 26;
                bevel(x + 10, ly, 220, rows * 10 + 4, false);
                fill1(x + 11, ly + 1, 218, rows * 10 + 2, {255, 255, 255, 255});
                fileScroll = std::clamp(fileScroll, 0, std::max(0, int(files.size()) - rows));
                if (files.empty()) text1("(no saved worlds yet)", x + 14, ly + 4, {128, 128, 128, 255});
                for (int i = 0; i < rows && fileScroll + i < int(files.size()); ++i) {
                    const int k = fileScroll + i;
                    const bool sel = k == fileSel;
                    if (sel) fill1(x + 11, ly + 2 + i * 10, 218, 10, {0, 0, 128, 255});
                    text1(files[k], x + 14, ly + 4 + i * 10, sel ? SDL_Color{255, 255, 255, 255} : SDL_Color{0, 0, 0, 255});
                    hits.push_back({{x + 11, ly + 2 + i * 10, 218, 10}, 300 + k});
                }
                if (saving) {
                    text1("File name:", x + 10, y + 116);
                    bevel(x + 74, y + 113, 156, 13, false);
                    fill1(x + 75, y + 114, 154, 11, {255, 255, 255, 255});
                    text1(fileName + ((SDL_GetTicks() / 400) % 2 ? "_" : ""), x + 78, y + 116);
                }
                button(x + 60, y + 136, 50, saving ? "Save" : "Open", 1, true); button(x + 130, y + 136, 50, "Cancel", 0);
                break;
            }
            case Dlg::Message: {
                const int lines = 1 + int(std::count(dlgText.begin(), dlgText.end(), '\n')) + int(dlgText.size()) / 36;
                const int h = 40 + lines * 9;
                dialogFrame(240, h, dlgTitle, x, y);
                wrapText(dlgText, x + 12, y + 18, 36);
                if (dlgYes != C_None) { button(x + 60, y + h - 18, 50, "Yes", 1, true); button(x + 130, y + h - 18, 50, "No", 0); }
                else button(x + 95, y + h - 18, 50, "OK", 1, true);
                break;
            }
            case Dlg::About:
                dialogFrame(260, 156, "About DeskEngine", x, y);
                text1(std::string("DeskEngine ") + kVersion, x + 12, y + 18);
                text1("A Smaller Hammer App", x + 12, y + 28);
                text1("Copyright (c) 2026 Smaller Hammer", x + 12, y + 42);
                text1("MIT Licence. SDL2 (zlib licence).", x + 12, y + 52);
                wrapText("Plays Indiana Jones and his Desktop Adventures from your own copy of the game. "
                         "No part of the game is included. Not affiliated with or endorsed by Lucasfilm, "
                         "LucasArts or Disney.", x + 12, y + 66, 40);
                button(x + 105, y + 138, 50, "OK", 1, true);
                break;
            case Dlg::Help: {
                const auto pages = helpPages();
                dlgPage = std::clamp(dlgPage, 0, int(pages.size()) - 1);
                dialogFrame(300, 200, "How to Play (" + std::to_string(dlgPage + 1) + " of " + std::to_string(pages.size()) + ")", x, y);
                fill1(x + 6, y + 16, 288, 160, {255, 255, 255, 255});
                wrapText(pages[size_t(dlgPage)], x + 10, y + 20, 46);
                button(x + 40, y + 182, 60, "< Back", 2); button(x + 120, y + 182, 60, "Next >", 3); button(x + 200, y + 182, 60, "Close", 1, true);
                break;
            }
            case Dlg::None: break;
        }
    }

    // -------------------------------------------------------------- commands
    void message(const std::string& title, const std::string& t, int yes = C_None) {
        dlg = Dlg::Message; dlgTitle = title; dlgText = t; dlgYes = yes;
    }
    std::string exeText(int id, const char* fallback) const {
        std::string s = data.exeString(id);
        return s.empty() ? fallback : s;
    }
    void listSaves() {
        files.clear();
        std::error_code ec;
        for (auto& e : std::filesystem::directory_iterator(std::filesystem::u8path(subFolder("saves")), ec)) {
            std::string n = e.path().filename().u8string(), u = n;
            for (auto& ch : u) ch = char(std::toupper(static_cast<unsigned char>(ch)));
            if (u.size() > 4 && u.substr(u.size() - 4) == ".WLD") files.push_back(n);
        }
        std::sort(files.begin(), files.end());
        fileSel = 0; fileScroll = 0;
    }
    void setScale(int k) {
        winScale = k; fullscreen = false;
        SDL_SetWindowFullscreen(win, 0);
        SDL_SetWindowSize(win, kCanvasW * k, kCanvasH * k);
        SDL_SetWindowPosition(win, SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED);
        ini.setInt("DeskEngine", "Scale", k); ini.setInt("DeskEngine", "Fullscreen", 0); saveIni();
    }
    void setFullscreen(bool on) {
        fullscreen = on;
        SDL_SetWindowFullscreen(win, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
        if (!on) SDL_SetWindowSize(win, kCanvasW * winScale, kCanvasH * winScale);
        ini.setInt("DeskEngine", "Fullscreen", on ? 1 : 0); saveIni();
    }
    void newGame() {
        newWorld(uint32_t(std::rand()) & 0x7FFF, true);
        if (world.ok) startPlay();
        else message("New World", "No world could be built. Try again.");
    }

    void command(int c) {
        openMenu = -1; menuSel = -1;
        if (!enabled(c)) {
            if (c == C_Save && play && view == View::Play) message("Save World", "The world can't be saved just now: not on the map, during a scene or once the game is over.");
            return;
        }
        switch (c) {
            case C_NewWorld:
                if (gameInProgress()) message("New World", "This command will discard\nthe current world.\nBuild a new one anyway?", C_DoNew);
                else newGame();
                break;
            case C_DoNew: newGame(); break;
            case C_Replay:                                                          // Ctrl+R (strings 0xe009, 0xe01c)
                if (!hasPristine) message("Replay Story", exeText(0xe01c, "No saved story to replay. Choose New World."));
                else if (gameInProgress()) message("Replay Story", exeText(0xe009, "Replay anyway?"), C_DoReplay);
                else command(C_DoReplay);
                break;
            case C_DoReplay: { const da::World w = pristine; world = w; mapDirty = true; startPlay(); break; }
            case C_Load: listSaves(); dlg = Dlg::Load; break;
            case C_Save:
                listSaves(); dlg = Dlg::Save; fileName = "SAVEGAME.WLD";
                break;
            case C_Exit: message("Exit", exeText(0xe01b, "Quit DeskEngine?"), C_DoExit); break;
            case C_DoExit: running = false; break;
            case C_Difficulty: dlg = Dlg::Difficulty; dlgValue = difficulty; break;
            case C_Speed: dlg = Dlg::Speed; dlgValue = std::clamp(0xba - gameSpeed, 1, 0x5a); break;   // 1018:9393
            case C_WorldCtl: dlg = Dlg::World; dlgValue = int(size); break;
            case C_Sound:
                soundOn = !soundOn; ini.setInt("OPTIONS", "PlaySound", soundOn ? 1 : 0); saveIni(); applySettings();
                break;
            case C_Music:
                musicOn = !musicOn; ini.setInt("OPTIONS", "PlayMusic", musicOn ? 1 : 0); saveIni(); applySettings();
                if (!musicOn) audio.stopMusic();
                break;
            case C_Pause: paused = !paused; break;
            case C_Scale1: case C_Scale2: case C_Scale3: case C_Scale4: setScale(c - C_Scale1 + 1); break;
            case C_Fullscreen: setFullscreen(!fullscreen); break;
            case C_Smooth: smooth = !smooth; ini.setInt("DeskEngine", "Smooth", smooth ? 1 : 0); saveIni(); break;
            case C_Stretch: stretch = !stretch; ini.setInt("DeskEngine", "Stretch", stretch ? 1 : 0); saveIni(); break;
            case C_Hotspots: showHotspots = !showHotspots; break;
            case C_QuickSave:                                                   // F5
                saveGame(quickPath());
                if (playMsg == "WORLD SAVED") playMsg = "QUICK SAVED";
                break;
            case C_QuickLoad:                                                   // F9
                if (!openGame(quickPath())) message("Quick Load", exeText(0xe008, "This file is not a saved world."));
                else playMsg = "QUICK LOADED";
                break;
            case C_OpenSaves: SDL_OpenURL(("file:///" + subFolder("saves")).c_str()); break;
            case C_OpenShots: SDL_OpenURL(("file:///" + subFolder("screenshots")).c_str()); break;
            case C_Volume: dlg = Dlg::Volume; dlgValue = volume; break;
            case C_Continue: continueOn = !continueOn; ini.setInt("DeskEngine", "Continue", continueOn ? 1 : 0); saveIni(); break;
            case C_DoContinue: titleAsk = false; if (!openGame(autoPath())) message("Continue", "The last world could not be opened."); break;
            case C_HowTo: dlg = Dlg::Help; dlgPage = 0; break;
            case C_Keys: dlg = Dlg::Help; dlgPage = 3; break;
            case C_About: dlg = Dlg::About; break;
            case C_Typos: fixTypos = !fixTypos; ini.setInt("DeskEngine", "CorrectTypos", fixTypos ? 1 : 0); saveIni(); break;
            case C_PanelDetails:
                panelDetails = !panelDetails; ini.setInt("DeskEngine", "PanelDetails", panelDetails ? 1 : 0); saveIni();
                if (!panelDetails) { playMsg.clear(); playMsgTile = -1; }
                break;
            case C_MiniMap: miniMap = !miniMap; ini.setInt("DeskEngine", "MiniMap", miniMap ? 1 : 0); saveIni(); break;
            case C_DevTools:                                                    // Help menu: the Debug menu and test keys
                devMode = testKeys = !devMode;
                ini.setInt("DeskEngine", "DevTools", devMode ? 1 : 0); saveIni();
                buildMenus();
                break;
            case C_TestWin: case C_TestLose:                                    // as script instructions WinGame / LoseGame set it
                if (!testKeys) break;
                play->setOver(c == C_TestWin ? 1 : -1);
                playMsg = c == C_TestWin ? "TEST - WIN" : "TEST - LOSE"; playMsgTile = -1;
                break;
            case C_TestMap: {
                if (!testKeys) break;
                auto& inv = play->inventoryRef();
                if (std::find(inv.begin(), inv.end(), 0x1BB) == inv.end()) inv.insert(inv.begin(), 0x1BB);   // the Map, first
                playMsg = "TEST - THE MAP"; playMsgTile = 0x1BB;
                break;
            }
            case C_DevMap: if (devMode) view = View::World; break;                 // the game waits; Esc goes back to it
            case C_DevZones: if (devMode) view = View::Zones; break;
            default: break;
        }
    }

    // OK (1), Cancel (0) or another button of the open dialog.
    void dialogAction(int a) {
        const Dlg d = dlg;
        if (a >= 300) { fileSel = a - 300; if (d == Dlg::Save) fileName = files[size_t(fileSel)]; return; }
        if (a > 200 && a < 210) { dlgValue = a - 200; return; }
        if (d == Dlg::Help && (a == 2 || a == 3)) { dlgPage += a == 3 ? 1 : -1; return; }
        if (a == 100) return;
        dlg = Dlg::None;
        if (a != 1) return;
        switch (d) {
            case Dlg::Difficulty:
                difficulty = dlgValue; if (play) play->difficulty = difficulty;
                ini.setInt("OPTIONS", "Difficulty", difficulty); saveIni();
                break;
            case Dlg::Volume:
                volume = dlgValue; audio.setVolume(volume);
                ini.setInt("DeskEngine", "SoundVolume", volume); saveIni();
                audio.play(5, soundOn, false);                                  // a sample at the new volume
                break;
            case Dlg::Speed:
                gameSpeed = std::clamp(0xba - dlgValue, 0x60, 0xb9);                  // 1018:93c2
                if (play) play->tickMs = uint32_t(gameSpeed);
                ini.setInt("OPTIONS", "GameSpeed", gameSpeed); saveIni();
                break;
            case Dlg::World:
                size = da::WorldSize(dlgValue); ini.setInt("OPTIONS", "WorldSize", dlgValue); saveIni();
                break;
            case Dlg::Load:
                if (fileSel >= 0 && fileSel < int(files.size()) && !openGame(joinPath(subFolder("saves"), files[size_t(fileSel)].c_str())))
                    message("Load World", exeText(0xe008, "This file is not a saved world."));
                break;
            case Dlg::Save: {
                std::string n = fileName;
                if (n.empty()) break;
                std::string u = n;
                for (auto& ch : u) ch = char(std::toupper(static_cast<unsigned char>(ch)));
                if (u.size() < 4 || u.substr(u.size() - 4) != ".WLD") n += ".WLD";
                saveGame(joinPath(subFolder("saves"), n.c_str()));
                if (playMsg == "COULD NOT SAVE") message("Save World", "The world could not be saved.");
                break;
            }
            case Dlg::Message: if (dlgYes != C_None) command(dlgYes); break;
            default: break;
        }
    }

    void sliderTo(int cx) {
        const int lo = dlg == Dlg::Speed ? 1 : 0, hi = dlg == Dlg::Speed ? 90 : 100;
        dlgValue = std::clamp(lo + (cx - sliderTrack.x) * (hi - lo) / std::max(1, sliderTrack.w - 6), lo, hi);
    }

    // Keys while a menu or dialog is open. True if used.
    bool modalKey(SDL_Keycode k) {
        if (openMenu >= 0) {
            const auto& items = menus[openMenu].items;
            auto step = [&](int d) {
                for (int n = 0; n < int(items.size()); ++n) {
                    menuSel = (menuSel + d + int(items.size())) % int(items.size());
                    if (items[size_t(menuSel)].label[0] != '-') break;
                }
            };
            if (k == SDLK_ESCAPE || k == SDLK_LALT || k == SDLK_RALT || k == SDLK_F10) { openMenu = -1; menuSel = -1; }
            else if (k == SDLK_LEFT) { openMenu = (openMenu + int(menus.size()) - 1) % int(menus.size()); menuSel = 0; }
            else if (k == SDLK_RIGHT) { openMenu = (openMenu + 1) % int(menus.size()); menuSel = 0; }
            else if (k == SDLK_DOWN) step(1);
            else if (k == SDLK_UP) step(-1);
            else if ((k == SDLK_RETURN || k == SDLK_KP_ENTER || k == SDLK_SPACE) && menuSel >= 0) command(items[size_t(menuSel)].cmd);
            return true;
        }
        if (dlg == Dlg::None) return false;
        const bool list = dlg == Dlg::Load || dlg == Dlg::Save;
        if (k == SDLK_ESCAPE) dialogAction(0);
        else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) dialogAction(1);
        else if ((dlg == Dlg::Difficulty || dlg == Dlg::Speed || dlg == Dlg::Volume) && (k == SDLK_LEFT || k == SDLK_RIGHT)) {
            const int lo = dlg == Dlg::Speed ? 1 : 0, hi = dlg == Dlg::Speed ? 90 : 100;
            dlgValue = std::clamp(dlgValue + (k == SDLK_LEFT ? -5 : 5), lo, hi);
        }
        else if (dlg == Dlg::World && (k == SDLK_LEFT || k == SDLK_RIGHT)) dlgValue = std::clamp(dlgValue + (k == SDLK_LEFT ? -1 : 1), 1, 3);
        else if (dlg == Dlg::Help && (k == SDLK_LEFT || k == SDLK_RIGHT)) dlgPage += k == SDLK_RIGHT ? 1 : -1;
        else if (list && (k == SDLK_UP || k == SDLK_DOWN) && !files.empty()) {
            fileSel = std::clamp(fileSel + (k == SDLK_DOWN ? 1 : -1), 0, int(files.size()) - 1);
            if (fileSel < fileScroll) fileScroll = fileSel;
            if (fileSel >= fileScroll + 8) fileScroll = fileSel - 7;
            if (dlg == Dlg::Save) fileName = files[size_t(fileSel)];
        }
        else if (dlg == Dlg::Save && k == SDLK_BACKSPACE && !fileName.empty()) fileName.pop_back();
        return true;
    }

    // The original's accelerators (resource 0x8002) and DeskEngine's own keys.
    bool shortcut(SDL_Keycode k, Uint16 mod) {
        const bool ctrl = (mod & KMOD_CTRL) != 0, alt = (mod & KMOD_ALT) != 0;
        if (alt && (k == SDLK_RETURN || k == SDLK_KP_ENTER)) { command(C_Fullscreen); return true; }
        if (k == SDLK_F1) { command(C_HowTo); return true; }
        if (k == SDLK_F5) { command(C_QuickSave); return true; }
        if (k == SDLK_F9) { command(C_QuickLoad); return true; }
        if (ctrl) {
            switch (k) {
                case SDLK_n: command(C_NewWorld); return true;
                case SDLK_r: command(C_Replay); return true;
                case SDLK_l: case SDLK_o: command(C_Load); return true;
                case SDLK_s: command(C_Save); return true;
                case SDLK_x: command(C_Exit); return true;
                case SDLK_c: command(C_Difficulty); return true;
                case SDLK_g: command(C_Speed); return true;
                case SDLK_w: command(C_WorldCtl); return true;
                case SDLK_e: command(C_Sound); return true;
                case SDLK_m: command(C_Music); return true;
                case SDLK_a: command(C_About); return true;
                default: return false;
            }
        }
        if (k == SDLK_p && view == View::Play) { command(C_Pause); return true; }
        return false;
    }

    // -------------------------------------------------------------- palette cycling
    void findCyclingTiles() {
        cycTiles.clear();
        for (size_t t = 0; t < data.tiles.size(); ++t)
            for (uint8_t c : data.tiles[t].pixels) if (da::cyclingIndex(c)) { cycTiles.push_back(int(t)); break; }
    }
    // Redraws the tiles that use cycling colours when the game has cycled (1018:8e40).
    void updateCycling() {
        const uint32_t calls = (play && view == View::Play) ? play->paletteCalls() : 0;
        if (calls == shownCalls) return;
        shownCalls = calls;
        da::cyclePalette(pal, calls, cycled);
        uint32_t buf[da::kTileSize * da::kTileSize];
        for (int t : cycTiles) {
            const auto& tile = data.tiles[size_t(t)];
            const bool transparent = tile.flags & da::TF_Transparent;
            for (int i = 0; i < da::kTileSize * da::kTileSize; ++i) {
                const uint8_t c = tile.pixels[size_t(i)];
                const uint32_t a = (transparent && c == 0) ? 0 : 255;
                const auto& rgb = cycled[c];
                buf[i] = (a << 24) | (uint32_t(rgb.b) << 16) | (uint32_t(rgb.g) << 8) | rgb.r;
            }
            SDL_Rect r{(t % atlasCols) * da::kTileSize, (t / atlasCols) * da::kTileSize, da::kTileSize, da::kTileSize};
            SDL_UpdateTexture(atlas, &r, buf, da::kTileSize * 4);
        }
    }

    // -------------------------------------------------------------- frame
    bool makeTargets() {
        if (!body) {
            body = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, kWinW / 2, kWinH / 2);
            if (body) { SDL_SetRenderTarget(ren, body); SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren); SDL_SetRenderTarget(ren, nullptr); }
        }
        if (!canvas) canvas = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, kCanvasW, kCanvasH);
        return body && canvas;
    }

    // ---------------------------------------------------------- screen changes
    // Edge scroll (1018:47b8), the door wipe (1018:0000) and a new world's start
    // (1020:0ed0: five closing steps 100 ms apart, then state 11's eleven steps).
    // The game waits while they play, as the original's does.
    enum class Fx { None, Scroll, Wipe, NewGame };
    Fx fx = Fx::None;
    uint32_t fxStart = 0, fxSerial = 0;
    int fxDx = 0, fxDy = 0, fxForced = -1;
    SDL_Texture* oldView = nullptr;
    SDL_Texture* newView = nullptr;
    static constexpr int kArea = kViewW / 2;                                    // 288: the play area at 1x

    // ---------------------------------------------------------- the mouse cursor
    // 1018:6668 (OnSetCursor) with the cursors from the player's DESKADV.EXE, loaded
    // at 1018:9989 into view +0x68...+0x7c: an arrow for each walking direction, a
    // cross over Indy (0x76), and 0xc2 while an item is on show. None at all while
    // walking by keys, holding an item or during a screen change.
    std::map<int, SDL_Cursor*> cursors;
    int cursorScale = 0, cursorShown = -1;
    SDL_Cursor* arrowCursor = nullptr;
    SDL_Cursor* gameCursor(int id, int k) {
        if (k != cursorScale) {
            for (auto& c : cursors) SDL_FreeCursor(c.second);
            cursors.clear(); cursorScale = k;
        }
        auto it = cursors.find(id);
        if (it != cursors.end()) return it->second;
        SDL_Cursor* cur = nullptr;
        auto src = data.exeCursors.find(id);
        if (src != data.exeCursors.end()) {
            const auto& c = src->second;
            SDL_Surface* sf = SDL_CreateRGBSurfaceWithFormat(0, c.w * k, c.h * k, 32, SDL_PIXELFORMAT_ARGB8888);
            if (sf) {
                auto* px = static_cast<uint32_t*>(sf->pixels);
                for (int y = 0; y < c.h * k; ++y)
                    for (int x = 0; x < c.w * k; ++x) px[size_t(y) * (sf->pitch / 4) + x] = c.argb[size_t(y / k) * c.w + x / k];
                cur = SDL_CreateColorCursor(sf, c.hotX * k, c.hotY * k);
                SDL_FreeSurface(sf);
            }
        }
        cursors[id] = cur;
        return cur;
    }
    void updateCursor() {
        int id = 0;                                                             // 0: the system arrow, -1: none
        if (view == View::Play && play && !modal() && !paused && !title) {
            const int mx = mouseX / 2, my = mouseY / 2;                         // the play area at 1x
            const bool nearView = mx >= -12 && my >= -12 && mx < kArea + 12 && my < kArea + 12;   // doc +0x104e grown by 12
            if (fx != Fx::None) id = -1;                                        // state 6
            else if (play->mapOpen() || play->winScreen() || play->loseScreen() || play->speech()) id = 0;
            else if (play->state() == da::GameState::ItemShown) id = 0xc2;
            else if (play->keyWalking()) id = -1;                               // +0x42
            else if (selected >= 0 && nearView) id = -1;                            // the held item is drawn instead
            else if (nearView || play->mouseWalking()) {
                static const int ids[3][3] = {{0x71, 0x6a, 0x73}, {0x6c, 0x76, 0x6d}, {0x72, 0x6b, 0x74}};   // [dx+1][dy+1]
                id = ids[std::clamp(play->faceX(), -1, 1) + 1][std::clamp(play->faceY(), -1, 1) + 1];
                play->faceMouse();
            }
        }
        const int k = std::clamp(dst.w / kCanvasW, 1, 3);                      // the cursors grow with the picture
        if (id == cursorShown && k == cursorScale) return;
        cursorShown = id;
        if (id < 0) { SDL_ShowCursor(SDL_DISABLE); return; }
        SDL_ShowCursor(SDL_ENABLE);
        if (!arrowCursor) arrowCursor = SDL_CreateSystemCursor(SDL_SYSTEM_CURSOR_ARROW);
        SDL_Cursor* c = id ? gameCursor(id, k) : nullptr;
        SDL_SetCursor(c ? c : arrowCursor);
    }

    bool mouseWalk = false;                                                     // the left button went down in the play area
    bool noFx = false;                                                          // --shot: still pictures only
    bool fxActive() const { return fx != Fx::None || title; }

    // The title picture at start-up (the data file's STUP, doc state 7 sub-state 1):
    // shown with THEME.MID and the "Loading Game Data..." box, then the new world's
    // closing wipe over it (1020:0ed0). The flourish the original asks for then
    // doesn't cut the theme off, so it isn't played here either.
    bool title = false;
    uint32_t titleStart = 0;
    SDL_Texture* titleTex = nullptr;
    static constexpr uint32_t kTitleLoading = 1200, kTitleEnd = 2700;          // ms: the box goes, then the wipe
    void beginTitle() {
        if (data.startupImage.size() < size_t(kArea) * kArea || !play) return;
        if (!titleTex) {
            titleTex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, kArea, kArea);
            if (!titleTex) return;
            std::vector<uint32_t> px(size_t(kArea) * kArea);
            for (size_t i = 0; i < px.size(); ++i) {
                const auto& rgb = pal[data.startupImage[i]];
                px[i] = 0xFF000000u | (uint32_t(rgb.b) << 16) | (uint32_t(rgb.g) << 8) | rgb.r;
            }
            SDL_UpdateTexture(titleTex, nullptr, px.data(), kArea * 4);
        }
        title = true; titleStart = SDL_GetTicks(); fx = Fx::None;
        play->liveSounds.clear();                                               // no flourish over the theme
        audio.play(15, soundOn, musicOn);                                       // THEME.MID
    }
    void drawTitle() {
        SDL_Rect a{0, 0, kArea, kArea};
        SDL_RenderCopy(ren, titleTex, nullptr, &a);
        SDL_Rect panel[2] = {{kArea, 32, kWinW / 2 - kArea, kWinH / 2 - 32}, {kArea, 0, 120, 32}};   // empty until the game starts, but for the icons
        SDL_SetRenderDrawColor(ren, 16, 20, 34, 255);
        SDL_RenderFillRects(ren, panel, 2);
        if (SDL_GetTicks() - titleStart < kTitleLoading || fxForced == -2) {
            bevel(38, 248, 207, 31);
            const std::string t = "Loading Game Data...";
            text1(t, 38 + (207 - int(t.size()) * 6) / 2, 260);
        }
    }
    // Called each frame: ends the title at its time.
    void checkTitle() {
        if (!title || SDL_GetTicks() - titleStart < kTitleEnd) return;
        if (!titleAsk && continueOn && fileExists(autoPath())) {                // ask once, over the title
            titleAsk = true;
            message("Continue", "Continue the world you were playing last time?", C_DoContinue);
            return;
        }
        if (titleAsk && dlg != Dlg::None) return;                               // still asking
        {
            title = false;
            beginFx(Fx::NewGame);
            fx = fx == Fx::NewGame ? Fx::NewGame : Fx::None;
        }
    }
    void beginFx(Fx kind, int dx = 0, int dy = 0) {
        if (!body || noFx) return;
        if (!oldView) oldView = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, kArea, kArea);
        if (!newView) newView = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_TARGET, kArea, kArea);
        if (!oldView || !newView) return;
        SDL_Rect a{0, 0, kArea, kArea};
        SDL_SetRenderTarget(ren, oldView);                                      // the last frame shown
        SDL_RenderCopy(ren, body, &a, nullptr);
        SDL_SetRenderTarget(ren, nullptr);
        fx = kind; fxDx = dx; fxDy = dy; fxStart = SDL_GetTicks(); fxForced = -1;
    }
    // Called after each game update: starts the animation the game asked for.
    void checkFx() {
        if (!play) return;
        if (play->transitionSerial() == fxSerial) return;
        fxSerial = play->transitionSerial();
        if (play->transition() == da::Play::Transition::Scroll) beginFx(Fx::Scroll, play->transitionDx(), play->transitionDy());
        else if (play->transition() == da::Play::Transition::Wipe) {
            beginFx(Fx::Wipe);
            // DeskEngine's own choice: the opening theme stops when Indy goes indoors
            // (a screen that isn't on the world map). Outdoors it plays to the end.
            const int mx = play->mapX(), my = play->mapY();
            const bool indoors = mx >= 0 && my >= 0 && mx < 10 && my < 10 && world.cells[my * 10 + mx].zone != play->zone();
            if (indoors && audio.musicPlaying() == 15) audio.stopMusic();
        }
    }
    // The step to show, or -1 once finished.
    int fxStep() {
        if (fxForced >= 0) return fxForced;
        const uint32_t t = SDL_GetTicks() - fxStart, tick = uint32_t(std::max(1, gameSpeed));
        switch (fx) {
            case Fx::Scroll: { const int k = 1 + int(t / 50); return k > 18 ? -1 : k; }        // 1018:4b7e: 50 ms a step
            case Fx::Wipe: { const int k = int(t / tick); return k > 10 ? -1 : k; }
            case Fx::NewGame: {
                if (t < 500) return int(t / 100);                                             // 1020:0f4a: 100 ms
                const int k = int((t - 500) / tick); return k > 10 ? -1 : 100 + k;            // state 11, over black
            }
            default: return -1;
        }
    }
    // Paints the wipe's step k: 0-4 black rings from the outside in, 5 black,
    // 6-10 the new screen opening from the centre (1018:0000).
    void wipeStep(int k, SDL_Texture* from) {
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_Rect a{0, 0, kArea, kArea};
        SDL_RenderFillRect(ren, &a);
        if (k <= 4) {
            const int o = (k + 1) * 32, n = (9 - 2 * (k + 1)) * 32;
            if (n > 0 && from) { SDL_Rect r{o, o, n, n}; SDL_RenderCopy(ren, from, &r, &r); }
        } else if (k >= 6) {
            const int o = (10 - k) * 32, n = (2 * k - 11) * 32;
            SDL_Rect r{o, o, n, n};
            SDL_RenderCopy(ren, newView, &r, &r);
        }
    }
    void drawFx() {
        if (fx == Fx::None) return;
        const int k = fxStep();
        if (k < 0) { fx = Fx::None; return; }
        SDL_Rect a{0, 0, kArea, kArea};
        SDL_SetRenderTarget(ren, newView);
        SDL_RenderCopy(ren, body, &a, nullptr);
        SDL_SetRenderTarget(ren, body);
        SDL_RenderSetClipRect(ren, &a);
        if (fx == Fx::Scroll) {                                                 // 16 pixels a step
            const int sh = 16 * k;
            SDL_Rect o{-fxDx * sh, -fxDy * sh, kArea, kArea}, n{fxDx * (kArea - sh), fxDy * (kArea - sh), kArea, kArea};
            SDL_RenderCopy(ren, oldView, nullptr, &o);
            SDL_RenderCopy(ren, newView, nullptr, &n);
        } else if (fx == Fx::Wipe) {
            wipeStep(k, oldView);
        } else if (k < 100) {
            wipeStep(k, oldView);                                               // closing over the old picture
        } else {
            wipeStep(k - 100, nullptr);                                         // state 11: steps 0-4 over black
        }
        SDL_RenderSetClipRect(ren, nullptr);
    }

    void drawBody() {
        SDL_SetRenderTarget(ren, body);
        SDL_RenderSetScale(ren, 0.5f, 0.5f);
        SDL_SetRenderDrawColor(ren, 16, 20, 34, 255);
        SDL_RenderClear(ren);
        SDL_Rect left{0, 0, kViewW, kViewH};
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderFillRect(ren, &left);
        switch (view) {
            case View::World: drawWorldMap(); worldPanel(); soundIcons(); break;
            case View::Screen: screenView(); break;
            case View::Zones: zonesView(); break;
            case View::Play: playView(); soundIcons(); break;
        }
        SDL_RenderSetScale(ren, 1.0f, 1.0f);
        if (view == View::Play && title && titleTex) drawTitle();
        else if (view == View::Play) drawFx();
        else fx = Fx::None;
    }

    // The canvas at 1x, scaled by `factor` (Scale2x/3x when smooth is on), into px/scaled.
    void composeFrame(int& w, int& h, int factor) {
        updateCycling();
        drawBody();
        SDL_SetRenderTarget(ren, canvas);
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        SDL_Rect b{0, kMenuH, kWinW / 2, kWinH / 2};
        SDL_RenderCopy(ren, body, nullptr, &b);
        drawMenuBar();
        drawDialog();
        px.resize(size_t(kCanvasW) * kCanvasH);
        SDL_RenderReadPixels(ren, nullptr, SDL_PIXELFORMAT_ARGB8888, px.data(), kCanvasW * 4);
        SDL_SetRenderTarget(ren, nullptr);
        if (smooth && factor >= 2) da::pixelScale(px, kCanvasW, kCanvasH, std::min(factor, 4), scaled);
        else { scaled = px; factor = 1; }
        w = kCanvasW * (factor >= 2 && smooth ? std::min(factor, 4) : 1);
        h = kCanvasH * (factor >= 2 && smooth ? std::min(factor, 4) : 1);
    }

    void render() {
        int ww = kCanvasW * winScale, wh = kCanvasH * winScale;
        SDL_GetRendererOutputSize(ren, &ww, &wh);
        const int k = std::max(1, std::min(ww / kCanvasW, wh / kCanvasH));      // whole multiple that fits
        int fw, fh;
        composeFrame(fw, fh, k);
        if (!out || outW != fw || outH != fh) {
            if (out) SDL_DestroyTexture(out);
            out = SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, fw, fh);
            outW = fw; outH = fh;
        }
        SDL_UpdateTexture(out, nullptr, scaled.data(), fw * 4);
        if (stretch) {                                                          // fill the window, keeping the shape
            const double s = std::min(double(ww) / kCanvasW, double(wh) / kCanvasH);
            dst.w = int(kCanvasW * s); dst.h = int(kCanvasH * s);
            SDL_SetTextureScaleMode(out, SDL_ScaleModeLinear);
        } else {
            dst.w = kCanvasW * k; dst.h = kCanvasH * k;
            SDL_SetTextureScaleMode(out, SDL_ScaleModeNearest);
        }
        dst.x = (ww - dst.w) / 2; dst.y = (wh - dst.h) / 2;
        SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
        SDL_RenderClear(ren);
        SDL_RenderCopy(ren, out, nullptr, &dst);
        SDL_RenderPresent(ren);
        updateCursor();
    }

    // A window point to the canvas (1x); false outside the picture.
    bool toCanvas(int wx, int wy, int& cx, int& cy) const {
        int ow = 0, oh = 0, lw = 0, lh = 0;
        SDL_GetRendererOutputSize(ren, &ow, &oh);
        SDL_GetWindowSize(win, &lw, &lh);
        if (lw > 0 && lh > 0) { wx = wx * ow / lw; wy = wy * oh / lh; }       // high-DPI windows
        if (dst.w <= 0 || dst.h <= 0) return false;
        cx = (wx - dst.x) * kCanvasW / dst.w; cy = (wy - dst.y) * kCanvasH / dst.h;
        return cx >= 0 && cy >= 0 && cx < kCanvasW && cy < kCanvasH;
    }

    // Saves the picture as shown (scaled by `factor`) as a BMP.
    void screenshot(std::string path = {}, int factor = 0) {
        int fw, fh;
        composeFrame(fw, fh, factor > 0 ? factor : winScale);
        if (!smooth || factor == 1) {                                           // whole-multiple nearest, as on screen
            const int k = factor > 0 ? factor : winScale;
            std::vector<uint32_t> big(size_t(kCanvasW) * k * kCanvasH * k);
            for (int y = 0; y < kCanvasH * k; ++y)
                for (int x = 0; x < kCanvasW * k; ++x) big[size_t(y) * kCanvasW * k + x] = px[size_t(y / k) * kCanvasW + x / k];
            scaled.swap(big); fw = kCanvasW * k; fh = kCanvasH * k;
        }
        SDL_Surface* s = SDL_CreateRGBSurfaceWithFormatFrom(scaled.data(), fw, fh, 32, fw * 4, SDL_PIXELFORMAT_ARGB8888);
        if (!s) return;
        if (path.empty()) {
            char name[64];
            std::snprintf(name, sizeof name, "deskengine_%ld.png", long(std::time(nullptr)));
            path = joinPath(subFolder("screenshots"), name);
        }
        std::string ext = path.size() > 4 ? path.substr(path.size() - 4) : "";
        for (auto& c : ext) c = char(std::tolower(static_cast<unsigned char>(c)));
        if (ext == ".bmp") SDL_SaveBMP(s, path.c_str());                       // the test shots
        else {                                                                  // F12: PNG
            std::vector<uint8_t> rgb(size_t(fw) * fh * 3);
            for (size_t k = 0; k < size_t(fw) * fh; ++k) {
                const uint32_t v = scaled[k];
                rgb[k * 3] = uint8_t(v >> 16); rgb[k * 3 + 1] = uint8_t(v >> 8); rgb[k * 3 + 2] = uint8_t(v);
            }
            stbi_write_png(path.c_str(), fw, fh, 3, rgb.data(), fw * 3);
        }
        SDL_FreeSurface(s);
    }
};

} // namespace

int main(int argc, char** argv) {
    if (SDL_Init(SDL_INIT_VIDEO) != 0) { std::fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    App app;
    bool shotRun = false;
    for (int i = 1; i < argc; ++i) if (std::string(argv[i]) == "--shot") shotRun = true;
    if (!shotRun) makeFolders();                                                // game, saves, settings and screenshots
    std::string folder = shotRun ? findGameFolder(argc, argv) : gameSetup(argc, argv);
    if (!shotRun && folder.empty()) return 0;                                   // Quit
    app.folder = folder;
    std::string err;
    if (!app.data.load(joinPath(folder, "DESKTOP.DAW"), err)) {
        fail("Could not load DESKTOP.DAW.\n\n" + err +
             "\n\nThe file may be damaged or from another version. Copy DESKTOP.DAW again from your original game into\n" + subFolder("game"));
        return 1;
    }
    if (!da::loadPaletteFromExe(joinPath(folder, "DESKADV.EXE"), app.pal, err)) {
        fail("Could not read the palette from DESKADV.EXE.\n\n" + err);
        return 1;
    }
    app.data.loadExeStrings(joinPath(folder, "DESKADV.EXE"), err);              // map hints, Brody's lines
    app.data.loadExeCursors(joinPath(folder, "DESKADV.EXE"));                   // the mouse cursors
    bool shotMode = false;
    for (int i = 1; i < argc; ++i) if (std::string(argv[i]) == "--shot") shotMode = true;
    app.loadSettings();
    bool seedGiven = false;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "--test-keys") app.testKeys = true;
        if (std::string(argv[i]) == "--seed") seedGiven = true;
    }
    if (shotMode) { app.iniPath.clear(); app.ini = da::IniFile{}; app.gamesWon = 0; app.difficulty = 50; }   // tests: no settings file
    else {
        std::string aerr; app.audio.open(app.data, folder, aerr);
        app.audio.setVolume(app.volume);
        // Without the sound files the game is silent: say so once, unless told not to.
        const GameFiles g = gameFilesIn(folder);
        if ((g.waves == 0 || g.songs == 0) && app.ini.getInt("DeskEngine", "SoundWarning", 1) != 0) {
            const std::string msg = std::string("No ") + (g.waves == 0 && g.songs == 0 ? "sound effects (.WAV) or music (.MID)" : g.waves == 0 ? "sound effects (.WAV)" : "music (.MID)") +
                " found in\n" + folder + "\n\nThe game will play without them. Copy the .WAV and .MID files from your original game into that folder to hear them.";
            const SDL_MessageBoxButtonData b[2] = {{SDL_MESSAGEBOX_BUTTON_RETURNKEY_DEFAULT, 0, "OK"}, {0, 1, "Don't Ask"}};
            SDL_MessageBoxData box{SDL_MESSAGEBOX_WARNING | SDL_MESSAGEBOX_BUTTONS_LEFT_TO_RIGHT, nullptr, "DeskEngine - no sound files", msg.c_str(), 2, b, nullptr};
            int choice = 0;
            if (SDL_ShowMessageBox(&box, &choice) == 0 && choice == 1) { app.ini.setInt("DeskEngine", "SoundWarning", 0); app.saveIni(); }
        }
    }

    for (int i = 1; i < argc; ++i) if (std::string(argv[i]) == "--dev") app.devStart = app.devMode = true;
    if (!shotMode && app.ini.getInt("DeskEngine", "DevTools", 0) != 0) app.devMode = app.testKeys = true;   // Help > Developer Tools
    app.noFx = shotMode;
    if (shotMode) { app.winScale = 2; app.fullscreen = false; app.smooth = std::getenv("DESKENGINE_SMOOTH") != nullptr; app.stretch = false; }
    app.win = SDL_CreateWindow("DeskEngine", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED, kCanvasW * app.winScale, kCanvasH * app.winScale,
                               SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI | (shotMode ? SDL_WINDOW_HIDDEN : 0));
    if (!shotMode && app.winX != INT32_MIN && app.winY != INT32_MIN && app.win) {   // back where it was, if that's still on a screen
        for (int dsp = 0; dsp < SDL_GetNumVideoDisplays(); ++dsp) {
            SDL_Rect r;
            if (SDL_GetDisplayBounds(dsp, &r) == 0 && app.winX + 40 >= r.x && app.winX + 40 < r.x + r.w && app.winY + 20 >= r.y && app.winY + 20 < r.y + r.h) {
                SDL_SetWindowPosition(app.win, app.winX, app.winY); break;
            }
        }
    }
    if (app.fullscreen) SDL_SetWindowFullscreen(app.win, SDL_WINDOW_FULLSCREEN_DESKTOP);
    app.ren = SDL_CreateRenderer(app.win, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC | SDL_RENDERER_TARGETTEXTURE);
    if (!app.ren) app.ren = SDL_CreateRenderer(app.win, -1, SDL_RENDERER_SOFTWARE | SDL_RENDERER_TARGETTEXTURE);
    if (!app.win || !app.ren) { fail(std::string("Could not create window: ") + SDL_GetError()); return 1; }
    if (!app.buildAtlas() || !app.makeTargets()) { fail("Could not create the textures."); return 1; }
    SDL_SetWindowMinimumSize(app.win, kCanvasW, kCanvasH);
    app.findCyclingTiles();
    app.buildMenus();
    std::srand(unsigned(std::time(nullptr)));
    uint32_t firstSeed = uint32_t(std::rand()) & 0x7FFF;
    for (int i = 1; i + 1 < argc; ++i)                     // --seed N: open on that world
        if (std::string(argv[i]) == "--seed") firstSeed = uint32_t(std::strtoul(argv[i + 1], nullptr, 10)) & 0x7FFF;
    app.newWorld(firstSeed, !seedGiven && !shotMode);           // a random first world uses the INI's history, as N does
    if (!shotMode && !app.devStart) { app.startPlay(); app.beginTitle(); }   // like the original: the title, then the game

    // Non-interactive screenshot mode, used for testing.
    for (int i = 1; i + 2 < argc; ++i) {
        if (std::string(argv[i]) != "--shot") continue;
        std::string out = argv[i + 1], mode = argv[i + 2];
        auto num = [&](int k, long d) { return (i + k < argc) ? std::strtol(argv[i + k], nullptr, 10) : d; };
        if (mode == "play") {
            // Scripted play, one tick per character: U D L R, 7 9 1 3 diagonals, . stand;
            // lower case holds Shift. ! presses Space; @ then a slot digit then a
            // direction (U D L R, or H for the hero) uses an inventory item there.
            // Waits in scripts pass at once; speech stays until !.
            // DESKENGINE_LOAD=file opens a saved world instead; DESKENGINE_SAVE=file saves
            // after the moves; DESKENGINE_OVER=1 / -1 sets the won / lost flag after the
            // moves and runs DESKENGINE_ENDTICKS ticks (default 1). In the moves, $ is M
            // (the map), % a click on the win screen, #xy a click on map cell x,y.
            const char* loadPath = std::getenv("DESKENGINE_LOAD");
            if (loadPath) { if (!app.openGame(loadPath)) { std::printf("open failed: %s\n", app.playMsg.c_str()); return 1; } }
            else {
                app.newWorld(uint32_t(num(3, 1)));
                app.startPlay();
                if (i + 9 < argc)   // optional start: map x, map y, hero x, hero y
                    app.play->startAt(int(num(6, 0)), int(num(7, 0)), int(num(8, 0)), int(num(9, 0)));
            }
            std::string moves = (i + 4 < argc) ? argv[i + 4] : "";
            // Test hooks for screenshots: DESKENGINE_GIVE=443,12 puts items in the
            // inventory; DESKENGINE_SEEN=1 marks every screen as visited.
            if (const char* put = std::getenv("DESKENGINE_PUT")) {          // zone,x,y: stand Indy there (tests)
                int z = 0, px = 0, py = 0;
                if (std::sscanf(put, "%d,%d,%d", &z, &px, &py) == 3) { app.play->setZone(z, app.play->mapX(), app.play->mapY()); app.play->setHero(px, py); app.play->refreshCamera(); }
            }
            if (const char* hurt = std::getenv("DESKENGINE_HURT")) app.play->changeHealth(-std::atoi(hurt));
            if (const char* give = std::getenv("DESKENGINE_GIVE"))
                for (const char* q = give; *q;) {
                    char* end; long t = std::strtol(q, &end, 10);
                    if (end == q) break;
                    if (t >= 0 && t < long(app.data.tiles.size())) app.play->inventoryRef().push_back(int(t));
                    q = *end ? end + 1 : end;
                }
            if (std::getenv("DESKENGINE_WON")) app.play->setWon(1);
            if (std::getenv("DESKENGINE_SOUNDOFF")) { app.soundOn = false; app.applySettings(); }   // the icons, for screenshots
            if (std::getenv("DESKENGINE_MUSICOFF")) { app.musicOn = false; app.applySettings(); }           // as after a win (Brody's lines)
            if (std::getenv("DESKENGINE_SEEN"))
                for (int cy = 0; cy < 10; ++cy) for (int cx = 0; cx < 10; ++cx) app.play->cellStateRef(cx, cy).visited = true;
            bool trace = std::getenv("DESKENGINE_TRACE") != nullptr;
            auto drain = [&]() {          // let waits pass, stop at speech
                for (int k = 0; k < 10000 && app.play->showing() && !app.play->speech(); ++k) app.play->update(1000000, false);
                if (trace) for (int n : app.play->liveSounds) std::printf("  sound %d %s\n", n, app.soundName(n).c_str());
                app.play->liveSounds.clear();
            };
            drain();
            const char* fxEnv = std::getenv("DESKENGINE_FX");                   // a step of the screen change the last move makes
            for (size_t ci = 0; ci < moves.size(); ++ci) {
                char ch = moves[ci];
                if (fxEnv && ci + 1 == moves.size()) { app.updateCycling(); app.drawBody(); }
                int dx = 0, dy = 0;
                if (ch == '!') { app.play->confirm(); drain(); app.noteEvent(); continue; }
                if (ch == '&' || ch == '~') { app.play->setOver(ch == '&' ? 1 : -1); continue; }   // test keys F9 / F10
                if (ch == '^') { auto& inv = app.play->inventoryRef(); inv.insert(inv.begin(), 0x1BB); continue; }   // F11
                if (ch == '$') { bool ok = app.play->openMap(); if (trace) std::printf("map %s\n", ok ? "opened" : "not opened"); continue; }
                if (ch == '%') { bool ok = app.play->leaveWinScreen(); if (trace) std::printf("win screen click: %s (ticks %d)\n", ok ? "back to the game" : "nothing", app.play->endTicks()); drain(); continue; }
                if (ch == '#' && ci + 2 < moves.size()) {   // the teleporter map: choose cell x,y
                    bool ok = app.play->mapChoose(moves[ci + 1] - '0', moves[ci + 2] - '0');
                    ci += 2; app.noteEvent();
                    if (trace) std::printf("map %d,%d: %s zone %d hero %d,%d\n", app.play->mapX(), app.play->mapY(),
                                           ok ? "teleported" : app.play->mapOpen() ? "hint" : "closed", app.play->zone(), app.play->heroX(), app.play->heroY());
                    if (trace && app.play->speech()) std::printf("speech: %s\n", app.play->speech()->text.c_str());
                    continue;
                }
                if (ch == '@' && ci + 2 < moves.size()) {
                    int slot = moves[ci + 1] - '0'; char d = char(std::toupper(static_cast<unsigned char>(moves[ci + 2])));
                    ci += 2;
                    int ux = app.play->heroX() + (d == 'L' ? -1 : d == 'R' ? 1 : 0);
                    int uy = app.play->heroY() + (d == 'U' ? -1 : d == 'D' ? 1 : 0);
                    app.play->useItem(slot, ux, uy); app.noteEvent(); drain();
                    if (trace) std::printf("use %d at %d,%d: %s\n", slot, ux, uy, da::eventName(app.play->event()));
                    continue;
                }
                switch (std::toupper(static_cast<unsigned char>(ch))) {
                    case 'U': dy = -1; break; case 'D': dy = 1; break;
                    case 'L': dx = -1; break; case 'R': dx = 1; break;
                    case '7': dx = -1; dy = -1; break; case '9': dx = 1; dy = -1; break;
                    case '1': dx = -1; dy = 1; break; case '3': dx = 1; dy = 1; break;
                    default: break;
                }
                if (app.play->showing()) { drain(); if (app.play->speech()) continue; }
                app.play->tick(dx, dy, std::islower(static_cast<unsigned char>(ch)) != 0);
                app.noteEvent();
                drain();
                if (trace)
                    std::printf("%c zone %d map %d,%d hero %d,%d tile %d %s%s\n", ch, app.play->zone(), app.play->mapX(),
                                app.play->mapY(), app.play->heroX(), app.play->heroY(), app.play->heroTile(),
                                da::eventName(app.play->event()), app.play->speech() ? " (speech)" : "");
                if (trace && app.play->speech()) std::printf("  says: %s\n", app.play->speech()->text.c_str());
            }
            if (fxEnv) {
                app.noFx = false; app.checkFx(); app.noFx = true;
                if (app.fxActive()) app.fxForced = std::atoi(fxEnv);
                if (trace) std::printf("fx %d step %d\n", int(app.fx), app.fxForced);
            }
            if (trace && app.play->speech()) std::printf("speech: %s\n", app.play->speech()->text.c_str());
            if (const char* over = std::getenv("DESKENGINE_OVER")) {
                app.play->setOver(std::atoi(over));
                const char* et = std::getenv("DESKENGINE_ENDTICKS");
                const int n = et ? std::atoi(et) : 1;
                for (int k = 0; k < n; ++k) { app.play->tick(0, 0, false); drain(); }
                if (trace) std::printf("over: won %d games %d score %d zone %d end ticks %d\n", app.play->won(), app.play->gamesWon,
                                       app.play->score(), app.play->zone(), app.play->endTicks());
            }
            if (const char* sp = std::getenv("DESKENGINE_SAVE")) {
                const bool can = da::SaveGame::canSave(*app.play);
                if (can) {
                    const auto b = da::SaveGame::save(*app.play, int64_t(std::time(nullptr)));
                    if (FILE* f = std::fopen(sp, "wb")) { std::fwrite(b.data(), 1, b.size(), f); std::fclose(f); }
                }
                if (trace) std::printf("save: %s\n", can ? "written" : "not allowed now");
            }
            app.showHotspots = num(5, 0) != 0;
        } else if (mode == "world" || mode == "screen" || mode == "hover") {
            app.newWorld(uint32_t(num(3, 1)));
            app.view = View::World;
            if (mode == "screen") { app.showHotspots = num(6, 0) != 0; app.openScreen(int(num(4, app.world.startX)), int(num(5, app.world.startY))); }
            if (mode == "hover") { app.hoverX = int(num(4, 0)); app.hoverY = int(num(5, 0)); }
        } else {
            app.view = View::Zones; app.zone = int(num(3, 0)) % int(app.data.zones.size()); app.showHotspots = true;
        }
        if (const char* m = std::getenv("DESKENGINE_MENU")) { app.openMenu = std::atoi(m); app.menuSel = 0; }   // screenshots of the UI
        if (const char* d = std::getenv("DESKENGINE_DIALOG")) {
            const std::string n = d;
            if (n == "difficulty") app.command(App::C_Difficulty); else if (n == "speed") app.command(App::C_Speed);
            else if (n == "world") app.command(App::C_WorldCtl); else if (n == "load") app.command(App::C_Load);
            else if (n == "save") app.command(App::C_Save); else if (n == "about") app.command(App::C_About);
            else if (n == "help") app.command(App::C_HowTo); else if (n == "exit") app.command(App::C_Exit);
            else if (n == "replay") app.command(App::C_Replay);
            else if (n == "keys") app.command(App::C_Keys); else if (n == "volume") app.command(App::C_Volume);
            else if (n == "continue") app.message("Continue", "Continue the world you were playing last time?", App::C_DoContinue);
        }
        if (std::getenv("DESKENGINE_PAUSE")) app.paused = true;
        if (std::getenv("DESKENGINE_NOMINIMAP")) app.miniMap = false;
        if (const char* sc = std::getenv("DESKENGINE_INVSCROLL")) app.invScroll = std::atoi(sc);
        if (const char* sl = std::getenv("DESKENGINE_SELECT")) app.selected = std::atoi(sl);
        if (std::getenv("DESKENGINE_NODETAILS")) { app.panelDetails = false; app.playMsg.clear(); }
        if (std::getenv("DESKENGINE_TITLE") && app.play) { app.beginTitle(); app.fxForced = -2; }   // the title with its box
        const char* sc = std::getenv("DESKENGINE_SCALE");
        app.screenshot(out, sc ? std::atoi(sc) : 2);
        return 0;
    }

    uint32_t lastTick = SDL_GetTicks();
    const uint32_t quitAfter = std::getenv("DESKENGINE_QUITAFTER") ? uint32_t(std::atoi(std::getenv("DESKENGINE_QUITAFTER"))) : 0;
    bool altAlone = false;                                 // Alt pressed and let go on its own opens the menus
    SDL_StartTextInput();
    while (app.running) {
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_QUIT) { app.running = false; continue; }
            if (e.type == SDL_WINDOWEVENT && e.window.event == SDL_WINDOWEVENT_FOCUS_LOST) {   // Alt+Tab
                altAlone = false;
                if (app.mouseWalk && app.play) { app.mouseWalk = false; app.play->mouseUp(); }
                continue;
            }
            if (e.type == SDL_MOUSEBUTTONDOWN) altAlone = false;
            if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT) app.invBarUp();
            if (e.type == SDL_MOUSEBUTTONUP && e.button.button == SDL_BUTTON_LEFT && app.mouseWalk && app.play) {
                app.mouseWalk = false; app.play->mouseUp();                    // wherever the button is let go
            }
            if (e.type == SDL_RENDER_TARGETS_RESET || e.type == SDL_RENDER_DEVICE_RESET) { app.mapDirty = true; app.shownCalls = ~0u; continue; }
            if (e.type == SDL_DROPFILE) {                                      // a .WLD dropped on the window
                if (e.drop.file) {
                    if (!app.openGame(e.drop.file)) app.message("Load World", app.exeText(0xe008, "This file is not a saved world."));
                    SDL_free(e.drop.file);
                }
                lastTick = SDL_GetTicks();
                continue;
            }
            if (e.type == SDL_TEXTINPUT) {                                     // typing a file name in Save World
                if (app.dlg == App::Dlg::Save)
                    for (const char* q = e.text.text; *q; ++q)
                        if ((std::isalnum(static_cast<unsigned char>(*q)) || std::strchr(" _-.", *q)) && app.fileName.size() < 40) app.fileName += *q;
                continue;
            }
            // ---- the mouse: window -> canvas -> the play area's twice-size coordinates
            if (e.type == SDL_MOUSEMOTION || e.type == SDL_MOUSEBUTTONDOWN || e.type == SDL_MOUSEBUTTONUP) {
                const int wx = e.type == SDL_MOUSEMOTION ? e.motion.x : e.button.x, wy = e.type == SDL_MOUSEMOTION ? e.motion.y : e.button.y;
                int cx = -1, cy = -1;
                const bool in = app.toCanvas(wx, wy, cx, cy);
                if (app.openMenu >= 0 || (e.type == SDL_MOUSEBUTTONDOWN && in && cy < kMenuH)) {
                    if (e.type == SDL_MOUSEMOTION) { app.menuSel = app.menuItemAt(cx, cy); continue; }
                    if (e.type != SDL_MOUSEBUTTONDOWN) continue;
                    if (in && cy < kMenuH) {
                        int hit = -1;
                        for (size_t i = 0; i < app.menus.size(); ++i) if (cx >= app.menus[i].x && cx < app.menus[i].x + app.menus[i].w) hit = int(i);
                        app.openMenu = hit == app.openMenu ? -1 : hit; app.menuSel = -1;
                    } else {
                        const int item = app.menuItemAt(cx, cy);
                        if (item >= 0) app.command(app.menus[size_t(app.openMenu)].items[size_t(item)].cmd);
                        else { app.openMenu = -1; app.menuSel = -1; }
                    }
                    continue;
                }
                if (app.dlg != App::Dlg::None) {
                    if (e.type == SDL_MOUSEBUTTONUP) { app.dragSlider = false; continue; }
                    if (e.type == SDL_MOUSEMOTION) { if (app.dragSlider) app.sliderTo(cx); continue; }
                    if (e.button.button != SDL_BUTTON_LEFT) continue;
                    for (const auto& h : app.hits) {
                        SDL_Point p{cx, cy};
                        if (!SDL_PointInRect(&p, &h.r)) continue;
                        if (h.action == 100) { app.dragSlider = true; app.sliderTo(cx); }
                        else { app.dialogAction(h.action); if (h.action >= 300 && e.button.clicks == 2) app.dialogAction(1); }
                        break;
                    }
                    continue;
                }
                const int bx = (in && cy >= kMenuH) ? cx * 2 : -10000, by = (in && cy >= kMenuH) ? (cy - kMenuH) * 2 : -10000;
                if (e.type == SDL_MOUSEMOTION) { e.motion.x = bx; e.motion.y = by; } else { e.button.x = bx; e.button.y = by; }
            }
            if (e.type == SDL_MOUSEWHEEL && app.dlg != App::Dlg::None) { app.fileScroll -= e.wheel.y; continue; }
            if (e.type == SDL_KEYUP) {
                const SDL_Keycode k = e.key.keysym.sym;
                if ((k == SDLK_LALT || k == SDLK_RALT) && altAlone && !app.modal()) { app.openMenu = 0; app.menuSel = 0; altAlone = false; continue; }
                if (app.view == View::Play && app.play) {
                    int dx, dy;
                    if (directionOf(k, dx, dy)) app.play->keyUp(dx, dy);
                }
                continue;
            }
            if (app.view == View::Play && app.play && !app.modal()) {
                if (e.type == SDL_MOUSEMOTION) {
                    app.mouseX = e.motion.x; app.mouseY = e.motion.y;
                    app.invBarMove(e.motion.y);
                    // 1018:699c: every move in the play area, with the left button held or not.
                    const bool inArea = e.motion.x >= 0 && e.motion.y >= 0 && e.motion.x < kViewW && e.motion.y < kViewH;
                    if (!app.paused && (inArea || app.play->mouseWalking()))
                        app.play->mouseMove(e.motion.x / 2, e.motion.y / 2, app.mouseWalk && (e.motion.state & SDL_BUTTON_LMASK) != 0);
                }
                if (e.type == SDL_MOUSEWHEEL) app.scrollInv(-e.wheel.y);
                if (e.type == SDL_MOUSEBUTTONDOWN && app.paused) continue;
                if (e.type == SDL_MOUSEBUTTONDOWN && app.play->mapOpen()) {
                    int mx, my;
                    if (app.play->speech()) app.play->confirm();                // a hint's balloon: a click closes it
                    else if (e.button.button == SDL_BUTTON_LEFT && app.teleCellAt(e.button.x, e.button.y, mx, my)) app.play->mapChoose(mx, my);
                    else app.play->mapCancel();
                    app.noteEvent();
                } else if (e.type == SDL_MOUSEBUTTONDOWN && app.play->winScreen()) {
                    // 1018:50d6: a left click in the picture, once it has been up 51 ticks.
                    if (e.button.button == SDL_BUTTON_LEFT && e.button.x >= 0 && e.button.x < kViewW && app.play->leaveWinScreen())
                        { app.playMsg = "BACK IN THE GAME"; app.playMsgTile = -1; }
                } else if (e.type == SDL_MOUSEBUTTONDOWN && app.play->loseScreen()) {
                    // nothing: the original waits for its menu
                } else if (e.type == SDL_MOUSEBUTTONDOWN) {
                    const int bx = e.button.x, by = e.button.y;
                    int cx, cy;
                    if (e.button.button == SDL_BUTTON_RIGHT) {
                        // Puts a held item back; otherwise strikes with the weapon (1018:6f44).
                        if (app.selected >= 0) app.selected = -1;
                        else if (app.play->attack()) app.noteEvent();
                    }
                    else if (e.button.button == SDL_BUTTON_LEFT) {
                        const int slot = app.inventorySlotAt(bx, by);
                        if (app.invBarDown(bx, by)) {}
                        else if (slot >= 0) app.selected = slot == app.selected ? -1 : slot;
                        else if (app.selected >= 0 && app.viewCell(bx, by, cx, cy)) {
                            app.play->useItem(app.selected, cx, cy);
                            app.selected = -1;
                            app.noteEvent();
                        } else if (app.viewCell(bx, by, cx, cy) &&
                                   (app.play->speech() || app.play->state() == da::GameState::ItemShown)) {
                            app.play->confirm();                          // a click also takes or closes
                            app.noteEvent();
                        } else if (app.viewCell(bx, by, cx, cy)) {
                            app.mouseWalk = true;                         // hold to walk towards the pointer (1018:699c)
                            app.play->mouseMove(bx / 2, by / 2, true);
                        }
                    }
                }
            }
            if (!app.modal()) {
                if (e.type == SDL_MOUSEMOTION && app.view == View::World) {
                    int x = (e.motion.x - kMapX) / kMapCell, y = (e.motion.y - kMapY) / kMapCell;
                    bool in = e.motion.x >= kMapX && e.motion.y >= kMapY && x < 10 && y < 10;
                    app.hoverX = in ? x : -1; app.hoverY = in ? y : -1;
                }
                if (e.type == SDL_MOUSEBUTTONDOWN) {
                    if (app.view == View::World && e.button.button == SDL_BUTTON_LEFT && e.button.x >= kMapX && e.button.y >= kMapY)
                        app.openScreen((e.button.x - kMapX) / kMapCell, (e.button.y - kMapY) / kMapCell);
                    else if (app.view == View::Screen && e.button.button == SDL_BUTTON_RIGHT)
                        app.view = View::World;
                }
            }
            if (e.type != SDL_KEYDOWN) continue;
            const int nz = int(app.data.zones.size());
            SDL_Keycode k = e.key.keysym.sym;
            altAlone = (k == SDLK_LALT || k == SDLK_RALT);
            if (app.modal()) { app.modalKey(k); continue; }
            if (k == SDLK_F10) { app.openMenu = 0; app.menuSel = 0; continue; }
            if (k == SDLK_F12) { app.screenshot(); continue; }
            if (app.shortcut(k, e.key.keysym.mod)) { lastTick = SDL_GetTicks(); continue; }
            if (k == SDLK_h) { app.showHotspots = !app.showHotspots; continue; }
            switch (app.view) {
                case View::World:
                    if (k == SDLK_ESCAPE) {                                     // back to the game, or (no game yet) ask to quit
                        if (app.play) app.view = View::Play;
                        else app.command(App::C_Exit);
                    }
                    else if (k == SDLK_TAB) app.view = View::Zones;
                    else if (k == SDLK_n) { app.play.reset(); app.newWorld(uint32_t(std::rand()) & 0x7FFF, true); }   // a new world ends the game
                    else if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {          // back to the game, or start one
                        if (app.play) app.view = View::Play; else app.startPlay();
                        lastTick = SDL_GetTicks();
                    }
                    else if (k == SDLK_s) {
                        app.play.reset();
                        app.size = app.size == da::WorldSize::Small ? da::WorldSize::Medium
                                 : app.size == da::WorldSize::Medium ? da::WorldSize::Large : da::WorldSize::Small;
                        app.newWorld(app.world.seed);
                    }
                    break;
                case View::Screen:
                    if (k == SDLK_ESCAPE || k == SDLK_BACKSPACE || k == SDLK_TAB) app.view = View::World;
                    else if (k == SDLK_LEFT) app.moveScreen(-1, 0);
                    else if (k == SDLK_RIGHT) app.moveScreen(1, 0);
                    else if (k == SDLK_UP) app.moveScreen(0, -1);
                    else if (k == SDLK_DOWN) app.moveScreen(0, 1);
                    else if (k == SDLK_1) app.showLayer[0] = !app.showLayer[0];
                    else if (k == SDLK_2) app.showLayer[1] = !app.showLayer[1];
                    else if (k == SDLK_3) app.showLayer[2] = !app.showLayer[2];
                    break;
                case View::Play: {
                    int dx, dy;
                    if (app.paused) break;
                    if (app.play->mapOpen()) {
                        if (app.play->speech() && (k == SDLK_SPACE || k == SDLK_RETURN || k == SDLK_INSERT)) app.play->confirm();
                        else if (k == SDLK_ESCAPE || k == SDLK_SPACE || k == SDLK_RETURN || k == SDLK_m) app.play->mapCancel();   // M: 1018:8a54
                        break;
                    }
                    if (k == SDLK_ESCAPE) {
                        if (app.selected >= 0) app.selected = -1;
                        else if (app.devStart) app.view = View::World;          // the game waits on the map
                    }
                    else if (app.play->winScreen() || app.play->loseScreen()) { /* keys do nothing here (1018:877c) */ }
                    else if (k == SDLK_m) { if (!app.play->openMap()) { app.playMsg = "NO MAP TO LOOK AT"; app.playMsgTile = -1; } }
                    else if (app.testKeys && k == SDLK_F7) app.command(App::C_TestWin);
                    else if (app.testKeys && k == SDLK_F8) app.command(App::C_TestLose);
                    else if (app.testKeys && k == SDLK_F11) app.command(App::C_TestMap);
                    else if (directionOf(k, dx, dy)) {
                        if (!e.key.repeat) app.play->keyDown(dx, dy);
                        else app.play->keyRepeat(dx, dy);                 // the key's repeat takes back over from the mouse
                    }
                    else if (k == SDLK_SPACE || k == SDLK_INSERT) { app.play->confirm(); app.noteEvent(); }   // also strikes (1018:87e2)
                    else if (k == SDLK_RETURN && (app.play->speech() || app.play->state() == da::GameState::ItemShown)) {
                        app.play->confirm(); app.noteEvent();
                    }
                    else if (k == SDLK_1) app.showLayer[0] = !app.showLayer[0];
                    else if (k == SDLK_2) app.showLayer[1] = !app.showLayer[1];
                    else if (k == SDLK_3) app.showLayer[2] = !app.showLayer[2];
                    break;
                }
                case View::Zones:
                    if (k == SDLK_ESCAPE || k == SDLK_TAB) app.view = View::World;
                    else if (k == SDLK_RIGHT) app.zone = (app.zone + 1) % nz;
                    else if (k == SDLK_LEFT) app.zone = (app.zone + nz - 1) % nz;
                    else if (k == SDLK_DOWN) app.zone = (app.zone + 10) % nz;
                    else if (k == SDLK_UP) app.zone = (app.zone + nz - 10) % nz;
                    else if (k == SDLK_1) app.showLayer[0] = !app.showLayer[0];
                    else if (k == SDLK_2) app.showLayer[1] = !app.showLayer[1];
                    else if (k == SDLK_3) app.showLayer[2] = !app.showLayer[2];
                    break;
            }
        }
        // The original's game timer (one step per tick while a key is down), and
        // script playback. Menus, dialogs and Pause stop the game.
        uint32_t now = SDL_GetTicks();
        app.checkTitle();
        app.invBarTick();
        if (quitAfter && SDL_GetTicks() > quitAfter) app.running = false;      // tests: DESKENGINE_QUITAFTER=ms
        if (app.view == View::Play && app.play && !app.modal() && !app.paused && !app.fxActive()) {
            app.play->update(now - lastTick, (SDL_GetModState() & KMOD_SHIFT) != 0);
            app.noteEvent();
            app.playSounds();
            app.checkFx();
        }
        lastTick = now;
        app.render();
        SDL_Delay(4);
    }
    app.onExit();
    app.audio.close();
    if (app.mapTex) SDL_DestroyTexture(app.mapTex);
    SDL_DestroyTexture(app.atlas);
    SDL_DestroyRenderer(app.ren);
    SDL_DestroyWindow(app.win);
    SDL_Quit();
    return 0;
}
