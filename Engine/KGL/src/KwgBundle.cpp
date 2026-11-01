#include <kimia/KwgBundle.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

namespace kimia::kgl {

namespace {

constexpr std::array<char, 64> kBase64Alphabet = {
    'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V',
    'W', 'X', 'Y', 'Z', 'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r',
    's', 't', 'u', 'v', 'w', 'x', 'y', 'z', '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '+', '/'};

// -1 for anything outside the table, -2 for '=' (padding is only legal at the
// tail, which the caller checks by position).
inline int base64Value(char value) {
  if (value >= 'A' && value <= 'Z') return value - 'A';
  if (value >= 'a' && value <= 'z') return 26 + (value - 'a');
  if (value >= '0' && value <= '9') return 52 + (value - '0');
  if (value == '+') return 62;
  if (value == '/') return 63;
  if (value == '=') return -2;
  return -1;
}

bool isAbiName(std::string_view name) {
  for (const char* entry : kKwgRequiredExports) {
    if (name == entry) return true;
  }
  for (const char* entry : kKwgOptionalExports) {
    if (name == entry) return true;
  }
  return false;
}

void replaceAll(std::string& text, std::string_view token, std::string_view value) {
  usize from = 0U;
  while (true) {
    const usize found = text.find(token, from);
    if (found == std::string::npos) return;
    text.replace(found, token.size(), value);
    from = found + value.size();
  }
}

Diagnostic atLine(std::string_view source, std::string message) {
  Diagnostic diagnostic;
  diagnostic.source = std::string(source);
  diagnostic.message = std::move(message);
  return diagnostic;
}

// Reads one LEB128 unsigned value. `position` advances only on success, so a
// caller can report where the truncated encoding started.
bool readLeb128(const std::vector<u8>& bytes, usize& position, usize limit, u64& out) {
  u64 result = 0ULL;
  u32 shift = 0U;
  while (position < limit) {
    const u8 byte = bytes[position++];
    result |= static_cast<u64>(byte & 0x7FU) << shift;
    if ((byte & 0x80U) == 0U) {
      // A 64-bit index with a 65th bit set is a malformed module, not a big one.
      if (shift > 63U) return false;
      out = result;
      return true;
    }
    shift += 7U;
    if (shift > 63U) return false;
  }
  return false;  // ran out of bytes mid-encoding
}

// The token the shell marks the payload with; verify looks for the same pair.
constexpr std::string_view kPayloadOpen = "<script id=\"kwg-module\" type=\"text/plain\">";
constexpr std::string_view kPayloadClose = "</script>";

}  // namespace

std::string base64Encode(const std::vector<u8>& bytes) {
  std::string out;
  out.reserve(((bytes.size() + 2U) / 3U) * 4U);
  usize i = 0U;
  while (i + 3U <= bytes.size()) {
    const u32 triple = (static_cast<u32>(bytes[i]) << 16U) | (static_cast<u32>(bytes[i + 1U]) << 8U) |
                       static_cast<u32>(bytes[i + 2U]);
    out.push_back(kBase64Alphabet[(triple >> 18U) & 0x3FU]);
    out.push_back(kBase64Alphabet[(triple >> 12U) & 0x3FU]);
    out.push_back(kBase64Alphabet[(triple >> 6U) & 0x3FU]);
    out.push_back(kBase64Alphabet[triple & 0x3FU]);
    i += 3U;
  }
  const usize remaining = bytes.size() - i;
  if (remaining == 1U) {
    const u32 value = static_cast<u32>(bytes[i]) << 16U;
    out.push_back(kBase64Alphabet[(value >> 18U) & 0x3FU]);
    out.push_back(kBase64Alphabet[(value >> 12U) & 0x3FU]);
    out.push_back('=');
    out.push_back('=');
  } else if (remaining == 2U) {
    const u32 value = (static_cast<u32>(bytes[i]) << 16U) | (static_cast<u32>(bytes[i + 1U]) << 8U);
    out.push_back(kBase64Alphabet[(value >> 18U) & 0x3FU]);
    out.push_back(kBase64Alphabet[(value >> 12U) & 0x3FU]);
    out.push_back(kBase64Alphabet[(value >> 6U) & 0x3FU]);
    out.push_back('=');
  }
  return out;
}

bool base64Decode(std::string_view text, std::vector<u8>& out, Diagnostic& error) {
  out.clear();
  out.reserve((text.size() / 4U) * 3U + 3U);

  usize i = 0U;
  u32 accumulator = 0U;
  u32 bits = 0U;
  usize padding = 0U;
  while (i < text.size()) {
    const char ch = text[i++];
    if (ch == '\n' || ch == '\r' || ch == ' ' || ch == '\t') continue;  // a wrapped payload is still one payload
    const int value = base64Value(ch);
    if (value == -2) {
      ++padding;
      if (padding > 2U) {
        error = atLine("base64", "padding run longer than two characters at byte " + std::to_string(i - 1U));
        return false;
      }
      continue;
    }
    if (value < 0) {
      error = atLine("base64", "character outside the base64 alphabet at byte " + std::to_string(i - 1U));
      return false;
    }
    if (padding != 0U) {
      error = atLine("base64", "data after padding at byte " + std::to_string(i - 1U));
      return false;
    }
    accumulator = (accumulator << 6U) | static_cast<u32>(value);
    bits += 6U;
    if (bits >= 8U) {
      bits -= 8U;
      out.push_back(static_cast<u8>((accumulator >> bits) & 0xFFU));
    }
  }
  // Leftover bits that are not all zero would be a corrupted final character.
  if (bits != 0U && ((accumulator & ((1U << bits) - 1U)) != 0U)) {
    error = atLine("base64", "non-zero trailing bits in the final quantum");
    return false;
  }
  return true;
}

std::string escapeHtml(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    switch (ch) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out.push_back(ch); break;
    }
  }
  return out;
}

bool readWasmExports(const std::vector<u8>& bytes, std::vector<KwgExport>& out, Diagnostic& error) {
  out.clear();
  static const u8 kMagic[4] = {0x00U, 'a', 's', 'm'};
  if (bytes.size() < 8U) {
    error = atLine("wasm", "module shorter than its 8-byte header");
    return false;
  }
  if (!std::equal(kMagic, kMagic + 4, bytes.begin())) {
    error = atLine("wasm", "magic is not \\0asm — is this a wasm module and not text?");
    return false;
  }
  // Spec version 1, little-endian. Anything else is refused rather than parsed
  // with a guess: the module was produced by a linker the owner ran locally, so
  // an unexpected version means the toolchain and the engine disagree, and that
  // is worth a loud failure.
  const u32 version = static_cast<u32>(bytes[4U]) | (static_cast<u32>(bytes[5U]) << 8U) |
                      (static_cast<u32>(bytes[6U]) << 16U) | (static_cast<u32>(bytes[7U]) << 24U);
  if (version != 1U) {
    error = atLine("wasm", "unsupported wasm version " + std::to_string(version) + " (this reader knows 1)");
    return false;
  }

  usize position = 8U;
  bool sawExports = false;
  while (position < bytes.size()) {
    const u8 sectionId = bytes[position++];
    u64 sectionSize = 0ULL;
    if (!readLeb128(bytes, position, bytes.size(), sectionSize) || sectionSize > bytes.size() - position) {
      error = atLine("wasm", "section " + std::to_string(sectionId) + " at byte " + std::to_string(position - 1U) +
                                 " claims a size that runs past the end of the module");
      return false;
    }
    const usize bodyStart = position;
    const usize bodyEnd = bodyStart + static_cast<usize>(sectionSize);
    position = bodyEnd;

    if (sectionId != 7U) continue;  // Export is the only section this check reads
    sawExports = true;

    usize cursor = bodyStart;
    u64 count = 0ULL;
    if (!readLeb128(bytes, cursor, bodyEnd, count) || count > bodyEnd - cursor) {
      error = atLine("wasm", "export count at byte " + std::to_string(bodyStart) + " is not a sane vec");
      return false;
    }
    for (u64 index = 0ULL; index < count; ++index) {
      u64 nameLength = 0ULL;
      if (!readLeb128(bytes, cursor, bodyEnd, nameLength) || nameLength > bodyEnd - cursor) {
        error = atLine("wasm", "export name length at byte " + std::to_string(cursor) + " runs past the section");
        return false;
      }
      const auto from = static_cast<std::ptrdiff_t>(cursor);
      const auto to = static_cast<std::ptrdiff_t>(cursor + nameLength);
      std::string name(bytes.begin() + from, bytes.begin() + to);
      cursor += static_cast<usize>(nameLength);
      // A well-formed entry needs a kind byte and at least one index byte. Not
      // five: the LEB128 index of export 0 is ONE byte, and reserving the worst
      // case rejected every real module whose last export sat at the section's
      // tail — which is what the first run of this reader did, to a fixture it
      // had generated itself.
      if (cursor + 2U > bodyEnd) {
        error = atLine("wasm", "export \"" + name + "\" is truncated before its kind and index");
        return false;
      }
      KwgExport entry;
      entry.name = std::move(name);
      entry.kind = bytes[cursor++];
      u64 exportIndex = 0ULL;
      if (!readLeb128(bytes, cursor, bodyEnd, exportIndex)) {
        error = atLine("wasm", "export \"" + entry.name + "\" has a malformed index");
        return false;
      }
      out.push_back(std::move(entry));
    }
  }

  if (!sawExports) {
    error = atLine("wasm", "module has no Export section — it exports nothing, so a page cannot call it");
    return false;
  }
  return true;
}

std::vector<std::string> missingKwgExports(const std::vector<KwgExport>& exports) {
  std::vector<std::string> missing;
  for (const char* required : kKwgRequiredExports) {
    const bool present =
        std::any_of(exports.begin(), exports.end(), [required](const KwgExport& entry) { return entry.name == required; });
    if (!present) missing.emplace_back(required);
  }
  return missing;
}

bool bundleProject(const GameProject& project, std::string_view sourceName, std::string_view shellTemplate,
                   const std::vector<u8>& moduleBytes, const BundleOptions& options, BundleResult& out) {
  out = BundleResult{};

  if (project.target != "web") {
    out.diagnostics.push_back(
        atLine(sourceName, "KWG builds need `target web`, this project says `" + project.target + "`"));
    return false;
  }
  if (shellTemplate.empty()) {
    out.diagnostics.push_back(atLine(sourceName, "empty shell template: nothing to bundle into"));
    return false;
  }

  std::vector<KwgExport> exports;
  Diagnostic parseError;
  if (!readWasmExports(moduleBytes, exports, parseError)) {
    parseError.source = std::string(sourceName);
    out.diagnostics.push_back(parseError);
    return false;
  }
  out.missingExports = missingKwgExports(exports);
  if (!out.missingExports.empty()) {
    std::string list;
    for (const std::string& name : out.missingExports) {
      if (!list.empty()) list += ", ";
      list += name;
    }
    out.diagnostics.push_back(atLine(sourceName,
                                     "module does not export the KWG ABI: " + list +
                                         " — the page would boot and sit there, so the build stops here"));
    return false;
  }

  const std::string payload = options.inlineModule ? base64Encode(moduleBytes) : std::string();
  const std::string view = options.viewWidth > 0 && options.viewHeight > 0
                                ? std::to_string(options.viewWidth) + ", " + std::to_string(options.viewHeight)
                                : std::string();

  std::string page(shellTemplate);
  replaceAll(page, "@KWG.TITLE@", escapeHtml(project.title));
  replaceAll(page, "@KWG.GAME@", escapeHtml(project.id));
  replaceAll(page, "@KWG.WORLD@", escapeHtml(project.world));
  replaceAll(page, "@KWG.WASM_B64@", payload);
  replaceAll(page, "@KWG.WASM_URL@", options.inlineModule ? std::string() : escapeHtml(options.moduleUrl));
  replaceAll(page, "@KWG.VIEW@", view);

  // A page that still carries a token means the shell and the bundler disagree
  // about the template. Catching it here beats shipping a page whose script reads
  // the literal text "@KWG.WASM_B64@" as its module.
  const usize leftover = page.find("@KWG.");
  if (leftover != std::string::npos) {
    const usize end = page.find('@', leftover + 5U);
    out.diagnostics.push_back(atLine(sourceName,
                                     "shell template left a token unreplaced: " +
                                         page.substr(leftover, end == std::string::npos ? 8U : end - leftover + 1U)));
    return false;
  }

  out.html = std::move(page);
  out.moduleBytes = moduleBytes.size();
  out.pageBytes = out.html.size();
  return out.ok();
}

bool verifyBundle(std::string_view page, const std::vector<u8>& moduleBytes, std::vector<Diagnostic>& diagnostics) {
  const usize start = page.find(kPayloadOpen);
  if (start == std::string::npos) {
    diagnostics.push_back(atLine("bundle", "page carries no embedded module (was it built without --inline?)"));
    return false;
  }
  const usize payloadStart = start + kPayloadOpen.size();
  const usize payloadEnd = page.find(kPayloadClose, payloadStart);
  if (payloadEnd == std::string::npos) {
    diagnostics.push_back(atLine("bundle", "embedded module is not closed with </script>"));
    return false;
  }

  std::vector<u8> decoded;
  Diagnostic decodeError;
  if (!base64Decode(page.substr(payloadStart, payloadEnd - payloadStart), decoded, decodeError)) {
    decodeError.source = "bundle";
    diagnostics.push_back(decodeError);
    return false;
  }
  if (decoded.size() != moduleBytes.size() || !std::equal(moduleBytes.begin(), moduleBytes.end(), decoded.begin())) {
    diagnostics.push_back(atLine("bundle", "embedded module is " + std::to_string(decoded.size()) +
                                          " bytes and the source module is " + std::to_string(moduleBytes.size()) +
                                          " — the payload did not survive the round trip"));
    return false;
  }

  // Every kwg_* identifier the page mentions must be an ABI name. The check is
  // textual on purpose: the alternative is running a JS parser inside the engine,
  // and the invariant it protects ("the glue calls nothing unspecified") does
  // not need one.
  usize cursor = 0U;
  while (true) {
    const usize found = page.find("kwg_", cursor);
    if (found == std::string::npos) break;
    usize end = found;
    while (end < page.size() &&
           ((page[end] >= 'a' && page[end] <= 'z') || (page[end] >= '0' && page[end] <= '9') || page[end] == '_')) {
      ++end;
    }
    const std::string_view name = page.substr(found, end - found);
    // The element id and the CSS selector are the page's own names, not calls.
    const bool isAnchor = found >= 1U && (page[found - 1U] == '#' || page[found - 1U] == '"');
    if (!isAnchor && !isAbiName(name)) {
      diagnostics.push_back(atLine("bundle",
                                   "page references " + std::string(name) + ", which the KWG ABI does not define"));
      return false;
    }
    cursor = end;
  }
  return diagnostics.empty();
}

}  // namespace kimia::kgl
