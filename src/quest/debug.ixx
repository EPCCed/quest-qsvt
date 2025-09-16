//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest.h>

export module quest:debug;
export namespace quest {
/*
 * SEEDING
 */

using ::getNumSeeds;
using ::getSeeds;
using ::setSeeds;
using ::setSeedsToDefault;

using ::setInputErrorHandler;
using ::setValidationEpsilonToDefault;
using ::setValidationOff;
using ::setValidationOn;

using ::getValidationEpsilon;
using ::setValidationEpsilon;

using ::setMaxNumReportedItems;
using ::setMaxNumReportedSigFigs;

using ::setNumReportedNewlines;
using ::setReportedPauliChars;

using ::getGpuCacheSize;
using ::setReportedPauliStrStyle;

using ::clearGpuCache;
using ::getEnvironmentString;
}  // namespace quest
