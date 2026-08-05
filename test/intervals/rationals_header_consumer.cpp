#include <intervals/parse/rationals.hpp>

int main() {
	auto const parsed =
			quest_qsvt::intervals::detail::parse_finite_rational("  -1.25 ");
	if (!parsed) {
		return 1;
	}

	return parsed->numerator == 125 && parsed->denominator == 100 &&
	               parsed->negative
	           ? 0
	           : 2;
}
