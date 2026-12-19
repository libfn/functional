// Copyright (c) 2026 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include <fn/expected.hpp>

#include <utility>

struct Error final {
  int code;
};

// A result holding a reference, on either side, must not be bound from the error of a temporary
// expected.
void or_else_reference_result()
{
  using G = fn::expected<int, fn::copack<int const &>>;
  using R = fn::expected<fn::copack_for<int, int const &>, Error>;
  constexpr auto err = [](Error const &e) { return G{fn::unexpect, fn::copack<int const &>{e.code}}; };
  constexpr auto val
      = [](Error const &e) { return R{fn::copack_for<int, int const &>{std::in_place_type<int const &>, e.code}}; };
  fn::expected<int, Error> o{1};
  fn::expected<int, Error> const c{1};
  fn::expected<int, fn::copack<Error>> g{1};
  fn::expected<fn::copack<int>, Error> v{fn::copack<int>{1}};

  (void)o.or_else(err);
#ifdef LIBFN_REJECT_or_else_rvalue_reference_error_result
  (void)std::move(o).or_else(err);
#endif

  (void)c.or_else(err);
#ifdef LIBFN_REJECT_or_else_crvalue_reference_error_result
  (void)std::move(c).or_else(err);
#endif

  (void)g.or_else(err);
#ifdef LIBFN_REJECT_or_else_rvalue_copack_reference_error_result
  (void)std::move(g).or_else(err);
#endif

  (void)v.or_else(val);
#ifdef LIBFN_REJECT_or_else_rvalue_reference_value_result
  (void)std::move(v).or_else(val);
#endif
}
