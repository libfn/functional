// Copyright (c) 2026 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include <fn/expected.hpp>

#include <utility>

struct Error final {};

// A result holding a reference, on either side, must not be bound from the value of a temporary
// expected.
void and_then_reference_result()
{
  using R = fn::expected<fn::copack<int const &>, Error>;
  using G = fn::expected<int, fn::copack_for<Error, int const &>>;
  constexpr auto alt = [](int const &i) { return R{fn::copack<int const &>{i}}; };
  constexpr auto err = [](int const &i) { return G{fn::unexpect, fn::copack_for<Error, int const &>{i}}; };
  int x = 1;
  fn::expected<int, Error> o{1};
  fn::expected<int, Error> const c{1};
  fn::expected<fn::copack<int>, Error> a{fn::copack<int>{1}};
  fn::expected<fn::copack<int &>, Error> r{fn::copack<int &>{x}};
  fn::expected<int, fn::copack<Error>> g{1};

  (void)o.and_then(alt);
  (void)std::move(r).and_then(alt);
#ifdef LIBFN_REJECT_and_then_rvalue_reference_alternative_result
  (void)std::move(o).and_then(alt);
#endif

  (void)c.and_then(alt);
#ifdef LIBFN_REJECT_and_then_crvalue_reference_alternative_result
  (void)std::move(c).and_then(alt);
#endif

  (void)a.and_then(alt);
#ifdef LIBFN_REJECT_and_then_rvalue_copack_reference_alternative_result
  (void)std::move(a).and_then(alt);
#endif

  (void)g.and_then(err);
#ifdef LIBFN_REJECT_and_then_rvalue_reference_error_result
  (void)std::move(g).and_then(err);
#endif

  // a cv-qualified copack and the elements of a pack are seen through
  using Q = fn::expected<fn::copack<int const &> const, Error>;
  using P = fn::expected<fn::pack<int const &>, Error>;
  constexpr auto qual = [](int const &i) { return Q{fn::copack<int const &>{i}}; };
  constexpr auto elem = [](int const &i) { return P{fn::as_pack<int const &>(i)}; };

  (void)o.and_then(qual);
#ifdef LIBFN_REJECT_and_then_rvalue_qualified_reference_alternative_result
  (void)std::move(o).and_then(qual);
#endif

  (void)o.and_then(elem);
#ifdef LIBFN_REJECT_and_then_rvalue_reference_element_result
  (void)std::move(o).and_then(elem);
#endif
}
