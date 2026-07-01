module;

#include <cstdint>

export module qsvt.cli_driver:types;

export namespace qsvt::cli_driver {

enum class PostselectionMode : std::uint8_t { Auto, None, Odd, Even };

}  // namespace qsvt::cli_driver
