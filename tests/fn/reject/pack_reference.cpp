// Copyright (c) 2026 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include <fn/copack.hpp>
#include <fn/pack.hpp>

#include <utility>

// A reference element must not bind to a temporary, an xvalue of the referent type included.
void bind_temporary()
{
  int x = 1;
  long l = 2;

  (void)fn::pack<int const &>{x};
#ifdef LIBFN_REJECT_bind_prvalue
  (void)fn::pack<int const &>{42};
#endif
#ifdef LIBFN_REJECT_bind_xvalue
  (void)fn::pack<int const &>{std::move(x)};
#endif

  // the conversion widens, since braces refuse a narrowing one whatever the holder
  (void)fn::pack<long const &>{l};
#ifdef LIBFN_REJECT_bind_converted
  (void)fn::pack<long const &>{x};
#endif

  // a named pack is refused too, although the language would extend the temporary's lifetime: the
  // refusal is decided on types, as optional<T&> decides it
  [[maybe_unused]] fn::pack<int const &, long> named{x, 1L};
#ifdef LIBFN_REJECT_bind_named
  [[maybe_unused]] fn::pack<int const &, long> extended{42, 1L};
#endif
}

// A pack alternative constructed in place is initialized by the same braces.
void bind_temporary_in_alternative()
{
  using P = fn::pack<int const &>;
  int x = 1;

  (void)fn::copack<P>{std::in_place_type<P>, x};
#ifdef LIBFN_REJECT_bind_prvalue_in_alternative
  (void)fn::copack<P>{std::in_place_type<P>, 42};
#endif
}
