// loader_common.cpp
#include "loader_common.hpp"
#include <fmt/format.h>
#include <fmt/std.h>

using namespace utils::loader;

auto fmt::formatter<SciPyFormat>::format(utils::loader::SciPyFormat v,
                                         format_context& ctx) const {
	return fmt::formatter<std::string_view>::format(to_string(v), ctx);
}

auto fmt::formatter<ScalarKind>::format(utils::loader::ScalarKind v,
                                        format_context& ctx) const {
	return fmt::formatter<std::string_view>::format(dtype_name(v), ctx);
}
auto fmt::formatter<IoError>::format(utils::loader::IoError v,
                                     format_context& ctx) const {
	return fmt::formatter<std::string_view>::format(to_string(v), ctx);
}
auto fmt::formatter<NpzSparseError>::format(utils::loader::NpzSparseError v,
                                            format_context& ctx) const {
	return fmt::formatter<std::string_view>::format(to_string(v), ctx);
}
auto fmt::formatter<H5SparseError>::format(utils::loader::H5SparseError v,
                                           format_context& ctx) const {
	return fmt::formatter<std::string_view>::format(to_string(v), ctx);
}

// auto fmt::formatter<utils::loader::Error>::format(utils::loader::Error& e,
//                                                   format_context& ctx) const
// 		-> decltype(ctx.out()) {
// 	auto out = ctx.out();
// 	std::visit(
// 			[&](auto const& v) -> void {
// 				using data_type =
// 						std::remove_const_t<std::remove_reference_t<decltype(v)>>;
// 				// when calling here, I don't know to allow the "parse" of it to happen!
// 				out = formatter<data_type>().format(v, ctx);
// 			},
// 			e);
// 	return out;
// }
