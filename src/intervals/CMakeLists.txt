add_library(intervals)

add_library(quest_qsvt::intervals ALIAS intervals)
target_link_libraries(
	intervals
	PUBLIC fmt::fmt-header-only Boost::mp11 Boost::hana Boost::multiprecision
	PRIVATE quest_qsvt_options quest_qsvt_warnings
)
target_compile_features(intervals PUBLIC cxx_std_23)

if(CMAKE_CXX_COMPILER_ID MATCHES "^(GNU|Clang|AppleClang)$")
	target_compile_options(intervals PUBLIC -frounding-math)
else()
	message(
		FATAL_ERROR
			"quest_qsvt intervals requires strict directed-rounding support. "
			"Supported CXX compiler IDs are GNU, Clang, and AppleClang."
	)
endif()

target_sources(
	intervals
	PUBLIC FILE_SET
				 intervals_headers
				 TYPE
				 HEADERS
				 BASE_DIRS
				 include
				 FILES
				 include/intervals.hpp
				 include/intervals/arithmetic.hpp
				 include/intervals/constraints.hpp
				 include/intervals/core.hpp
				 include/intervals/decorated.hpp
				 include/intervals/decorated_arithmetic.hpp
				 include/intervals/decorated_math.hpp
				 include/intervals/decorations.hpp
				 include/intervals/detail/rounded_arithmetic.hpp
				 include/intervals/detail/scalar.hpp
				 include/intervals/extended_arithmetic.hpp
				 include/intervals/format.hpp
				 include/intervals/interval_union.hpp
				 include/intervals/math.hpp
				 include/intervals/parse.hpp
				 include/intervals/parse/endpoints.hpp
				 include/intervals/parse/entry.hpp
				 include/intervals/parse/exactness.hpp
				 include/intervals/parse/ordering.hpp
				 include/intervals/parse/rationals.hpp
				 include/intervals/parse/tokens.hpp
				 include/intervals/parse/types.hpp
				 include/intervals/rounding.hpp
				 include/intervals/set.hpp
				 include/intervals/set_ops.hpp
				 include/intervals/logic.hpp
				 include/intervals/sign.hpp
				 include/intervals/traits.hpp
				 include/intervals/version.hpp
	PRIVATE src/intervals.cpp
)
