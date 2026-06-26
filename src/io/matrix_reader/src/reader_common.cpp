// loader_common.cpp
module;
#include <fmt/format.h>
#include <fmt/std.h>

module io.matrix.core;

using namespace utils::reader;

auto fmt::formatter<SciPyFormat>::format(utils::reader::SciPyFormat v,
                                         format_context& ctx) const {
	return fmt::formatter<std::string_view>::format(to_string(v), ctx);
}

auto fmt::formatter<ScalarKind>::format(utils::reader::ScalarKind v,
                                        format_context& ctx) const {
	return fmt::formatter<std::string_view>::format(dtype_name(v), ctx);
}
auto fmt::formatter<IoError>::format(utils::reader::IoError v,
                                     format_context& ctx) const {
	return fmt::formatter<std::string_view>::format(to_string(v), ctx);
}
auto fmt::formatter<NpzSparseError>::format(utils::reader::NpzSparseError v,
                                            format_context& ctx) const {
	return fmt::formatter<std::string_view>::format(to_string(v), ctx);
}
auto fmt::formatter<H5SparseError>::format(utils::reader::H5SparseError v,
                                           format_context& ctx) const {
	return fmt::formatter<std::string_view>::format(to_string(v), ctx);
}

auto fmt::formatter<utils::reader::Error>::format(utils::reader::Error& e,
                                                  format_context& ctx) const
		-> decltype(ctx.out()) {
	auto out = ctx.out();
	std::visit(
			[&]<typename T0>(T0 const& v) -> void {
				using data_type =
						std::remove_const_t<std::remove_reference_t<T0>>;
				// when calling here, I don't know to allow the "parse" of it to happen!
				out = formatter<data_type>().format(v, ctx);
			},
			e);
	return out;
}
