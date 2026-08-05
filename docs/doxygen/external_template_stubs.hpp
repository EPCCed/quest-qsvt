/**
 * @file
 * @brief Doxygen-only declarations for external primary templates.
 *
 * The project documents its public specializations without traversing vendor
 * sources. These declarations provide only the primary-template context the
 * native parser needs; they are not compiled or installed.
 */
#pragma once

namespace autodiff::detail {
template <typename T>
struct ArithmeticTraits;
}

namespace glz {
template <typename T>
struct meta;

template <typename... T>
constexpr int enumerate(T&&...);
}
