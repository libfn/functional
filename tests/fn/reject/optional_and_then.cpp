// Copyright (c) 2026 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include <fn/optional.hpp>

#include <utility>

// A branch result holding a reference must not be bound from an alternative of a temporary
// optional over a copack. A plain value follows std::optional, which keeps such a result.
void and_then_reference_result()
{
  constexpr auto cref = [](int const &i) { return fn::optional<int const &>{i}; };
  constexpr auto alt = [](int const &i) { return fn::optional<fn::copack<int const &>>{fn::copack<int const &>{i}}; };
  int x = 1;
  fn::optional<fn::copack<int>> o{fn::copack<int>{1}};
  fn::optional<fn::copack<int>> const c{fn::copack<int>{1}};
  fn::optional<fn::copack<int &>> r{fn::copack<int &>{x}};
  fn::optional<int> p{1};

  (void)o.and_then(cref);
  (void)std::move(r).and_then(cref);
  (void)std::move(p).and_then(cref);
#ifdef LIBFN_REJECT_and_then_rvalue_reference_result
  (void)std::move(o).and_then(cref);
#endif

  (void)c.and_then(cref);
#ifdef LIBFN_REJECT_and_then_crvalue_reference_result
  (void)std::move(c).and_then(cref);
#endif

  (void)o.and_then(alt);
#ifdef LIBFN_REJECT_and_then_rvalue_reference_alternative_result
  (void)std::move(o).and_then(alt);
#endif
}
