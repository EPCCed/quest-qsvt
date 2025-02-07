//
// Created by Erich Essmann on 07/02/2025.
//
module;

#include <fmt/format.h>
#include <spdlog/spdlog.h>
#include <string_view>
#include <Eigen/Dense>

module qsp_tools;  // Indicates that this file is part of module 'hello'

namespace qsp_tools {
void say_hello() {
  fmt::println("Hello, world from a module using .ixx as the interface extension!");
}

template <typename derived_t, template <typename> class skill_t>
struct base_skill {
  // Provide convenient access to the final derived type
  derived_t& get_underlying() { return static_cast<derived_t&>(*this); };

  derived_t const& get_underlying() const { return static_cast<derived_t const&>(*this); };

};


/***********************************************
 * QSP Options
 ***********************************************/

struct qsp_options
{
  int    max_iter    = 100000;
  double criteria    = 1e-12;
  bool   target_pre  = true;    // mirror QSP_CM.m's behavior
  bool   print       = true;
  int    it_print    = 1000;
};

/// Holds the polynomial coefficients, parity, phase vector, etc.
struct qsp_data
{
  // The polynomial Chebyshev coefficients
  std::vector<double> coef{}; // size d

  // 0 => even, 1 => odd
  int parity = 0;

  // The "reduced" QSP phase vector
  std::vector<double> phi{}; // size d

  // Options
  qsp_options opts;
};

/***********************************************
 *  Loggable skill
 ***********************************************/
template <typename derived_t>
struct loggable_skill : base_skill<derived_t, loggable_skill>
{
  void log_info(const std::string_view msg) const
  {
    auto const& self = this->get_underlying();
    spdlog::info("{}", msg);
  }

  // Example: log warning
  void log_warn(const std::string_view& msg) const
  {
    spdlog::warn("{}", msg);
  }
};

/***********************************************
 * The "solver_type" aggregator
 ***********************************************/
template <
    typename underlying_t,
    typename phantom_tag_t,
    template<typename> class... skills
>
class solver_type
  : public skills<solver_type<underlying_t, phantom_tag_t, skills...>>...
{
  public:
  using self_t = solver_type<underlying_t, phantom_tag_t, skills...>;

  // The data we solve with
  underlying_t data;

  // constructor
  explicit solver_type(const underlying_t& d)
      : data(d)
  {}

  // Provide a method that calls the CRTP-based solver method
  void run_solver()
  {
    // If we want to run the contraction mapping approach:
    auto final_phi = this->solve_impl();

    // In real usage, do something with final_phi or store it in data.phi
    // data.phi = final_phi;  (already done inside solve)
  }
};



}