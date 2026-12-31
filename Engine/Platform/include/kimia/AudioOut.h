#pragma once

#include <kimia/Audio.h>
#include <kimia/Types.h>

#include <map>
#include <string>
#include <vector>

namespace kimia {

// Converts a decoded buffer to a device-ready interleaved f32 stream:
// linear resampling to `deviceRate` and channel remapping to
// `deviceChannels` (mono is duplicated into every output channel, an
// output of 2+ uses the first two input channels with missing ones
// filled from the last available, and mono output averages all input
// channels). Empty/invalid input or device parameters yield an empty
// stream. Pure function — the SDL-free core of AudioOut, unit-tested.
std::vector<f32> convertForDevice(const AudioBuffer& in, i32 deviceRate, i32 deviceChannels);

// Native speaker output for decoded AudioBuffers.
//
// The engine could decode and synthesize sound long before it could
// play any of it on the host machine: every cue went to the WebViewer
// server and out through a browser, so a desktop (--desktop) session
// was silent. AudioOut closes that hole with an SDL2 audio device
// (the same optional dependency as the window backend).
//
// Degradation is silent by design, mirroring the headless window:
// without SDL2 compiled in, or when no output device can be opened
// (CI, a server box), open() returns false and every play call is a
// no-op. available() reports which world the sink is in.
//
// The cue registry mirrors web::Server's registerSound/playSound so
// an app can feed both sinks from the same cue names and buffers.
class AudioOut {
 public:
  AudioOut() = default;
  ~AudioOut();
  AudioOut(const AudioOut&) = delete;
  AudioOut& operator=(const AudioOut&) = delete;

  // Opens the default output device (44100 Hz, stereo, f32). Failure
  // is reported in `error` and leaves the sink silent; it is never
  // fatal to the caller. Opening an already-open sink succeeds.
  bool open(std::string& error);
  void close();

  bool available() const { return deviceOpen_; }
  // Negotiated device format (the defaults before a successful open).
  i32 deviceRate() const { return rate_; }
  i32 deviceChannels() const { return channels_; }

  // Queues one buffer for playback (converted to the device format).
  // No-op when unavailable or the buffer is empty. If more than about
  // a second of audio is already queued the call is dropped instead
  // of piling latency onto a stuck device.
  void play(const AudioBuffer& buffer);

  // Named one-shot registry, mirroring the web server's sound API.
  void registerSound(const std::string& name, const AudioBuffer& buffer);
  void playCue(const std::string& name);
  usize registeredCues() const { return cues_.size(); }

 private:
  std::map<std::string, AudioBuffer> cues_;
  bool deviceOpen_ = false;
  i32 rate_ = 44100;
  i32 channels_ = 2;
  u32 deviceId_ = 0;  // SDL_AudioDeviceID (0 = none); SDL types stay out of the header
};

}  // namespace kimia
