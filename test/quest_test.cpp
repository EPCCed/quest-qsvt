//
// Created by Erich Essmann on 13/02/2025.
//
import quest;

int main() {
  quest::initQuESTEnv();
  quest::reportQuESTEnv();

  quest::Qureg qureg = quest::createQureg(20);
  quest::reportQuregParams(qureg);

  quest::initPlusState(qureg);
  quest::reportQureg(qureg);

  quest::destroyQureg(qureg);
  quest::finalizeQuESTEnv();

  return 0;
}