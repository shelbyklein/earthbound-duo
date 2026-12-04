#pragma once
// Launcher art made from the player's own copy of the game: the title sequence, played by a
// separate emulator from power-on (nothing pressed, so it plays the same way every time),
// becomes an animated hero (the town under attack) and an animated logo (the name coming
// together), as GIFs a launcher such as Cocoon can be given, and the title theme as a
// jingle. Nothing of the game ships with the app: these are made on the device from the ROM
// the player supplied.
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace ebt {
namespace launcher_art {

// Plays the game from power-on with no input. Calls f(frame, pixels) after each frame with
// the picture as (256 + 2 * wide) x 224 0x00RRGGBB (wide: extra columns each side, as the
// widescreen view shows, up to 96); stops when f returns false or after maxFrames.
// False if the ROM would not load.
bool boot(const std::vector<uint8_t>& rom, int maxFrames, const std::function<bool(int, const uint32_t*)>& f,
          int wide = 0);

// The same, for the sound: f(frame, kAudioPerFrame stereo samples at kAudioRate).
constexpr int kAudioRate = 48000, kAudioPerFrame = kAudioRate / 60;
bool listen(const std::vector<uint8_t>& rom, int maxFrames, const std::function<bool(int, const int16_t*)>& f);
// 16-bit stereo WAV at kAudioRate.
bool writeWav(const std::string& path, const std::vector<int16_t>& stereo);

// Makes hero.gif (wide, 1792 x 616), hero-bottom.gif (the whole picture at 1240 x 1080, the
// Thor's lower screen), logo.gif (the name centred) and jingle.wav (the title theme) in dir. progress (0..100) is
// updated as it goes, and the work stops early (returning false) once cancel is set. Files are written under temporary names
// and renamed when complete, so a half-made file is never left behind.
bool make(const std::vector<uint8_t>& rom, const std::string& dir, std::atomic<int>* progress = nullptr,
          const std::atomic<bool>* cancel = nullptr);

// A GIF from frames of 0x00RRGGBB pixels (w x h each), drawn scale times larger. Pixels equal
// to `transparent` (when >= 0) are see-through. delayCs: hundredths of a second per frame.
// Writes only what changed from one frame to the next. False if the file could not be written.
bool writeGif(const std::string& path, const std::vector<std::vector<uint32_t>>& frames, int w, int h,
              int scale, int delayCs, int64_t transparent = -1);

}  // namespace launcher_art
}  // namespace ebt
