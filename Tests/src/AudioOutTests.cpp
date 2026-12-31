// AudioOut (stage 52): the pure conversion core and the silent
// degradation contract. The SDL device itself needs audio hardware
// and is deliberately not exercised here — the web path already
// proved the buffers; this suite proves what the native sink does
// to them (resample/remap) and that a box with no device stays safe.
#include <kimia/Audio.h>
#include <kimia/AudioOut.h>
#include <kimia/GameplayEvents.h>
#include <kimia_test.h>

#include <cmath>
#include <string>
#include <utility>
#include <vector>

namespace {

using kimia::f32;
using kimia::i32;
using kimia::usize;

kimia::AudioBuffer makeBuffer(i32 channels, i32 rate, std::vector<f32> samples) {
  kimia::AudioBuffer buffer;
  buffer.channels = channels;
  buffer.sampleRate = rate;
  buffer.frameCount = channels > 0 ? samples.size() / static_cast<usize>(channels) : 0U;
  buffer.samples = std::move(samples);
  return buffer;
}

bool nearF(kimia::f32 a, kimia::f32 b) { return std::abs(a - b) <= 1e-6F; }

}  // namespace

KIMIA_TEST(audio_out_convert_identity_passthrough) {
  const kimia::AudioBuffer in = makeBuffer(2, 44100, {0.5F, -0.5F, 0.25F, -0.25F});
  const std::vector<kimia::f32> out = kimia::convertForDevice(in, 44100, 2);
  KIMIA_REQUIRE(out.size() == in.samples.size());
  for (usize i = 0; i < out.size(); ++i) KIMIA_REQUIRE(nearF(out[i], in.samples[i]));
}

KIMIA_TEST(audio_out_convert_mono_duplicates_to_stereo) {
  const kimia::AudioBuffer in = makeBuffer(1, 22050, {0.4F, -0.2F});
  const std::vector<kimia::f32> out = kimia::convertForDevice(in, 22050, 2);
  KIMIA_REQUIRE(out.size() == 4U);
  KIMIA_REQUIRE(nearF(out[0], 0.4F) && nearF(out[1], 0.4F));
  KIMIA_REQUIRE(nearF(out[2], -0.2F) && nearF(out[3], -0.2F));
}

KIMIA_TEST(audio_out_convert_stereo_averages_to_mono) {
  const kimia::AudioBuffer in = makeBuffer(2, 44100, {1.0F, 0.0F, 0.5F, -0.5F});
  const std::vector<kimia::f32> out = kimia::convertForDevice(in, 44100, 1);
  KIMIA_REQUIRE(out.size() == 2U);
  KIMIA_REQUIRE(nearF(out[0], 0.5F));
  KIMIA_REQUIRE(nearF(out[1], 0.0F));
}

KIMIA_TEST(audio_out_convert_resamples_linearly) {
  // A 0..1 ramp at 8000 Hz becomes 16 frames at 16000 Hz: endpoints
  // exact, midpoint the linear blend (pos 7.5 -> mean of frames 7,8).
  std::vector<kimia::f32> ramp;
  for (i32 i = 0; i < 8; ++i) ramp.push_back(static_cast<kimia::f32>(i) / 7.0F);
  const kimia::AudioBuffer in = makeBuffer(1, 8000, ramp);
  const std::vector<kimia::f32> up = kimia::convertForDevice(in, 16000, 1);
  KIMIA_REQUIRE(up.size() == 16U);
  KIMIA_REQUIRE(nearF(up.front(), 0.0F));
  KIMIA_REQUIRE(nearF(up.back(), 1.0F));
  KIMIA_REQUIRE(nearF(up[15], 1.0F));
  KIMIA_REQUIRE(nearF(up[14], 1.0F));
  // pos(7) = 3.5 -> mean of frames 3 and 4 = 0.5; pos(8) = 4 purely in[4].
  KIMIA_REQUIRE(nearF(up[7], 0.5F));
  KIMIA_REQUIRE(nearF(up[8], 4.0F / 7.0F));
  // Downsampling keeps every second frame.
  const std::vector<kimia::f32> down = kimia::convertForDevice(in, 4000, 1);
  KIMIA_REQUIRE(down.size() == 4U);
  KIMIA_REQUIRE(nearF(down[0], 0.0F) && nearF(down[1], 2.0F / 7.0F));
  KIMIA_REQUIRE(nearF(down[3], 6.0F / 7.0F));
}

KIMIA_TEST(audio_out_convert_rejects_invalid_input) {
  KIMIA_REQUIRE(kimia::convertForDevice(kimia::AudioBuffer{}, 44100, 2).empty());
  const kimia::AudioBuffer tone = kimia::AudioBuffer::tone(440.0, 0.05, 0.5, 0.0, 8000);
  KIMIA_REQUIRE(kimia::convertForDevice(tone, 0, 2).empty());
  KIMIA_REQUIRE(kimia::convertForDevice(tone, 44100, 0).empty());
  KIMIA_REQUIRE(kimia::convertForDevice(tone, -44100, 2).empty());
  kimia::AudioBuffer noFrames = makeBuffer(1, 8000, {0.5F});
  noFrames.frameCount = 0U;
  KIMIA_REQUIRE(kimia::convertForDevice(noFrames, 44100, 2).empty());
}

KIMIA_TEST(audio_out_sink_degrades_silently_without_a_device) {
  // No SDL2 (gate build) or no audio hardware: open() fails softly,
  // available() says so, and every play path is a safe no-op. On a
  // box WITH a device the same calls must succeed consistently.
  kimia::AudioOut out;
  std::string error;
  const bool opened = out.open(error);
  if (opened) {
    KIMIA_REQUIRE(out.available());
  } else {
    KIMIA_REQUIRE(!out.available());
    KIMIA_REQUIRE(!error.empty());
  }
  const kimia::AudioBuffer tone = kimia::AudioBuffer::tone(440.0, 0.05, 0.5, 0.0, 8000);
  out.registerSound("tone", tone);
  KIMIA_REQUIRE(out.registeredCues() == 1U);
  out.registerSound("", tone);                       // unnamed cues are not registered
  out.registerSound("empty", kimia::AudioBuffer{});  // neither are empty buffers
  KIMIA_REQUIRE(out.registeredCues() == 1U);
  out.playCue("tone");
  out.playCue("never-registered");
  out.play(tone);
  out.play(kimia::AudioBuffer{});
  out.close();
  KIMIA_REQUIRE(!out.available());
  out.playCue("tone");  // still safe after close
}

KIMIA_TEST(audio_out_gameplay_bank_buffers_match_the_wav_bank) {
  // One synthesis list feeds both sinks (stage 52): the native
  // buffers and the web WAV bank must carry the same cue names in
  // the same order, every buffer real audio, every WAV a RIFF.
  const auto buffers = kimia::gameplaySoundBuffers();
  const auto bank = kimia::gameplaySoundBank();
  KIMIA_REQUIRE(!buffers.empty());
  KIMIA_REQUIRE(buffers.size() == bank.size());
  for (usize i = 0; i < buffers.size(); ++i) {
    KIMIA_REQUIRE(buffers[i].first == bank[i].first);
    KIMIA_REQUIRE(!buffers[i].second.isEmpty());
    KIMIA_REQUIRE(bank[i].second.size() > 44U);
    KIMIA_REQUIRE(std::string(bank[i].second.begin(), bank[i].second.begin() + 4) == "RIFF");
  }
  // And a bank buffer converts cleanly for the native device format.
  const std::vector<kimia::f32> converted =
      kimia::convertForDevice(buffers.front().second, 44100, 2);
  KIMIA_REQUIRE(!converted.empty());
}
