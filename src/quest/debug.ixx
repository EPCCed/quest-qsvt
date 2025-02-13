//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest/include/debug.h>

export module quest:debug;
export namespace quest {
/*
 * SEEDING
 */

using ::setSeeds;
using ::setSeedsToDefault;

using ::getNumSeeds;
using ::getSeeds;

/*
 * VALIDATION
 */

using ::invalidQuESTInputError;

using ::setValidationOff;
using ::setValidationOn;

using ::getValidationEpsilon;
using ::setValidationEpsilon;
using ::setValidationEpsilonToDefault;

/*
 * REPORTING
 */

using ::setMaxNumReportedItems;
using ::setMaxNumReportedSigFigs;

/*
 * CACHING
 */

using ::clearGpuCache;
using ::getGpuCacheSize;

/*
 * ENVIRONMENT
 */

using ::getEnvironmentString;

}  // namespace quest
