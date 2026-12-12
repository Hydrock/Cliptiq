#pragma once
#include "db.hpp"

namespace cliptiq::detail {
inline void validate_snippet_text(const std::string &s, std::size_t limit) {
  if (s.size() > limit)
    throw Failure{{ErrorCode::TooLarge, "Snippet text/title exceeds limit"}};
  for (std::size_t i = 0; i < s.size();) {
    unsigned c = static_cast<unsigned char>(s[i++]), more = 0, min = 0;
    if (!c)
      invalid("NUL in snippet text");
    if (c < 128)
      continue;
    if (c >= 0xc2 && c <= 0xdf) {
      c &= 31;
      more = 1;
      min = 128;
    } else if (c >= 0xe0 && c <= 0xef) {
      c &= 15;
      more = 2;
      min = 2048;
    } else if (c >= 0xf0 && c <= 0xf4) {
      c &= 7;
      more = 3;
      min = 65536;
    } else
      invalid("Invalid snippet UTF-8");
    if (i + more > s.size())
      invalid("Incomplete snippet UTF-8");
    for (unsigned n = 0; n < more; ++n) {
      auto b = static_cast<unsigned char>(s[i++]);
      if ((b & 192) != 128)
        invalid("Invalid snippet UTF-8");
      c = (c << 6) | (b & 63);
    }
    if (c < min || c > 0x10ffff || (c >= 0xd800 && c <= 0xdfff))
      invalid("Invalid snippet Unicode scalar");
  }
}
}
