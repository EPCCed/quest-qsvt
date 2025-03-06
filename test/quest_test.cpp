//
// Created by Erich Essmann on 13/02/2025.
//
#include <quest.h>

int main() {
  initQuESTEnv();
  reportQuESTEnv();

  Qureg qureg = createQureg(20);
  reportQuregParams(qureg);

  initPlusState(qureg);
  reportQureg(qureg);

  destroyQureg(qureg);
  finalizeQuESTEnv();

  return 0;
}