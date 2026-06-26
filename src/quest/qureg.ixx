//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest.h>

export module quest:qureg;
export namespace quest {

using ::Qureg;

using ::createCloneQureg;
using ::createCustomQureg;
using ::createDensityQureg;
using ::createForcedDensityQureg;
using ::createForcedQureg;
using ::createQureg;

using ::destroyQureg;

using ::reportQureg;
using ::reportQuregParams;

using ::syncQuregFromGpu;
using ::syncQuregToGpu;

using ::syncSubQuregFromGpu;
using ::syncSubQuregToGpu;

using ::getDensityQuregAmps;
using ::getQuregAmps;

}  // namespace quest