//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest/include/types.h>

export module quest:types;
export namespace quest {

using ::qcomp;
using ::qindex;
using ::qreal;

constexpr auto getQcomp(quest::qreal re, quest::qreal im) -> quest::qcomp {
  return {re, im};
}

using ::reportQcomp;

}  // namespace quest