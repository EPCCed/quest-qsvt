//
// Created by Erich Essmann on 04/03/2025.
//
#include <quest.h>
#include <catch2/catch_session.hpp>

int main(int argc, char* argv[]) {
	// your setup ...
	initQuESTEnv();

	int result = Catch::Session().run(argc, argv);

	// your clean-up...
	if (isQuESTEnvInit() != 0) {
		finalizeQuESTEnv();
	}

	return result;
}
