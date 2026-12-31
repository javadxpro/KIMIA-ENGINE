#include <kimia/AudioOut.h>

#include <algorithm>
#include <cmath>

#ifdef KIMIA_HAS_SDL2
#include <SDL.h>
#endif

namespace kimia {

std::vector<f32> convertForDevice(const AudioBuffer& in, i32 deviceRate, i32 deviceChannels) {
  std::vector<f32> out;
  if (in.isEmpty() || in.frameCount == 0U || deviceRate <= 0 || deviceChannels <= 0) return out;
  const f64 ratio = static_cast<f64>(in.sampleRate) / static_cast<f64>(deviceRate);
  const auto outFrames = static_cast<usize>(
      std::max(1.0, std::round(static_cast<f64>(in.frameCount) / ratio)));
  out.reserve(outFrames * static_cast<usize>(deviceChannels));
  const i32 inCh = in.channels;
  const auto frameAt = [&](usize frame, i32 channel) -> f32 {
    const usize index = frame * static_cast<usize>(inCh) + static_cast<usize>(channel);
    return index < in.samples.size() ? in.samples[index] : 0.0F;
  };
  for (usize i = 0; i < outFrames; ++i) {
    const f64 pos = static_cast<f64>(i) * ratio;
    const usize base = static_cast<usize>(pos);
    const usize next = std::min(base + 1U, static_cast<usize>(in.frameCount - 1U));
    const f32 frac = static_cast<f32>(pos - static_cast<f64>(base));
    if (deviceChannels == 1) {
      // Mono output: average every input channel of the two frames.
      f32 a = 0.0F;
      f32 b = 0.0F;
      for (i32 c = 0; c < inCh; ++c) {
        a += frameAt(base, c);
        b += frameAt(next, c);
      }
      const f32 inv = 1.0F / static_cast<f32>(inCh);
      out.push_back((a + (b - a) * frac) * inv);
    } else {
      for (i32 c = 0; c < deviceChannels; ++c) {
        // Missing channels take the last available one (mono fills
        // both sides); channels past the second are ignored for
        // stereo-class devices.
        const i32 src = std::min(c, inCh - 1);
        const f32 a = frameAt(base, src);
        const f32 b = frameAt(next, src);
        out.push_back(a + (b - a) * frac);
      }
    }
  }
  return out;
}

AudioOut::~AudioOut() { close(); }

bool AudioOut::open(std::string& error) {
  if (deviceOpen_) return true;
#ifdef KIMIA_HAS_SDL2
  // Refcounted and independent of the window's VIDEO init, so audio
  // works headless too (an editor host with no display still hears cues).
  if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
    error = std::string("SDL audio init failed: ") + SDL_GetError();
    return false;
  }
  SDL_AudioSpec want{};
  want.freq = 44100;
  want.format = AUDIO_F32SYS;
  want.channels = 2;
  want.samples = 1024;
  SDL_AudioSpec got{};
  const SDL_AudioDeviceID id = SDL_OpenAudioDevice(
      nullptr, 0, &want, &got, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE | SDL_AUDIO_ALLOW_CHANNELS_CHANGE);
  if (id == 0) {
    error = std::string("SDL audio device open failed: ") + SDL_GetError();
    SDL_QuitSubSystem(SDL_INIT_AUDIO);
    return false;
  }
  deviceId_ = static_cast<u32>(id);
  rate_ = got.freq;
  channels_ = got.channels;
  deviceOpen_ = true;
  SDL_PauseAudioDevice(id, 0);
  return true;
#else
  error = "native audio output needs SDL2 (KIMIA_HAS_SDL2 is off); sink stays silent";
  return false;
#endif
}

void AudioOut::close() {
  if (!deviceOpen_) return;
#ifdef KIMIA_HAS_SDL2
  SDL_CloseAudioDevice(static_cast<SDL_AudioDeviceID>(deviceId_));
  SDL_QuitSubSystem(SDL_INIT_AUDIO);
#endif
  deviceId_ = 0;
  deviceOpen_ = false;
  rate_ = 44100;
  channels_ = 2;
}

void AudioOut::play(const AudioBuffer& buffer) {
  if (!deviceOpen_ || buffer.isEmpty()) return;
#ifdef KIMIA_HAS_SDL2
  const std::vector<f32> converted = convertForDevice(buffer, rate_, channels_);
  if (converted.empty()) return;
  const auto device = static_cast<SDL_AudioDeviceID>(deviceId_);
  // Bound latency: a second of queued audio is already a backlog;
  // dropping the newest one-shot beats playing it a second late.
  const Uint32 queuedLimit = static_cast<Uint32>(rate_) * static_cast<Uint32>(channels_) *
                             static_cast<Uint32>(sizeof(f32));
  if (SDL_GetQueuedAudioSize(device) > queuedLimit) return;
  SDL_QueueAudio(device, converted.data(),
                 static_cast<Uint32>(converted.size() * sizeof(f32)));
#endif
}

void AudioOut::registerSound(const std::string& name, const AudioBuffer& buffer) {
  if (!name.empty() && !buffer.isEmpty()) cues_[name] = buffer;
}

void AudioOut::playCue(const std::string& name) {
  const auto found = cues_.find(name);
  if (found != cues_.end()) play(found->second);
}

}  // namespace kimia
