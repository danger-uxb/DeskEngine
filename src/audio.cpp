// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
#include "audio.h"
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

namespace da {

namespace {

// The file name part of a path as the DAW stores it ("C:\INDY\MASTER\PUSH.WAV").
std::string baseName(const std::string& p) {
    const size_t s = p.find_last_of("\\/:");
    return s == std::string::npos ? p : p.substr(s + 1);
}

std::string join(const std::string& dir, const std::string& f) {
    if (dir.empty()) return f;
    const char c = dir.back();
    return (c == '/' || c == '\\') ? dir + f : dir + "/" + f;
}

// The file in the game folder, whatever the letter case (Linux cares, Windows doesn't).
std::string findFile(const std::string& dir, const std::string& name) {
    std::string up = name, low = name;
    for (auto& ch : up) ch = char(std::toupper(static_cast<unsigned char>(ch)));
    for (auto& ch : low) ch = char(std::tolower(static_cast<unsigned char>(ch)));
    for (const std::string& n : {name, up, low}) {
        const std::string p = join(dir, n);
        if (FILE* f = std::fopen(p.c_str(), "rb")) { std::fclose(f); return p; }
    }
    return {};
}

// The MCI alias the original opens each song under (1018:4c8a, table at doc +0x544).
const char* kAlias[5] = {"FLOURISH", "THEME", "DIED", "WIN", "EERIE"};

} // namespace

AudioPlayer::~AudioPlayer() { close(); }

bool AudioPlayer::open(const GameData& data, const std::string& gameFolder, std::string& error) {
    folder_ = gameFolder;
    for (int n = 14; n <= 18; ++n)
        if (n < int(data.sounds.size()) && !data.sounds[n].empty()) musicFile_[n] = findFile(gameFolder, baseName(data.sounds[n]));
    if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) { error = SDL_GetError(); return false; }
    SDL_AudioSpec want{};
    want.freq = 22050; want.format = AUDIO_S16SYS; want.channels = 2; want.samples = 1024;
    want.callback = &AudioPlayer::callback; want.userdata = this;
    dev_ = SDL_OpenAudioDevice(nullptr, 0, &want, &spec_, 0);
    if (!dev_) { error = SDL_GetError(); return false; }
    for (int n = 0; n < 21; ++n) {
        std::string name;
        SDL_RWops* rw = nullptr;
        if (n == 20) {                                                          // the EXE's WAVE resource 102
            auto it = data.exeWaves.find(102);
            if (it == data.exeWaves.end()) continue;
            rw = SDL_RWFromConstMem(it->second.data(), int(it->second.size()));
        }
        if (n < 14 && n < int(data.sounds.size())) name = baseName(data.sounds[n]);
        if (n == 19) name = "EEP.WAV";                                          // 1018:9718
        if (!rw) {
            if (name.empty()) continue;
            const std::string path = findFile(gameFolder, name);
            if (path.empty()) continue;
            rw = SDL_RWFromFile(path.c_str(), "rb");
        }
        SDL_AudioSpec ws; Uint8* buf = nullptr; Uint32 len = 0;
        if (!rw || !SDL_LoadWAV_RW(rw, 1, &ws, &buf, &len)) continue;
        SDL_AudioCVT cvt;
        if (SDL_BuildAudioCVT(&cvt, ws.format, ws.channels, ws.freq, AUDIO_S16SYS, 2, spec_.freq) < 0) { SDL_FreeWAV(buf); continue; }
        std::vector<Uint8> tmp(size_t(len) * size_t(std::max(1, cvt.len_mult)));
        std::memcpy(tmp.data(), buf, len);
        cvt.buf = tmp.data(); cvt.len = int(len);
        SDL_FreeWAV(buf);
        if (cvt.needed && SDL_ConvertAudio(&cvt) < 0) continue;
        const int bytes = cvt.needed ? cvt.len_cvt : int(len);
        waves_[n].samples.assign(reinterpret_cast<int16_t*>(tmp.data()), reinterpret_cast<int16_t*>(tmp.data()) + bytes / 2);
        ++wavesLoaded_;
    }
    SDL_PauseAudioDevice(dev_, 0);
    return true;
}

void AudioPlayer::close() {
    stopMusic();
    if (dev_) { SDL_CloseAudioDevice(dev_); dev_ = 0; }
}

bool AudioPlayer::musicAvailable() const {
#ifdef _WIN32
    for (int n = 14; n <= 18; ++n) if (!musicFile_[n].empty()) return true;
#endif
    return false;
}

void AudioPlayer::play(int n, bool soundOn, bool musicOn) {
    if (n < 0 || n > 20) return;
    if (n < 14 || n >= 19) {                                                    // a wave (1010:e4cc)
        if (!soundOn || !dev_ || waves_[n].samples.empty()) return;
        SDL_LockAudioDevice(dev_);
        Voice* v = &voices_[0];                                                 // the channel used longest ago
        for (Voice& c : voices_) if (c.used < v->used) v = &c;
        v->wave = &waves_[n]; v->pos = 0; v->used = ++counter_;
        SDL_UnlockAudioDevice(dev_);
        return;
    }
    if (!musicOn || musicFile_[n].empty()) return;                              // music (1010:e45a)
#ifdef _WIN32
    // The original opens every song at start-up and sends "play <alias> from 1".
    // Here a song is opened when it is needed and the one before is closed, as
    // today's MIDI device plays one sequence at a time.
    stopMusic();
    char cmd[600];
    std::snprintf(cmd, sizeof cmd, "open \"%s\" type sequencer alias %s", musicFile_[n].c_str(), kAlias[n - 14]);
    if (mciSendStringA(cmd, nullptr, 0, nullptr) != 0) return;
    std::snprintf(cmd, sizeof cmd, "play %s from 1", kAlias[n - 14]);
    mciSendStringA(cmd, nullptr, 0, nullptr);
    musicPlaying_ = n;
#endif
}

void AudioPlayer::stopMusic() {
#ifdef _WIN32
    if (musicPlaying_ >= 14) {
        char cmd[64];
        std::snprintf(cmd, sizeof cmd, "close %s", kAlias[musicPlaying_ - 14]);
        mciSendStringA(cmd, nullptr, 0, nullptr);
    }
#endif
    musicPlaying_ = -1;
}

void AudioPlayer::callback(void* user, Uint8* stream, int len) {
    static_cast<AudioPlayer*>(user)->mix(reinterpret_cast<int16_t*>(stream), len / 4);
}

void AudioPlayer::mix(int16_t* out, int frames) {
    const size_t n = size_t(frames) * 2;
    std::vector<int32_t> acc(n, 0);
    for (Voice& v : voices_) {
        if (!v.wave) continue;
        const auto& s = v.wave->samples;
        size_t i = 0;
        for (; i < n && v.pos < s.size(); ++i, ++v.pos) acc[i] += s[v.pos];
        if (v.pos >= s.size()) v.wave = nullptr;
    }
    for (size_t i = 0; i < n; ++i) out[i] = int16_t(std::clamp(acc[i] * volume_ / 100, -32768, 32767));
}

} // namespace da
