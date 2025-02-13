//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest/include/types.h>

export module quest:types;

export namespace quest {

using ::qreal;
using ::qindex;

using ::qcomp;

constexpr auto getQcomp(qreal re, qreal im) -> qcomp {
  return {re, im};
}

using ::reportQcomp;

}