//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest.h>

export module quest:types;
export namespace quest {

using ::qcomp;
using ::qindex;
using ::qreal;

constexpr auto getQcomp(quest::qreal re, quest::qreal im) -> quest::qcomp {
  return {re, im};
}

using ::reportScalar;
using ::reportStr;

}  // namespace quest