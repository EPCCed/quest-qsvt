// Catch2 entry point for tests that need an initialized QuEST environment.
#include <quest.h>

#include <catch2/catch_session.hpp>

int main(int argc, char* argv[]) {
	initQuESTEnv();
	auto const result = Catch::Session().run(argc, argv);
	if (isQuESTEnvInit() != 0)
		finalizeQuESTEnv();
	return result;
}
