#include "hrd/SemanticAnalyzer/LiteralUtil.h"
#include "hrd/util/Error.h"

#include <cctype>
#include <cstdint>

namespace {

bool isHexDigit(char c) {
  return std::isdigit(static_cast<unsigned char>(c)) ||
         (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
}

uint32_t hexValue(char c) {
  if (c >= '0' && c <= '9')
    return static_cast<uint32_t>(c - '0');
  if (c >= 'a' && c <= 'f')
    return static_cast<uint32_t>(10 + (c - 'a'));
  if (c >= 'A' && c <= 'F')
    return static_cast<uint32_t>(10 + (c - 'A'));

  Error::internal("invalid hex digit");
}

uint32_t parseHex(const std::string &s, size_t start, size_t count) {
  uint32_t value = 0;

  for (size_t i = 0; i < count; ++i) {
    char c = s[start + i];

    if (!isHexDigit(c)) {
      Error::internal("invalid hex digit in unicode escape");
    }

    value = (value << 4) | hexValue(c);
  }

  return value;
}

} // namespace

namespace LiteralUtil {

bool isValidUnicodeScalar(uint32_t cp) {
  if (cp > 0x10FFFF)
    return false;
  if (cp >= 0xD800 && cp <= 0xDFFF)
    return false;
  return true;
}

int classifyCharWidth(uint32_t cp) {
  if (!isValidUnicodeScalar(cp))
    return 0;
  if (cp <= 0xFF)
    return 8;
  if (cp <= 0xFFFF)
    return 16;
  return 32;
}

int classifyStringWidth(const std::vector<uint32_t> &cps) {
  uint32_t maxCp = 0;

  for (auto cp : cps) {
    if (!isValidUnicodeScalar(cp))
      return 0;
    if (cp > maxCp)
      maxCp = cp;
  }

  if (maxCp <= 0xFF)
    return 8;
  if (maxCp <= 0xFFFF)
    return 16;
  return 32;
}

uint32_t decodeCharLiteral(const SourceSpan &span, const std::string &s) {
  if (s.empty()) {
    Error::internal(span, "empty character literal");
  }

  uint32_t cp = 0;

  if (s[0] != '\\') {
    const unsigned char b0 = static_cast<unsigned char>(s[0]);

    if (b0 < 0x80) {
      if (s.size() != 1) {
        Error::internal(span, "character literal must contain exactly one "
                              "unicode scalar value");
      }
      cp = b0;
    } else if ((b0 & 0xE0) == 0xC0) {
      if (s.size() != 2) {
        Error::internal(
            span,
            "character literal must contain exactly one unicode scalar value");
      }

      const unsigned char b1 = static_cast<unsigned char>(s[1]);

      if ((b1 & 0xC0) != 0x80) {
        Error::internal(span, "invalid UTF-8 sequence in character literal");
      }

      cp = (static_cast<uint32_t>(b0 & 0x1F) << 6) |
           static_cast<uint32_t>(b1 & 0x3F);

      if (cp < 0x80) {
        Error::internal(span, "overlong UTF-8 sequence in character literal");
      }
    } else if ((b0 & 0xF0) == 0xE0) {
      if (s.size() != 3) {
        Error::internal(
            span,
            "character literal must contain exactly one unicode scalar value");
      }

      const unsigned char b1 = static_cast<unsigned char>(s[1]);
      const unsigned char b2 = static_cast<unsigned char>(s[2]);

      if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80) {
        Error::internal(span, "invalid UTF-8 sequence in character literal");
      }

      cp = (static_cast<uint32_t>(b0 & 0x0F) << 12) |
           (static_cast<uint32_t>(b1 & 0x3F) << 6) |
           static_cast<uint32_t>(b2 & 0x3F);

      if (cp < 0x800) {
        Error::internal(span, "overlong UTF-8 sequence in character literal");
      }
    } else if ((b0 & 0xF8) == 0xF0) {
      if (s.size() != 4) {
        Error::internal(
            span,
            "character literal must contain exactly one unicode scalar value");
      }

      const unsigned char b1 = static_cast<unsigned char>(s[1]);
      const unsigned char b2 = static_cast<unsigned char>(s[2]);
      const unsigned char b3 = static_cast<unsigned char>(s[3]);

      if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80) {
        Error::internal(span, "invalid UTF-8 sequence in character literal");
      }

      cp = (static_cast<uint32_t>(b0 & 0x07) << 18) |
           (static_cast<uint32_t>(b1 & 0x3F) << 12) |
           (static_cast<uint32_t>(b2 & 0x3F) << 6) |
           static_cast<uint32_t>(b3 & 0x3F);

      if (cp < 0x10000) {
        Error::internal(span, "overlong UTF-8 sequence in character literal");
      }
    } else {
      Error::internal(span, "invalid UTF-8 sequence in character literal");
    }
  } else {
    if (s.size() < 2) {
      Error::internal(span, "invalid escape sequence in character literal");
    }

    switch (s[1]) {
    case '\\':
      if (s.size() != 2)
        Error::internal(span, "invalid escape sequence in character literal");
      cp = U'\\';
      break;

    case '\'':
      if (s.size() != 2)
        Error::internal(span, "invalid escape sequence in character literal");
      cp = U'\'';
      break;

    case '"':
      if (s.size() != 2)
        Error::internal(span, "invalid escape sequence in character literal");
      cp = U'"';
      break;

    case 'n':
      if (s.size() != 2)
        Error::internal(span, "invalid escape sequence in character literal");
      cp = U'\n';
      break;

    case 'r':
      if (s.size() != 2)
        Error::internal(span, "invalid escape sequence in character literal");
      cp = U'\r';
      break;

    case 't':
      if (s.size() != 2)
        Error::internal(span, "invalid escape sequence in character literal");
      cp = U'\t';
      break;

    case '0':
      if (s.size() != 2)
        Error::internal(span, "invalid escape sequence in character literal");
      cp = 0;
      break;

    case 'u':
      if (s.size() != 6) {
        Error::internal(span,
                        "unicode escape \\u must contain exactly 4 hex digits");
      }
      cp = parseHex(s, 2, 4);
      break;

    case 'U':
      if (s.size() != 10) {
        Error::internal(span,
                        "unicode escape \\U must contain exactly 8 hex digits");
      }
      cp = parseHex(s, 2, 8);
      break;

    default:
      Error::internal(span, "unknown escape sequence in character literal");
    }
  }

  if (!isValidUnicodeScalar(cp)) {
    Error::internal(
        span, "character literal must contain a valid unicode scalar value");
  }

  return cp;
}

uint32_t decodeOneUtf8CodePoint(const SourceSpan &token, const std::string &s,
                                size_t &i) {
  if (i >= s.size()) {
    Error::internal(token, "unexpected end of UTF-8 sequence");
  }

  unsigned char b0 = static_cast<unsigned char>(s[i]);
  uint32_t cp = 0;

  if (b0 < 0x80) {
    cp = b0;
    i += 1;
  } else if ((b0 & 0xE0) == 0xC0) {
    if (i + 1 >= s.size()) {
      Error::internal(token, "truncated UTF-8 sequence in string literal");
    }

    unsigned char b1 = static_cast<unsigned char>(s[i + 1]);

    if ((b1 & 0xC0) != 0x80) {
      Error::internal(token, "invalid UTF-8 continuation byte");
    }

    uint32_t u0 = static_cast<uint32_t>(b0);
    uint32_t u1 = static_cast<uint32_t>(b1);

    cp = ((u0 & 0x1F) << 6) | (u1 & 0x3F);

    if (cp < 0x80) {
      Error::internal(token, "overlong UTF-8 encoding");
    }

    i += 2;
  } else if ((b0 & 0xF0) == 0xE0) {
    if (i + 2 >= s.size()) {
      Error::internal(token, "truncated UTF-8 sequence in string literal");
    }

    unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
    unsigned char b2 = static_cast<unsigned char>(s[i + 2]);

    if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80) {
      Error::internal(token, "invalid UTF-8 continuation byte");
    }

    uint32_t u0 = static_cast<uint32_t>(b0);
    uint32_t u1 = static_cast<uint32_t>(b1);

    cp = ((u0 & 0x0F) << 12) | ((u1 & 0x3F) << 6) | (b2 & 0x3F);

    if (cp < 0x800) {
      Error::internal(token, "overlong UTF-8 encoding");
    }

    i += 3;
  } else if ((b0 & 0xF8) == 0xF0) {
    if (i + 3 >= s.size()) {
      Error::internal(token, "truncated UTF-8 sequence in string literal");
    }

    unsigned char b1 = static_cast<unsigned char>(s[i + 1]);
    unsigned char b2 = static_cast<unsigned char>(s[i + 2]);
    unsigned char b3 = static_cast<unsigned char>(s[i + 3]);

    if ((b1 & 0xC0) != 0x80 || (b2 & 0xC0) != 0x80 || (b3 & 0xC0) != 0x80) {
      Error::internal(token, "invalid UTF-8 continuation byte");
    }

    uint32_t u0 = static_cast<uint32_t>(b0);
    uint32_t u1 = static_cast<uint32_t>(b1);
    uint32_t u2 = static_cast<uint32_t>(b2);
    uint32_t u3 = static_cast<uint32_t>(b3);

    cp = ((u0 & 0x07) << 18) | ((u1 & 0x3F) << 12) | ((u2 & 0x3F) << 6) |
         (u3 & 0x3F);

    if (cp < 0x10000) {
      Error::internal(token, "overlong UTF-8 encoding");
    }

    i += 4;
  } else {
    Error::internal(token, "invalid UTF-8 leading byte");
  }

  if (cp > 0x10FFFF) {
    Error::internal(token, "invalid Unicode code point");
  }

  if (cp >= 0xD800 && cp <= 0xDFFF) {
    Error::internal(token, "UTF-8 sequence encodes a surrogate code point");
  }

  return cp;
}

bool fitsFloatRange(const llvm::APFloat &base, const llvm::fltSemantics &sem) {
  llvm::APFloat temp = base;
  bool losesInfo = false;

  auto status =
      temp.convert(sem, llvm::APFloat::rmNearestTiesToEven, &losesInfo);

  return (status & llvm::APFloat::opOverflow) == 0;
}

llvm::APFloat convertFloatTo(const llvm::APFloat &base,
                             const llvm::fltSemantics &sem) {
  llvm::APFloat temp = base;
  bool losesInfo = false;

  auto status =
      temp.convert(sem, llvm::APFloat::rmNearestTiesToEven, &losesInfo);

  if (status & llvm::APFloat::opOverflow) {
    llvm_unreachable("convertFloatTo called with overflowing target semantics");
  }

  return temp;
}

} // namespace LiteralUtil
