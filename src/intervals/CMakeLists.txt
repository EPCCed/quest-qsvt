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
				 intervals_modules
				 TYPE
				 CXX_MODULES
				 BASE_DIRS
				 include
				 FILES
				 include/intervals.ixx
				 include/intervals/arithmetic.ixx
				 include/intervals/constraints.ixx
				 include/intervals/core.ixx
				 include/intervals/decorated.ixx
				 include/intervals/decorated_arithmetic.ixx
				 include/intervals/decorated_math.ixx
				 include/intervals/decorations.ixx
				 include/intervals/detail/rounded_arithmetic.ixx
				 include/intervals/detail/scalar.ixx
				 include/intervals/format.ixx
				 include/intervals/math.ixx
				 include/intervals/parse.ixx
				 include/intervals/parse/endpoints.ixx
				 include/intervals/parse/entry.ixx
				 include/intervals/parse/exactness.ixx
				 include/intervals/parse/ordering.ixx
				 include/intervals/parse/rationals.ixx
				 include/intervals/parse/tokens.ixx
				 include/intervals/parse/types.ixx
				 include/intervals/rounding.ixx
				 include/intervals/set.ixx
				 include/intervals/set_ops.ixx
				 include/intervals/logic.ixx
				 include/intervals/sign.ixx
				 include/intervals/traits.ixx
				 include/intervals/version.ixx
	PRIVATE src/intervals.cpp
)

if(OpenMP_FOUND)
	target_link_libraries(intervals PUBLIC OpenMP::OpenMP_CXX)
endif()
if(MPI_FOUND)
	target_link_libraries(intervals PUBLIC MPI::MPI_CXX)
endif()