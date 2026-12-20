// Copyright (c) 2026 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include <util/refusing.hpp>

#include <fn/just.hpp>

#include <utility>

// A guard named <subject>_to_<fallback> holds a call on a <subject> just whose callback refuses
// the payload in that category: the call must not compile, rather than run the <fallback> overload.

void transform()
{
  fn::just<int> o{1};
  fn::just<int> const c{1};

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

void and_then()
{
  using R = fn::just<int>;
  fn::just<int> o{1};
  fn::just<int> const c{1};

  (void)o.and_then(refusing<R>{});
#ifdef LIBFN_REJECT_and_then_lvalue_to_clvalue
  (void)o.and_then(refusing<R, int &>{});
#endif

  (void)std::move(o).and_then(refusing<R>{});
#ifdef LIBFN_REJECT_and_then_rvalue_to_crvalue
  (void)std::move(o).and_then(refusing<R, int &&>{});
#endif
#ifdef LIBFN_REJECT_and_then_rvalue_to_clvalue
  (void)std::move(o).and_then(refusing<R, int &&, int const &&>{});
#endif

  (void)std::move(c).and_then(refusing<R>{});
#ifdef LIBFN_REJECT_and_then_crvalue_to_clvalue
  (void)std::move(c).and_then(refusing<R, int const &&>{});
#endif
}

// A reference result must not refer into the payload of a temporary just.
void transform_reference_result()
{
  constexpr auto cref = [](int const &i) -> int const & { return i; };
  fn::just<int> o{1};
  fn::just<int> const c{1};

  (void)o.transform(cref);
#ifdef LIBFN_REJECT_transform_rvalue_reference_result
  (void)std::move(o).transform(cref);
#endif

  (void)c.transform(cref);
#ifdef LIBFN_REJECT_transform_crvalue_reference_result
  (void)std::move(c).transform(cref);
#endif

  // a pack or a copack returned by value hands over the references it holds
  constexpr auto alt = [](int const &i) { return fn::copack<int const &>{i}; };
  constexpr auto elem = [](int const &i) { return fn::as_pack<int const &>(i); };

  (void)o.transform(alt);
#ifdef LIBFN_REJECT_transform_rvalue_reference_alternative_value_result
  (void)std::move(o).transform(alt);
#endif

  (void)o.transform(elem);
#ifdef LIBFN_REJECT_transform_rvalue_reference_element_value_result
  (void)std::move(o).transform(elem);
#endif
}

// A result holding a reference must not be bound from the payload of a temporary just.
void and_then_reference_result()
{
  constexpr auto cref = [](int const &i) { return fn::just<int const &>{i}; };
  constexpr auto alt = [](int const &i) { return fn::choice<int const &>{i}; };
  fn::just<int> o{1};
  fn::just<int> const c{1};

  (void)o.and_then(cref);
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

  constexpr auto elem = [](int const &i) { return fn::just<fn::pack<int const &>>{fn::as_pack<int const &>(i)}; };

  (void)o.and_then(elem);
#ifdef LIBFN_REJECT_and_then_rvalue_reference_element_result
  (void)std::move(o).and_then(elem);
#endif

  // a carrier held as a payload is an opaque value: what it lends is not seen
  (void)std::move(o).and_then([](int const &i) { return fn::just<fn::just<int const &>>{fn::just<int const &>{i}}; });
}

// just<copack<>> has no alternative to hold.
void transform_empty_copack_result()
{
  fn::just<int> o{1};

  (void)o.transform([](int) { return fn::copack<int>{0}; });
#ifdef LIBFN_REJECT_transform_empty_copack_result
  (void)o.transform([](int) -> fn::copack<> { throw 0; });
#endif
}

// The callback must return a just: the member is the carrier's own bind.
void and_then_not_just()
{
  fn::just<int> o{1};

  (void)o.and_then([](int) { return fn::just{0}; });
#ifdef LIBFN_REJECT_and_then_value_result
  (void)o.and_then([](int) { return 0; });
#endif
}
