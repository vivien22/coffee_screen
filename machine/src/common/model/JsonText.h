/*
  JsonText: a JSON text read where it is, without a copy, a tree nor any allocation.

  checkJson() goes once through the whole text and says whether it is a JSON object, strictly (RFC 8259: no comment, no NaN, no comma
  too many, valid UTF-8). Only then may its values be read, with JsonValue: a JsonValue is a pointer into the text, so the text must
  stay in memory as long as it is used. Nothing here calls itself: a hostile text can take neither the stack nor the heap.

  Reading a key goes through its object again each time: slow for a big text, but a profile is a few KB, read once.
*/

#pragma once
#include <stddef.h>
#include <stdint.h>

#define JSON_DEPTH_MAX  16   // objects and lists inside each other. A profile has 5

// 0 when the text is one JSON object, else what is wrong, and where (in bytes from the start)
const char *checkJson(const char *text, size_t length, size_t &where);

enum JsonType : uint8_t { JSON_MISSING, JSON_NULL, JSON_BOOLEAN, JSON_NUMBER, JSON_STRING, JSON_LIST, JSON_OBJECT };

class JsonValue {
public:
  JsonValue() : at_(0) {}
  // The object of a text that checkJson() has taken
  static JsonValue root(const char *text);

  JsonType type() const;
  bool exists() const { return at_ != 0; }

  // The value of a key, missing if there is none or if this is not an object. Given twice, the last one counts (as in Python and in a browser)
  JsonValue member(const char *key) const;
  // The values of a list one after the other: first(), then next() until one is missing
  JsonValue first() const;
  JsonValue next() const;
  // How many values in the list or keys in the object, 0 for anything else
  uint16_t count() const;

  double number() const;         // infinite when it is too big for a double (1e999)
  bool isWholeNumber() const;    // written as one: 8, not 8.0
  bool isTrue() const;           // true, and nothing else
  bool isText(const char *text) const;
  // What Python takes for true: neither false, null, 0, nor an empty text, list or object
  bool truthy() const;

private:
  friend class JsonCharacters;
  explicit JsonValue(const char *at) : at_(at) {}
  const char *at_;   // the first character of the value, 0 = missing
};

// The characters of a text, one Unicode code point at a time, the escapes (\n, \u00e9, a pair of surrogates) undone
class JsonCharacters {
public:
  explicit JsonCharacters(JsonValue text);
  bool next(uint32_t &character);

private:
  const char *at_;   // 0 = not a text
};
