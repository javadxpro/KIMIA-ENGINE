#pragma once

#include <kimia/Types.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <string>

namespace kimia {

// Shared rules for KIMIA's line-based text formats (world metadata, game
// profiles, OBJ/MTL, scene files): fixed 6-decimal numbers (save -> load ->
// save is byte-identical), strict number parsing, single-line escaping of
// free text (`\` -> `\\`, newline -> `\n`) and the small string helpers
// every text loader needs. One copy here, so a rule such as "NaN is not a
// number" holds in every format at once.

// Leading and trailing blanks (space, tab, CR) removed; the line itself is
// otherwise untouched, so a CRLF file reads like an LF one.
inline std::string trimmed(const std::string& line) {
  usize begin = 0;
  while (begin < line.size() && (line[begin] == ' ' || line[begin] == '\t' || line[begin] == '\r')) ++begin;
  usize end = line.size();
  while (end > begin && (line[end - 1U] == ' ' || line[end - 1U] == '\t' || line[end - 1U] == '\r')) --end;
  return line.substr(begin, end - begin);
}

// ASCII-only lower-casing: file extensions and HTTP header names, never
// user text (which may be Persian and has no case to fold).
inline std::string asciiLowered(std::string text) {
  for (char& c : text) {
    if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a');
  }
  return text;
}

// The number after a fixed prefix ("Wall_12" with "Wall_" -> 12); 0 when the
// prefix is missing, nothing follows it, anything but digits follows it, or
// the digits overflow u32. The overflow case returns 0 rather than wrapping:
// a wrapped index could alias a real Wall_1 in a scene file.
inline u32 trailingNumber(const std::string& name, const char* prefix) {
  const usize prefixLength = std::strlen(prefix);
  if (name.size() <= prefixLength || name.compare(0, prefixLength, prefix) != 0) return 0U;
  u32 number = 0U;
  for (usize i = prefixLength; i < name.size(); ++i) {
    const char c = name[i];
    if (c < '0' || c > '9') return 0U;
    const u32 digit = static_cast<u32>(c - '0');
    if (number > (std::numeric_limits<u32>::max() - digit) / 10U) return 0U;
    number = number * 10U + digit;
  }
  return number;
}

// The body of a JSON string literal (without the quotes): `"`, `\`, the
// common whitespace escapes, and `\u00XX` for any other control character,
// which would otherwise make the document invalid. Bytes >= 0x80 pass
// through untouched (UTF-8 is legal inside a JSON string).
inline std::string escapeJsonString(const std::string& text) {
  std::string out;
  out.reserve(text.size() + 8U);
  for (const char c : text) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (static_cast<unsigned char>(c) < 0x20U) {
          char buffer[8];
          std::snprintf(buffer, sizeof(buffer), "\\u%04x", static_cast<unsigned>(c) & 0xFFU);
          out += buffer;
        } else {
          out += c;
        }
    }
  }
  return out;
}

inline std::string formatFixed6(f64 value) {
  char buffer[32];
  std::snprintf(buffer, sizeof(buffer), "%.6f", value);
  return buffer;
}

// Strict number parse: the whole token must be consumed, and the result must
// be a finite number. std::stod also reads "inf" and "nan", and neither
// belongs in a field size, a speed or a camera angle: a NaN gets through
// every clamp (every comparison with it is false) and poisons what it
// touches, so a token that reads as one is refused like any other junk.
inline bool parseF64Token(const std::string& token, f64& out) {
  if (token.empty()) return false;
  try {
    usize consumed = 0;
    out = std::stod(token, &consumed);
    return consumed == token.size() && std::isfinite(out);
  } catch (...) {
    return false;
  }
}

inline std::string escapeLineText(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (const char c : text) {
    if (c == '\\') {
      out += "\\\\";
    } else if (c == '\n') {
      out += "\\n";
    } else {
      out += c;
    }
  }
  return out;
}

inline std::string unescapeLineText(const std::string& text) {
  std::string out;
  out.reserve(text.size());
  for (usize i = 0; i < text.size(); ++i) {
    if (text[i] == '\\' && i + 1U < text.size()) {
      ++i;
      out += text[i] == 'n' ? '\n' : text[i];
    } else {
      out += text[i];
    }
  }
  return out;
}

}  // namespace kimia
