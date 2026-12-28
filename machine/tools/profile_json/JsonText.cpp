#include "JsonText.h"
#include <stdlib.h>
#include <string.h>

// ---- the check: every step looks at the end of the text before it reads

namespace {

struct Checker {
  const char *at, *end;
  const char *problem;

  bool fail(const char *text) { problem = text; return false; }
  bool is(char c) const { return at < end && *at == c; }
  bool digit() const { return at < end && *at >= '0' && *at <= '9'; }

  void spaces() {
    while (at < end && (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r')) {
      at++;
    }
  }

  bool word(const char *expected) {
    const size_t length = strlen(expected);
    if ((size_t)(end - at) < length || memcmp(at, expected, length) != 0) {
      return fail("a value is expected");
    }
    at += length;
    return true;
  }

  bool digits() {
    if (!digit()) {
      return fail("a number that is not complete");
    }
    while (digit()) {
      at++;
    }
    return true;
  }

  bool number() {
    if (is('-')) {
      at++;
    }
    if (is('0')) {   // no digit after a first 0: what follows is then refused by the caller
      at++;
    } else if (!digits()) {
      return false;
    }
    if (is('.')) {
      at++;
      if (!digits()) {
        return false;
      }
    }
    if (is('e') || is('E')) {
      at++;
      if (is('+') || is('-')) {
        at++;
      }
      return digits();
    }
    return true;
  }

  bool escape() {
    at++;   // the backslash
    if (at == end) {
      return fail("a text without its end");
    }
    const char kind = *at++;
    if (kind != 'u') {
      return memchr("\"\\/bfnrt", kind, 8) != 0 || fail("an unknown escape in a text");
    }
    for (uint8_t i = 0; i < 4; i++, at++) {
      const bool hex = digit() || (at < end && ((*at >= 'a' && *at <= 'f') || (*at >= 'A' && *at <= 'F')));
      if (!hex) {
        return fail("an unknown escape in a text");
      }
    }
    return true;
  }

  // One character of several bytes: neither cut, nor longer than needed, nor a surrogate, nor past the last code point
  bool utf8() {
    const uint8_t lead = (uint8_t)*at;
    const uint8_t more = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : 1;
    if (lead < 0xC2 || lead > 0xF4 || end - at <= more) {
      return fail("a text that is not UTF-8");
    }
    const uint8_t second = (uint8_t)at[1];
    const uint8_t lowest = lead == 0xE0 ? 0xA0 : lead == 0xF0 ? 0x90 : 0x80;
    const uint8_t highest = lead == 0xED ? 0x9F : lead == 0xF4 ? 0x8F : 0xBF;
    if (second < lowest || second > highest) {
      return fail("a text that is not UTF-8");
    }
    for (uint8_t i = 2; i <= more; i++) {
      if (((uint8_t)at[i] & 0xC0) != 0x80) {
        return fail("a text that is not UTF-8");
      }
    }
    at += more + 1;
    return true;
  }

  bool string() {
    if (!is('"')) {
      return fail("a text between \" is expected");
    }
    at++;
    while (at < end) {
      const uint8_t c = (uint8_t)*at;
      if (c == '"') {
        at++;
        return true;
      }
      if (c < 0x20) {
        return fail("a control character in a text");
      }
      if (c == '\\' ? !escape() : c >= 0x80 ? !utf8() : (at++, false)) {
        return false;
      }
    }
    return fail("a text without its end");
  }

  bool key() {
    spaces();
    if (!string()) {
      return false;
    }
    spaces();
    if (!is(':')) {
      return fail("a : is expected after a key");
    }
    at++;
    return true;
  }

  // The whole text. The objects and lists that are open are the bits of a word (1 = an object), the innermost in bit 0
  bool text() {
    uint32_t objects = 0;
    uint8_t depth = 0;
    static_assert(JSON_DEPTH_MAX <= 32, "one bit per depth");

    spaces();
    if (!is('{')) {
      return fail("an object { } is expected");
    }
    do {
      // a value
      spaces();
      if (is('{') || is('[')) {
        const bool object = *at++ == '{';
        if (depth == JSON_DEPTH_MAX) {
          return fail("too many objects or lists inside each other");
        }
        objects = objects << 1 | (object ? 1 : 0);
        depth++;
        spaces();
        if (!is(object ? '}' : ']')) {
          if (object && !key()) {
            return false;
          }
          continue;
        }
      } else if (is('"')) {
        if (!string()) {
          return false;
        }
      } else if (is('-') || digit()) {
        if (!number()) {
          return false;
        }
      } else if (!word(is('t') ? "true" : is('f') ? "false" : "null")) {
        return false;
      }

      // what follows it: the ends of what is open, then a comma
      spaces();
      while (depth > 0 && is(objects & 1 ? '}' : ']')) {
        at++;
        objects >>= 1;
        depth--;
        spaces();
      }
      if (depth > 0) {
        if (!is(',')) {
          return fail(at == end ? "the text stops before its end" : "a comma or the end of an object or a list is expected");
        }
        at++;
        if ((objects & 1) && !key()) {
          return false;
        }
      }
    } while (depth > 0);
    return at == end || fail("something after the end of the object");
  }
};

// ---- in a text that was checked: the end is always found, nothing looks for the end of the text any more

const char *afterSpaces(const char *at) {
  while (*at == ' ' || *at == '\t' || *at == '\n' || *at == '\r') {
    at++;
  }
  return at;
}

const char *afterString(const char *at) {
  for (at++; *at != '"'; at++) {
    if (*at == '\\') {
      at++;
    }
  }
  return at + 1;
}

const char *afterValue(const char *at) {
  uint8_t depth = 0;
  do {
    if (*at == '"') {
      at = afterString(at);
      continue;
    }
    if (*at == '{' || *at == '[') {
      depth++;
    } else if (*at == '}' || *at == ']') {
      depth--;
    }
    at++;
  } while (depth > 0 || !strchr(",}] \t\r\n", *at));   // (a value alone ends before one of these)
  return at;
}

uint32_t hex4(const char *at) {
  uint32_t value = 0;
  for (uint8_t i = 0; i < 4; i++) {
    const char c = at[i];
    value = value << 4 | (uint32_t)(c <= '9' ? c - '0' : (c | 0x20) - 'a' + 10);
  }
  return value;
}

}  // namespace

const char *checkJson(const char *text, size_t length, size_t &where) {
  Checker checker = { text, text + length, 0 };
  checker.text();
  where = (size_t)(checker.at - text);
  return checker.problem;
}

JsonValue JsonValue::root(const char *text) {
  return JsonValue(afterSpaces(text));
}

JsonType JsonValue::type() const {
  if (!at_) {
    return JSON_MISSING;
  }
  switch (*at_) {
    case '{': return JSON_OBJECT;
    case '[': return JSON_LIST;
    case '"': return JSON_STRING;
    case 'n': return JSON_NULL;
    case 't': case 'f': return JSON_BOOLEAN;
    default:  return JSON_NUMBER;
  }
}

JsonValue JsonValue::member(const char *key) const {
  JsonValue found;
  if (type() != JSON_OBJECT) {
    return found;
  }
  const char *at = afterSpaces(at_ + 1);
  while (*at != '}') {
    const JsonValue name(at);
    const JsonValue value(afterSpaces(afterSpaces(afterString(at)) + 1));   // (+ 1: the colon)
    if (name.isText(key)) {
      found = value;
    }
    at = afterSpaces(afterValue(value.at_));
    if (*at == ',') {
      at = afterSpaces(at + 1);
    }
  }
  return found;
}

JsonValue JsonValue::first() const {
  if (type() != JSON_LIST) {
    return JsonValue();
  }
  const char *at = afterSpaces(at_ + 1);
  return *at == ']' ? JsonValue() : JsonValue(at);
}

JsonValue JsonValue::next() const {
  const char *at = afterSpaces(afterValue(at_));
  return *at == ',' ? JsonValue(afterSpaces(at + 1)) : JsonValue();
}

uint16_t JsonValue::count() const {
  uint16_t values = 0;
  if (type() == JSON_LIST) {
    for (JsonValue value = first(); value.exists(); value = value.next()) {
      values++;
    }
  } else if (type() == JSON_OBJECT) {
    for (const char *at = afterSpaces(at_ + 1); *at != '}'; values++) {
      at = afterSpaces(afterValue(afterSpaces(afterSpaces(afterString(at)) + 1)));
      if (*at == ',') {
        at = afterSpaces(at + 1);
      }
    }
  }
  return values;
}

// strtod() reads up to what cannot be in a number: it stays in the text, where a number is always inside the root object
double JsonValue::number() const {
  return type() == JSON_NUMBER ? strtod(at_, 0) : 0.0;
}

bool JsonValue::isWholeNumber() const {
  if (type() != JSON_NUMBER) {
    return false;
  }
  const char *at = *at_ == '-' ? at_ + 1 : at_;
  while (*at >= '0' && *at <= '9') {
    at++;
  }
  return *at != '.' && *at != 'e' && *at != 'E';
}

bool JsonValue::isTrue() const {
  return type() == JSON_BOOLEAN && *at_ == 't';
}

bool JsonValue::isText(const char *text) const {
  if (type() != JSON_STRING) {
    return false;
  }
  JsonCharacters characters(*this);
  uint32_t character;
  while (characters.next(character)) {
    if (*text == 0 || character != (uint8_t)*text) {
      return false;
    }
    text++;
  }
  return *text == 0;
}

bool JsonValue::truthy() const {
  switch (type()) {
    case JSON_BOOLEAN: return isTrue();
    case JSON_NUMBER:  return number() != 0.0;
    case JSON_STRING:  return at_[1] != '"';
    case JSON_LIST:
    case JSON_OBJECT:  return count() > 0;
    default:           return false;
  }
}

JsonCharacters::JsonCharacters(JsonValue text) : at_(text.type() == JSON_STRING ? text.at_ + 1 : 0) {}

bool JsonCharacters::next(uint32_t &character) {
  if (!at_ || *at_ == '"') {
    return false;
  }
  const uint8_t lead = (uint8_t)*at_++;
  if (lead == '\\') {
    const char kind = *at_++;
    switch (kind) {
      case 'b': character = '\b'; break;
      case 'f': character = '\f'; break;
      case 'n': character = '\n'; break;
      case 'r': character = '\r'; break;
      case 't': character = '\t'; break;
      case 'u':
        character = hex4(at_);
        at_ += 4;
        // two halves make one character; a half alone stays what it is
        if (character >= 0xD800 && character < 0xDC00 && at_[0] == '\\' && at_[1] == 'u') {
          const uint32_t low = hex4(at_ + 2);
          if (low >= 0xDC00 && low < 0xE000) {
            character = 0x10000 + ((character - 0xD800) << 10) + (low - 0xDC00);
            at_ += 6;
          }
        }
        break;
      default: character = (uint8_t)kind;   // " \ and /
    }
    return true;
  }
  const uint8_t more = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : lead >= 0xC0 ? 1 : 0;
  character = more == 0 ? lead : lead & (0x3F >> more);
  for (uint8_t i = 0; i < more; i++) {
    character = character << 6 | ((uint8_t)*at_++ & 0x3F);
  }
  return true;
}
