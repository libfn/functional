// Copyright (c) 2026 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include <fn/copack.hpp>
#include <fn/expected.hpp>
#include <fn/just.hpp>
#include <fn/optional.hpp>
#include <fn/pack.hpp>

struct Error {};

// A volatile pack or copack is no pack to the library: it is never expanded and cannot be read.
// It is refused wherever one could otherwise be stored as an opaque value, so that nothing comes
// to depend on that. Each control stores a volatile scalar, or the same shape unqualified.

void referent()
{
  static int volatile vi = 1;
  [[maybe_unused]] static fn::pack<int> volatile vp{1};
  [[maybe_unused]] static fn::copack<int> volatile vc{1};

  (void)fn::just<int volatile &>{vi};
#ifdef LIBFN_REJECT_just_volatile_pack_referent
  (void)fn::just<fn::pack<int> volatile &>{vp};
#endif
#ifdef LIBFN_REJECT_just_volatile_copack_referent
  (void)fn::just<fn::copack<int> volatile &>{vc};
#endif

  (void)fn::optional<int volatile &>{vi};
#ifdef LIBFN_REJECT_optional_volatile_pack_referent
  (void)fn::optional<fn::pack<int> volatile &>{vp};
#endif
}

void alternative_and_element()
{
  static_assert(fn::copack_for<int, int volatile &>::size == 2);
#ifdef LIBFN_REJECT_copack_volatile_pack_alternative
  static_assert(fn::copack_for<int, fn::pack<int> volatile &>::size == 2);
#endif

  static_assert(fn::pack<int, int volatile &>::size == 2);
#ifdef LIBFN_REJECT_pack_volatile_pack_element
  static_assert(fn::pack<int, fn::pack<int> volatile &>::size == 2);
#endif
}

void payload()
{
  static_assert(sizeof(fn::optional<fn::pack<int>>) > 0);
#ifdef LIBFN_REJECT_optional_volatile_pack_payload
  static_assert(sizeof(fn::optional<fn::pack<int> volatile>) > 0);
#endif

  static_assert(sizeof(fn::expected<fn::copack<int>, Error>) > 0);
#ifdef LIBFN_REJECT_expected_volatile_copack_payload
  static_assert(sizeof(fn::expected<fn::copack<int> volatile, Error>) > 0);
#endif
}
