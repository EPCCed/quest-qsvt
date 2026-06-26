//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest.h>

export module quest:matrices;
import :types;

export namespace quest {
using ::CompMatr;
using ::CompMatr1;
using ::CompMatr2;

using ::DiagMatr;
using ::DiagMatr1;
using ::DiagMatr2;

using ::FullStateDiagMatr;

/*
 * FIZED-SIZE MATRIX GETTERS VIA POINTERS
 */

auto getCompMatr1(quest::qcomp** in) -> quest::CompMatr1 {
  return ::getCompMatr1(in);
}

auto getCompMatr2(quest::qcomp** in) -> quest::CompMatr2 {
  return ::getCompMatr2(in);
}

auto getDiagMatr1(quest::qcomp* in) -> quest::DiagMatr1 {
  return ::getDiagMatr1(in);
}

auto getDiagMatr2(quest::qcomp* in) -> quest::DiagMatr2 {
  return ::getDiagMatr2(in);
}

/*
 * FIZED-SIZE MATRIX GETTERS VIA ARRAYS & VECTORS
 */

auto getCompMatr1(quest::qcomp in[2][2]) -> quest::CompMatr1 {
  return ::_getCompMatr1FromArr(in);
}
auto getCompMatr2(quest::qcomp in[4][4]) -> quest::CompMatr2 {
  return ::_getCompMatr2FromArr(in);
}

auto getCompMatr1(std::vector<std::vector<quest::qcomp>> in)
	-> quest::CompMatr1 {
  return ::getCompMatr1(std::move(in));
};
auto getCompMatr2(std::vector<std::vector<quest::qcomp>> in)
	-> quest::CompMatr2 {
  return ::getCompMatr2(std::move(in));
};

auto getDiagMatr1(std::vector<quest::qcomp> in) -> quest::DiagMatr1 {
  return ::getDiagMatr1(std::move(in));
};
auto getDiagMatr2(std::vector<quest::qcomp> in) -> quest::DiagMatr2 {
  return ::getDiagMatr2(std::move(in));
};

/*
 * VARIABLE-SIZE MATRIX CONSTRUCTORS
 */

using ::createCompMatr;
using ::createDiagMatr;

using ::createCustomFullStateDiagMatr;
using ::createFullStateDiagMatr;

using ::destroyCompMatr;
using ::destroyDiagMatr;
using ::destroyFullStateDiagMatr;

using ::syncCompMatr;
using ::syncDiagMatr;
using ::syncFullStateDiagMatr;

/*
 * VARIABLE-SIZE MATRIX SETTERS
 */

using ::setCompMatr;
using ::setDiagMatr;
using ::setFullStateDiagMatr;

using ::setInlineCompMatr;
using ::setInlineDiagMatr;
using ::setInlineFullStateDiagMatr;

/*
 * VARIABLE-SIZE MATRIX CREATORS VIA LITERALS
 */

using ::createInlineCompMatr;
using ::createInlineDiagMatr;

/*
 * SPECIAL CREATORS AND SETTERS
 */

using ::setDiagMatrFromMultiDimLists;
using ::setDiagMatrFromMultiVarFunc;

using ::createFullStateDiagMatrFromPauliStrSum;

using ::setFullStateDiagMatrFromMultiDimLists;
using ::setFullStateDiagMatrFromMultiVarFunc;
using ::setFullStateDiagMatrFromPauliStrSum;

/*
 * MATRIX REPORTERS
 */

using ::reportCompMatr;
using ::reportCompMatr1;
using ::reportCompMatr2;

using ::reportDiagMatr;
using ::reportDiagMatr1;
using ::reportDiagMatr2;

using ::reportFullStateDiagMatr;

}  // namespace quest
