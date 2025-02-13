//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest/include/channels.h>

export module quest:channels;
export namespace quest {
/*
 * STRUCTS
 */

using ::KrausMap;
using ::SuperOp;

/*
 * BASIC FUNCTIONS
 */

using ::createKrausMap;
using ::destroyKrausMap;
using ::reportKrausMap;
using ::syncKrausMap;

using ::createSuperOp;
using ::destroySuperOp;
using ::reportSuperOp;
using ::syncSuperOp;

/*
 * INITIALISERS
 */

using ::setInlineKrausMap;
using ::setInlineSuperOp;
using ::setKrausMap;
using ::setSuperOp;

using ::createInlineKrausMap;
using ::createInlineSuperOp;

}  // namespace quest
