#include "certified_remez_retention_test_support.hpp"

TEST_CASE("Sequenced function composition retains a nonconverged certified Remez candidate",
          "[unit][approximation_review][certified_remez_retention]") {
	approximation_retention_test::check_retention(qsp_tools::execution::SequencedExecutor{});
}
