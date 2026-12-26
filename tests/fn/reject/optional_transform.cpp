// Copyright (c) 2026 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include <util/refusing.hpp>

#include <fn/optional.hpp>

#include <utility>

// A guard named <subject>_to_<fallback> holds a call on a <subject> optional whose callback refuses
// the value in that category: the call must not compile, rather than run the <fallback> overload.

void transform()
{
  fn::optional<int> o{1};
  fn::optional<int> const c{1};

  (void)o.transform(refusing<int>{});
#ifdef LIBFN_REJECT_transform_lvalue_to_clvalue
  (void)o.transform(refusing<int, int &>{});
#endif

  (void)std::move(o).transform(refusing<int>{});
#ifdef LIBFN_REJECT_transform_rvalue_to_crvalue
  (void)std::move(o).transform(refusing<int, int &&>{});
#endif
#ifdef LIBFN_REJECT_transform_rvalue_to_clvalue
  (void)std::move(o).transform(refusing<int, int &&, int const &&>{});
#endif

  (void)std::move(c).transform(refusing<int>{});
#ifdef LIBFN_REJECT_transform_crvalue_to_clvalue
  (void)std::move(c).transform(refusing<int, int const &&>{});
#endif
}

// A copack value is handed to copack::transform in the optional's own category.
void transform_copack()
{
  fn::optional<fn::copack<int>> o{fn::copack<int>{1}};

  (void)std::move(o).transform(refusing<int>{});
#ifdef LIBFN_REJECT_transform_copack_rvalue_to_clvalue
  (void)std::move(o).transform(refusing<int, int &&, int const &&>{});
#endif
}

// A reference result must not refer into an alternative of a temporary optional's copack.
void transform_copack_reference_result()
{
  constexpr auto cref = [](int const &i) -> int const & { return i; };
  fn::optional<fn::copack<int>> o{fn::copack<int>{1}};
  fn::optional<fn::copack<int>> const c{fn::copack<int>{1}};

  (void)o.transform(cref);
#ifdef LIBFN_REJECT_transform_copack_rvalue_reference_result
  (void)std::move(o).transform(cref);
#endif

  (void)c.transform(cref);
#ifdef LIBFN_REJECT_transform_copack_crvalue_reference_result
  (void)std::move(c).transform(cref);
#endif
}

template <class S, class F>
concept can_transform = requires(S s, F f) { s.transform(f); };

// The member asserts what it requires: a non-invocable callback is a hard error even in a dependent
// requires-expression, and fn::applicable_transform answers instead.
void transform_not_invocable()
{
  static_assert(can_transform<fn::optional<int>, refusing<int>>);
#ifdef LIBFN_REJECT_transform_not_invocable
  (void)can_transform<fn::optional<int>, int>;
#endif
}

// A copack returned by value hands the references it holds to the result, which must not be made
// from the value of a temporary optional. A reference result is kept, as std::optional keeps it.
void transform_reference_holding_result()
{
  constexpr auto alt = [](int const &i) { return fn::copack<int const &>{i}; };
  constexpr auto ref = [](int const &i) -> int const & { return i; };
  fn::optional<int> o{1};

  (void)o.transform(alt);
  (void)std::move(o).transform(ref);
#ifdef LIBFN_REJECT_transform_rvalue_reference_alternative_value_result
  (void)std::move(o).transform(alt);
#endif
}
