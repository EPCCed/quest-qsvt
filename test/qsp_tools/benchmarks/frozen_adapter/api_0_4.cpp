#include "api_0_4.hpp"
#include "frozen_adapter_main.hpp"

int main(int argc, char* argv[]) {
	return test::nlft_bench::frozen_adapter::run<
			test::nlft_bench::frozen_adapter::Api04>(argc, argv);
}
