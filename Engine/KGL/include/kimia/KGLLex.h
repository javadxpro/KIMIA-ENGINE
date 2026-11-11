#pragma once

#include <kimia/Types.h>

#include <cctype>
#include <string>
#include <string_view>
#include <vector>

namespace kimia::kgl {

// --- One lexer for every KGL text format ---
//
// KGL has three line-oriented formats: the project manifest (`KIMIA_GAME 1`),
// the test suite (`KIMIA_TESTS 1`), and — as of the language work — the game
// script. Every one of them is read the same way: blank- and `#`-separated
// words, one quoted string allowed per word, `"` and `\` legal ONLY inside a
// quoted word.
//
// That rule used to be implemented twice, once in KGL.cpp (tokenizeLine) and
// once in KGLTest.cpp (splitWords), with identical bodies and two differences:
// the wording of one diagnostic, and — worse — the COLUMN reported for an
// unsupported escape (one counted from the character, the other from one past
// it). Adding the script grammar on top of that would have meant a third copy
// and a third chance to disagree, so the rule lives here once and every reader
// includes it. A future format gets the same quoting, the same errors and the
// same columns for free.

// One word of a line, plus the 1-based column its first character sat at.
struct LineToken {
  std::string value;
  usize column = 1U;  // 1-based, so it can be printed as-is
};

// Why a line could not be read. `column` is 1-based like LineToken::column.
struct LineError {
  std::string message;
  usize column = 1U;
};

// Reads one line into `tokens` (appending: callers start with a fresh vector).
// Returns false when the line is malformed, filling `error`; a line that holds
// only blanks and/or a comment is legal and yields no tokens. A trailing
// comment ends the line; anything after it is never tokenized.
inline bool lexLine(std::string_view line, std::vector<LineToken>& tokens, LineError& error) {
  const auto isSpace = [](char value) { return std::isspace(static_cast<unsigned char>(value)) != 0; };
  usize i = 0U;
  while (i < line.size()) {
    while (i < line.size() && isSpace(line[i])) ++i;
    if (i == line.size() || line[i] == '#') return true;

    const usize start = i;  // 0-based, so the column is start + 1
    std::string value;
    if (line[i] == '"') {
      ++i;
      bool closed = false;
      while (i < line.size()) {
        const char current = line[i++];
        if (current == '"') {
          closed = true;
          break;
        }
        if (current != '\\') {
          value.push_back(current);
          continue;
        }
        if (i == line.size()) {
          error.message = "unfinished escape in quoted value";
          error.column = i;
          return false;
        }
        const char escaped = line[i++];
        if (escaped != '"' && escaped != '\\') {
          error.message = "unsupported escape in quoted value";
          // The column of the offending character, not the one after it: this
          // is the value the manifest reader always reported, and the suite
          // reader used to report one column earlier. Both now agree.
          error.column = i;
          return false;
        }
        value.push_back(escaped);
      }
      if (!closed) {
        error.message = "unterminated quoted value";
        error.column = start + 1U;
        return false;
      }
      // A quoted word has to end at a boundary, or `"a"b` would silently
      // become the word "ab" and hide a missing space.
      if (i < line.size() && !isSpace(line[i]) && line[i] != '#') {
        error.message = "expected whitespace or comment after quoted value";
        error.column = i + 1U;
        return false;
      }
    } else {
      while (i < line.size() && !isSpace(line[i]) && line[i] != '#') {
        // An unquoted word cannot contain quoting: `a"b` is a mistake, not a
        // word with a quote in it.
        if (line[i] == '"' || line[i] == '\\') {
          error.message = "quote and escape characters are only valid inside a quoted value";
          error.column = i + 1U;
          return false;
        }
        value.push_back(line[i++]);
      }
    }
    tokens.push_back(LineToken{std::move(value), start + 1U});
    if (i < line.size() && line[i] == '#') return true;
  }
  return true;
}

}  // namespace kimia::kgl
