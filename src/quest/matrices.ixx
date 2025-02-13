//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest/include/matrices.h>

export module quest:matrices;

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

CompMatr1 getCompMatr1(qcomp** in) {
  return ::getCompMatr1(in);
}

CompMatr2 getCompMatr2(qcomp** in) {
  return ::getCompMatr2(in);
}

DiagMatr1 getDiagMatr1(qcomp* in) {
  return ::getDiagMatr1(in);
}

DiagMatr2 getDiagMatr2(qcomp* in) {
  return ::getDiagMatr2(in);
}

/*
 * FIZED-SIZE MATRIX GETTERS VIA ARRAYS & VECTORS
 */

CompMatr1 getCompMatr1(qcomp in[2][2]) {
  return ::_getCompMatr1FromArr(in);
}
CompMatr2 getCompMatr2(qcomp in[4][4]) {
  return ::_getCompMatr2FromArr(in);
}

CompMatr1 getCompMatr1(std::vector<std::vector<qcomp>> in) {
  return ::getCompMatr1(std::move(in));
};
CompMatr2 getCompMatr2(std::vector<std::vector<qcomp>> in) {
  return ::getCompMatr2(std::move(in));
};

DiagMatr1 getDiagMatr1(std::vector<qcomp> in) {
  return ::getDiagMatr1(std::move(in));
};
DiagMatr2 getDiagMatr2(std::vector<qcomp> in) {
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
