//
// Created by Erich Essmann on 13/02/2025.
//
module;
#include <quest/include/environment.h>

export module quest:environment;
export namespace quest {

using ::QuESTEnv;

using ::finalizeQuESTEnv;
using ::getQuESTEnv;
using ::initCustomQuESTEnv;
using ::initQuESTEnv;
using ::isQuESTEnvInit;
using ::reportQuESTEnv;
using ::syncQuESTEnv;

}  // namespace quest