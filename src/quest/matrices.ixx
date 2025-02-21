//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <vector>
#include <quest/include/matrices.h>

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

quest::CompMatr1 getCompMatr1(quest::qcomp** in) {
  return ::getCompMatr1(in);
}

quest::CompMatr2 getCompMatr2(quest::qcomp** in) {
  return ::getCompMatr2(in);
}

quest::DiagMatr1 getDiagMatr1(quest::qcomp* in) {
  return ::getDiagMatr1(in);
}

quest::DiagMatr2 getDiagMatr2(quest::qcomp* in) {
  return ::getDiagMatr2(in);
}

/*
 * FIZED-SIZE MATRIX GETTERS VIA ARRAYS & VECTORS
 */

quest::CompMatr1 getCompMatr1(quest::qcomp in[2][2]) {
  return ::_getCompMatr1FromArr(in);
}
quest::CompMatr2 getCompMatr2(quest::qcomp in[4][4]) {
  return ::_getCompMatr2FromArr(in);
}

quest::CompMatr1 getCompMatr1(std::vector<std::vector<quest::qcomp>> in) {
  return ::getCompMatr1(std::move(in));
};
quest::CompMatr2 getCompMatr2(std::vector<std::vector<quest::qcomp>> in) {
  return ::getCompMatr2(std::move(in));
};

quest::DiagMatr1 getDiagMatr1(std::vector<quest::qcomp> in) {
  return ::getDiagMatr1(std::move(in));
};
quest::DiagMatr2 getDiagMatr2(std::vector<quest::qcomp> in) {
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
