#include "api_0_3.hpp"
#include "frozen_adapter_main.hpp"

int main(int argc, char* argv[]) {
	return test::nlft_bench::frozen_adapter::run<
			test::nlft_bench::frozen_adapter::Api03>(argc, argv);
}
