// kimia_assets — KIMIA asset pipeline CLI.
//
// Converts/verifies game assets into engine formats:
//   .obj (+ .mtl) / .fbx  -> .kimiamesh (KIMIA mesh text v1; materials reported)
//   .png / .jpg/.jpeg     -> .kimiimage (info) + .kimi.png / .kimi.jpg (re-encoded)
//   .wav / .mp3 / .ogg / .flac -> .kimiaaudio (info) + .kimi.wav (16-bit PCM)
//
// Usage: kimia_assets [--quiet] <file> [<file> ...]
// Existing output files are never overwritten. Conflicting batch names retain
// the input extension (e.g. ball.wav.kimi.wav and ball.flac.kimi.wav).
// Exit code: 0 = everything converted, 1 = at least one failure.

#include <kimia/AssetPipeline.h>
#include <kimia/Audio.h>
#include <kimia/Image.h>
#include <kimia/Mesh.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <map>
#include <set>
#include <string>
#include <system_error>
#include <vector>

using kimia::f64;
using kimia::usize;

namespace {

using kimia::assets::AssetType;
using kimia::assets::detectType;

std::string replaceExtension(const std::string& path, const std::string& suffix) {
  const usize slash = path.find_last_of("/\\");
  const usize dotPos = path.find_last_of('.');
  if (dotPos == std::string::npos || (slash != std::string::npos && dotPos < slash)) return path + suffix;
  return path.substr(0, dotPos) + suffix;
}

std::string extensionOf(const std::string& path) {
  const usize slash = path.find_last_of("/\\");
  const usize dotPos = path.find_last_of('.');
  if (dotPos == std::string::npos || (slash != std::string::npos && dotPos < slash)) return "";
  std::string ext = path.substr(dotPos);
  for (char& c : ext) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return ext;
}

void printUsage() {
  std::printf(
      "kimia_assets - KIMIA asset pipeline\n"
      "\n"
      "Usage: kimia_assets [--quiet] <file> [<file> ...]\n"
      "\n"
      "Formats:\n"
      "  .obj (+.mtl) .fbx -> .kimiamesh  (KIMIA mesh text v1; materials reported)\n"
      "  .png .jpg .jpeg   -> .kimiimage  (info) + re-encoded .kimi.png / .kimi.jpg\n"
      "  .wav .mp3 .ogg .flac -> .kimiaaudio (info) + .kimi.wav (16-bit PCM)\n"
      "\n"
      "Existing outputs are never overwritten. For colliding input names the\n"
      "input extension is retained, e.g. ball.wav.kimi.wav. Outputs are staged\n"
      "first; a publish error can leave earlier newly-created files in place.\n"
      "FBX embedded textures may also be extracted beside the input file.\n"
      "\n"
      "  --skeleton <file.fbx> <out.json>\n"
      "      write the FBX skeleton (rest pose, bone for bone) and its clip\n"
      "      table as JSON, for character generators that must match a rig\n");
}

int convertMesh(const std::string& path, bool quiet, const std::vector<std::string>& outputs) {
  std::string error;
  std::optional<kimia::assets::MeshAsset> asset;
  std::string format;
  if (extensionOf(path) == ".obj") {
    asset = kimia::assets::loadOBJAsset(path, error);
    format = "obj";
  } else {
    asset = kimia::assets::loadFBXAsset(path, error);
    format = "fbx";
  }
  if (!asset.has_value()) {
    std::fprintf(stderr, "ERROR %s: %s\n", path.c_str(), error.c_str());
    return 1;
  }
  const kimia::MeshData& mesh = asset->mesh;
  if (!quiet) {
    std::printf("MESH %s : %s | %s | %llu verts | %llu triangles | %llu materials | %llu sub-meshes\n",
                path.c_str(), mesh.name.c_str(), format.c_str(),
                static_cast<unsigned long long>(mesh.vertexCount()),
                static_cast<unsigned long long>(mesh.triangleCount()),
                static_cast<unsigned long long>(asset->materials.size()),
                static_cast<unsigned long long>(asset->subMeshes.size()));
    for (const kimia::MaterialData& material : asset->materials) {
      std::printf("  material %s | color %.3f %.3f %.3f | texture %s\n", material.name.c_str(),
                  material.color.x, material.color.y, material.color.z,
                  material.texturePath.empty() ? "(none)" : material.texturePath.c_str());
    }
  }
  std::string text;
  if (!kimia::meshToText(mesh, text)) {
    std::fprintf(stderr, "ERROR %s: mesh failed validation\n", path.c_str());
    return 1;
  }
  const std::string& outPath = outputs.at(0);
  std::FILE* file = std::fopen(outPath.c_str(), "wb");
  if (file == nullptr) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", outPath.c_str());
    return 1;
  }
  const usize count = std::fwrite(text.data(), 1, text.size(), file);
  const int closed = std::fclose(file);
  if (count != text.size() || closed != 0) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", outPath.c_str());
    return 1;
  }
  return 0;
}

int convertImage(const std::string& path, bool quiet, const std::vector<std::string>& outputs) {
  std::string error;
  auto image = kimia::assets::loadImage(path, error);
  if (!image.has_value()) {
    std::fprintf(stderr, "ERROR %s: %s\n", path.c_str(), error.c_str());
    return 1;
  }
  if (!quiet) {
    std::printf("IMAGE %s : %dx%d | %d channels\n", path.c_str(), image->width, image->height,
                image->channels);
  }
  int failures = 0;
  const std::string& pngPath = outputs.at(0);
  if (!image->writePNG(pngPath)) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", pngPath.c_str());
    ++failures;
  }
  const std::string& jpgPath = outputs.at(1);
  if (!image->writeJPG(jpgPath, 92)) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", jpgPath.c_str());
    ++failures;
  }
  const std::string& infoPath = outputs.at(2);
  std::FILE* file = std::fopen(infoPath.c_str(), "wb");
  if (file == nullptr) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", infoPath.c_str());
    ++failures;
  } else {
    const int written = std::fprintf(file, "# KIMIA image v1\nwidth %d\nheight %d\nchannels %d\n", image->width, image->height,
                                     image->channels);
    const int closed = std::fclose(file);
    if (written < 0 || closed != 0) {
      std::fprintf(stderr, "ERROR: cannot write %s\n", infoPath.c_str());
      ++failures;
    }
  }
  return failures == 0 ? 0 : 1;
}

int convertAudio(const std::string& path, bool quiet, const std::vector<std::string>& outputs) {
  std::string error;
  auto audio = kimia::assets::loadAudio(path, error);
  if (!audio.has_value()) {
    std::fprintf(stderr, "ERROR %s: %s\n", path.c_str(), error.c_str());
    return 1;
  }
  if (!quiet) {
    std::printf("AUDIO %s : %d ch | %d Hz | %.3f s\n", path.c_str(), audio->channels, audio->sampleRate,
                audio->durationSeconds());
  }
  int failures = 0;
  const std::string& wavPath = outputs.at(0);
  if (!audio->writeWAV(wavPath)) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", wavPath.c_str());
    ++failures;
  }
  const std::string& infoPath = outputs.at(1);
  std::FILE* file = std::fopen(infoPath.c_str(), "wb");
  if (file == nullptr) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", infoPath.c_str());
    ++failures;
  } else {
    const int written = std::fprintf(file, "# KIMIA audio v1\nchannels %d\nsampleRate %d\nframes %llu\n", audio->channels,
                                     audio->sampleRate, static_cast<unsigned long long>(audio->frameCount));
    const int closed = std::fclose(file);
    if (written < 0 || closed != 0) {
      std::fprintf(stderr, "ERROR: cannot write %s\n", infoPath.c_str());
      ++failures;
    }
  }
  return failures == 0 ? 0 : 1;
}

}  // namespace

std::string skelNumber(f64 value) {
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%.6f", value);
  return buffer;
}

// Writes the skeleton and clip table of an FBX as JSON, so a character
// generator can rebuild the SAME rest pose bone for bone: retargeting copies
// the clip's local transforms onto same-named bones, and a generated
// character whose rest matches the clip's rest deforms exactly as authored.
int dumpSkeleton(const std::string& path, const std::string& outPath) {
  std::string error;
  const auto asset = kimia::assets::loadFBXSkinned(path, error);
  if (!asset.has_value()) {
    std::fprintf(stderr, "ERROR %s: %s\n", path.c_str(), error.c_str());
    return 1;
  }
  std::string out = "{\n  \"bones\": [\n";
  const auto& bones = asset->skinned.skeleton.bones;
  for (usize i = 0; i < bones.size(); ++i) {
    const kimia::Bone& bone = bones[i];
    out += "    {\"name\": \"" + bone.name + "\", \"parent\": " + std::to_string(bone.parent) +
           ", \"pos\": [" + skelNumber(bone.restPose.position.x) + ", " +
           skelNumber(bone.restPose.position.y) + ", " + skelNumber(bone.restPose.position.z) +
           "], \"rot\": [" + skelNumber(bone.restPose.rotation.x) + ", " +
           skelNumber(bone.restPose.rotation.y) + ", " + skelNumber(bone.restPose.rotation.z) + ", " +
           skelNumber(bone.restPose.rotation.w) + "]}";
    out += (i + 1U < bones.size()) ? ",\n" : "\n";
  }
  out += "  ],\n  \"clips\": [\n";
  for (usize i = 0; i < asset->clips.size(); ++i) {
    const kimia::AnimationClip& clip = asset->clips[i];
    out += "    {\"name\": \"" + clip.name + "\", \"duration\": " + skelNumber(clip.duration) +
           ", \"loop\": " + (clip.loop ? "true" : "false") + "}";
    out += (i + 1U < asset->clips.size()) ? ",\n" : "\n";
  }
  out += "  ]\n}\n";
  std::FILE* file = std::fopen(outPath.c_str(), "wb");
  if (file == nullptr) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", outPath.c_str());
    return 1;
  }
  const usize count = std::fwrite(out.data(), 1U, out.size(), file);
  const int closed = std::fclose(file);
  if (count != out.size() || closed != 0) {
    std::fprintf(stderr, "ERROR: cannot write %s\n", outPath.c_str());
    return 1;
  }
  std::printf("SKELETON %s : %llu bones | %llu clips\n", path.c_str(),
              static_cast<unsigned long long>(bones.size()),
              static_cast<unsigned long long>(asset->clips.size()));
  return 0;
}


namespace {
namespace fs = std::filesystem;

struct ConversionPlan {
  std::string input;
  AssetType type = AssetType::Mesh;
  std::vector<std::string> suffixes;
  std::vector<std::string> destinations;
};

bool pathKey(const std::string& input, std::string& out) {
  std::error_code error;
  const fs::path absolute = fs::absolute(fs::path(input), error);
  if (error) return false;
  const fs::path normalized = fs::weakly_canonical(absolute, error);
  if (error) return false;
  out = normalized.generic_string();
  return true;
}

std::vector<std::string> suffixesFor(AssetType type) {
  switch (type) {
    case AssetType::Mesh: return {".kimiamesh"};
    case AssetType::Image: return {".kimi.png", ".kimi.jpg", ".kimiimage"};
    case AssetType::Audio: return {".kimi.wav", ".kimiaaudio"};
    // The native text formats load directly at runtime; there is no cooked
    // form to convert them into, so they carry no output suffixes.
    case AssetType::Character:
    case AssetType::Animation: return {};
  }
  return {};
}

bool preflight(const std::vector<std::string>& inputs, std::vector<ConversionPlan>& plans) {
  std::set<std::string> inputKeys;
  for (const std::string& path : inputs) {
    std::error_code error;
    if (!fs::is_regular_file(path, error) || error) {
      std::fprintf(stderr, "ERROR: input is not a readable regular file: %s\n", path.c_str());
      return false;
    }
    std::string key;
    if (!pathKey(path, key) || !inputKeys.insert(key).second) {
      std::fprintf(stderr, "ERROR: duplicate or invalid input: %s\n", path.c_str());
      return false;
    }
    for (const ConversionPlan& previous : plans) {
      if (fs::equivalent(path, previous.input, error) && !error) {
        std::fprintf(stderr, "ERROR: duplicate input file: %s\n", path.c_str());
        return false;
      }
      if (error) {
        std::fprintf(stderr, "ERROR: cannot compare input files: %s\n", path.c_str());
        return false;
      }
    }
    const auto type = detectType(path);
    if (type.has_value() && (*type == AssetType::Character || *type == AssetType::Animation)) {
      std::fprintf(stderr,
                   "ERROR %s: '%s' is a native KIMIA text asset and loads directly — no conversion needed.\n",
                   path.c_str(), *type == AssetType::Character ? ".kchar" : ".kanim");
      return false;
    }
    if (!type.has_value()) {
      std::fprintf(stderr, "ERROR %s: unsupported format (use OBJ, FBX, PNG, JPG, WAV, MP3, OGG or FLAC)\n", path.c_str());
      if (extensionOf(path) == ".blend")
        std::fprintf(stderr, "Export .blend to OBJ or FBX before importing it.\n");
      return false;
    }
    ConversionPlan plan;
    plan.input = path;
    plan.type = *type;
    plan.suffixes = suffixesFor(*type);
    for (const std::string& suffix : plan.suffixes) plan.destinations.push_back(replaceExtension(path, suffix));
    plans.push_back(std::move(plan));
  }
  // Preserve legacy output names unless multiple inputs would collide. In
  // that case retain the complete source filename as the prefix. A legacy
  // output already occupied by a file or symlink is always an error.
  std::map<std::string, std::vector<usize>> destinationOwners;
  for (usize i = 0U; i < plans.size(); ++i) {
    for (const std::string& path : plans[i].destinations) {
      std::error_code error;
      const fs::file_status status = fs::symlink_status(path, error);
      if ((error && error != std::errc::no_such_file_or_directory) ||
          fs::exists(status) || fs::is_symlink(status)) {
        std::fprintf(stderr, "ERROR: output already exists or cannot be inspected: %s\n", path.c_str());
        return false;
      }
      std::string key;
      if (!pathKey(path, key)) return false;
      destinationOwners[key].push_back(i);
    }
  }
  std::set<usize> rename;
  for (const auto& entry : destinationOwners) {
    if (entry.second.size() > 1U)
      rename.insert(entry.second.begin(), entry.second.end());
  }
  for (usize index : rename) {
    ConversionPlan& plan = plans[index];
    plan.destinations.clear();
    for (const std::string& suffix : plan.suffixes) plan.destinations.push_back(plan.input + suffix);
  }
  std::set<std::string> outputKeys;
  for (const ConversionPlan& plan : plans) {
    for (const std::string& output : plan.destinations) {
      std::string key;
      if (!pathKey(output, key) || inputKeys.count(key) != 0U || !outputKeys.insert(key).second) {
        std::fprintf(stderr, "ERROR: output conflicts with an input or another output: %s\n", output.c_str());
        return false;
      }
      std::error_code error;
      const fs::file_status status = fs::symlink_status(output, error);
      if (error && error != std::errc::no_such_file_or_directory) {
        std::fprintf(stderr, "ERROR: cannot inspect output %s: %s\n", output.c_str(), error.message().c_str());
        return false;
      }
      if (fs::exists(status) || fs::is_symlink(status)) {
        std::fprintf(stderr, "ERROR: output already exists (will not overwrite): %s\n", output.c_str());
        return false;
      }
    }
  }
  return true;
}

class TemporaryDirectory {
 public:
  bool create() {
    std::error_code error;
    const fs::path root = fs::temp_directory_path(error);
    if (error) return false;
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    for (unsigned int attempt = 0U; attempt < 1000U; ++attempt) {
      const fs::path candidate = root / ("kimia-assets-" + std::to_string(stamp) + "-" + std::to_string(attempt));
      error.clear();
      if (fs::create_directory(candidate, error)) { path_ = candidate; return true; }
      if (error && error != std::errc::file_exists) return false;
    }
    return false;
  }
  ~TemporaryDirectory() {
    if (!path_.empty()) { std::error_code error; fs::remove_all(path_, error); }
  }
  const fs::path& path() const { return path_; }
 private:
  fs::path path_;
};

// Exclusive creation prevents an existing file, even one appearing after
// preflight, from being truncated. A publish error can leave earlier outputs
// in place; they are reported as written and are never deleted automatically.
bool publish(const std::string& staged, const std::string& output) {
  std::FILE* src = std::fopen(staged.c_str(), "rb");
  if (src == nullptr) { std::fprintf(stderr, "ERROR: cannot read staged output\n"); return false; }
  std::FILE* dst = std::fopen(output.c_str(), "wbx");
  if (dst == nullptr) {
    std::fclose(src);
    std::fprintf(stderr, "ERROR: cannot create output without overwriting: %s\n", output.c_str());
    return false;
  }
  bool ok = true;
  char buffer[16384];
  for (;;) {
    const usize n = std::fread(buffer, 1U, sizeof(buffer), src);
    if (n > 0U && std::fwrite(buffer, 1U, n, dst) != n) { ok = false; break; }
    if (n < sizeof(buffer)) { if (std::ferror(src) != 0) ok = false; break; }
  }
  if (std::fclose(src) != 0) ok = false;
  if (std::fclose(dst) != 0) ok = false;
  if (!ok) {
    std::remove(output.c_str());
    std::fprintf(stderr, "ERROR: failed while writing %s\n", output.c_str());
  }
  return ok;
}
}  // namespace

int main(int argc, char** argv) {
  std::vector<std::string> paths;
  bool quiet = false, skeleton = false;
  std::string skeletonInput, skeletonOutput;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help" || arg == "-h") { printUsage(); return 0; }
    if (arg == "--quiet" || arg == "-q") { quiet = true; continue; }
    if (arg == "--skeleton") {
      if (skeleton || i + 2 >= argc) { std::fprintf(stderr, "--skeleton needs <file.fbx> <out.json>\n"); return 1; }
      skeleton = true; skeletonInput = argv[++i]; skeletonOutput = argv[++i];
      continue;
    }
    if (arg.size() >= 2U && arg[0] == '-') { std::fprintf(stderr, "unknown option: %s\n", arg.c_str()); return 1; }
    paths.push_back(arg);
  }
  if (skeleton && !paths.empty()) { std::fprintf(stderr, "--skeleton cannot be combined with conversion inputs\n"); return 1; }
  if (!skeleton && paths.empty()) { printUsage(); return 1; }
  std::vector<ConversionPlan> plans;
  if (skeleton) {
    std::error_code error;
    if (!fs::is_regular_file(skeletonInput, error) || error || extensionOf(skeletonInput) != ".fbx") {
      std::fprintf(stderr, "ERROR: skeleton input must be an FBX file\n"); return 1;
    }
    std::string inKey, outKey;
    if (!pathKey(skeletonInput, inKey) || !pathKey(skeletonOutput, outKey) || inKey == outKey) {
      std::fprintf(stderr, "ERROR: skeleton output conflicts with input\n"); return 1;
    }
    const fs::file_status status = fs::symlink_status(skeletonOutput, error);
    if ((error && error != std::errc::no_such_file_or_directory) || fs::exists(status) || fs::is_symlink(status)) {
      std::fprintf(stderr, "ERROR: skeleton output already exists or cannot be inspected: %s\n", skeletonOutput.c_str()); return 1;
    }
  } else if (!preflight(paths, plans)) return 1;
  TemporaryDirectory temporary;
  if (!temporary.create()) { std::fprintf(stderr, "ERROR: cannot create temporary directory\n"); return 1; }
  if (skeleton) {
    const std::string staged = (temporary.path() / "skeleton.json").string();
    if (dumpSkeleton(skeletonInput, staged) != 0 || !publish(staged, skeletonOutput)) return 1;
    if (!quiet) std::printf("  -> wrote %s\n", skeletonOutput.c_str());
    return 0;
  }
  std::vector<std::pair<std::string,std::string>> outputs;
  for (usize i = 0U; i < plans.size(); ++i) {
    const ConversionPlan& plan = plans[i];
    std::vector<std::string> staged;
    for (usize j = 0U; j < plan.destinations.size(); ++j) {
      const std::string tmp = (temporary.path() / (std::to_string(i) + "-" + std::to_string(j))).string();
      staged.push_back(tmp);
      outputs.emplace_back(tmp, plan.destinations[j]);
    }
    int result = 1;
    switch (plan.type) {
      case AssetType::Mesh: result = convertMesh(plan.input, quiet, staged); break;
      case AssetType::Image: result = convertImage(plan.input, quiet, staged); break;
      case AssetType::Audio: result = convertAudio(plan.input, quiet, staged); break;
      // Unreachable: preflight rejects the native text formats above.
      case AssetType::Character:
      case AssetType::Animation: result = 1; break;
    }
    if (result != 0) return 1;
  }
  for (const auto& output : outputs) {
    if (!publish(output.first, output.second)) return 1;
    if (!quiet) std::printf("  -> wrote %s\n", output.second.c_str());
  }
  return 0;
}
