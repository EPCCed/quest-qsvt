//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest/include/qureg.h>

export module quest:qureg;
export namespace quest {

using ::Qureg;

using ::createDensityQureg;
using ::createQureg;

using ::createForcedDensityQureg;
using ::createForcedQureg;

using ::createCustomQureg;

using ::createCloneQureg;

using ::destroyQureg;

using ::reportQureg;
using ::reportQuregParams;
using ::reportQuregToFile;

using ::syncQuregFromGpu;
using ::syncQuregToGpu;

using ::syncSubQuregFromGpu;
using ::syncSubQuregToGpu;

using ::getDensityQuregAmps;
using ::getQuregAmps;

}  // namespace quest