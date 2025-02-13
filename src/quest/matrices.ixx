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

}  // namespace quest
