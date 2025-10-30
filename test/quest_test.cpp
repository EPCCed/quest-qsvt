//
// Created by Erich Essmann on 13/02/2025.
//
import quest;

auto main() -> int {
	quest::initQuESTEnv();
	quest::reportQuESTEnv();

	quest::Qureg qureg = quest::createQureg(24);
	quest::reportQuregParams(qureg);

	quest::initRandomPureState(qureg);
	quest::reportQureg(qureg);

	quest::destroyQureg(qureg);
	quest::finalizeQuESTEnv();

	return 0;
}