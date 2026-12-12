// DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
//
// Plays the original's sounds (1010:e43c) from the player's game folder:
//   0-13  the DAW's wave files (SCHWING.WAV ... ARROW.WAV), by file name
//   19    EEP.WAV (named in the executable, 1018:9718)
//   14-18 music: FLOURISH, THEME, DEFEAT, VICTORY (the DAW's MIDI names) and
//         EERIE, which the DAW never names, so it stays silent as in the original
// Waves go through a small mixer of 8 channels, each new sound taking the channel
// used longest ago (WaveMix's least-recently-used flag, as the original plays them).
// Music goes through Windows' MCI sequencer (mciSendString, as the original); on
// other systems it is silent.
#pragma once
#include <SDL.h>
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include "daw.h"

namespace da {

class AudioPlayer {
public:
    ~AudioPlayer();
    // Opens the sound device and loads the waves; false (with a reason) if there
    // is no sound device. Missing files are just silent.
    bool open(const GameData& data, const std::string& gameFolder, std::string& error);
    void close();
    // Sound n as the original's 1010:e43c plays it: waves when sound is on,
    // music when music is on.
    void play(int n, bool soundOn, bool musicOn);
    void stopMusic();
    int musicPlaying() const { return musicPlaying_; }
    void setVolume(int percent) { volume_ = percent < 0 ? 0 : percent > 100 ? 100 : percent; }   // the sound effects   // the tune last started, -1 for none
    int wavesLoaded() const { return wavesLoaded_; }
    bool musicAvailable() const;

private:
    struct Wave { std::vector<int16_t> samples; };           // device format: stereo S16
    struct Voice { const Wave* wave = nullptr; size_t pos = 0; uint64_t used = 0; };
    static void callback(void* user, Uint8* stream, int len);
    void mix(int16_t* out, int frames);

    SDL_AudioDeviceID dev_ = 0;
    SDL_AudioSpec spec_{};
    std::array<Wave, 21> waves_{};
    std::array<Voice, 8> voices_{};
    uint64_t counter_ = 0;
    int wavesLoaded_ = 0;
    std::string folder_;
    std::array<std::string, 20> musicFile_{};
    int musicPlaying_ = -1;
    int volume_ = 100;
};

} // namespace da
