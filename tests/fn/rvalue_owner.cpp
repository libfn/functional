// Copyright (c) 2026 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include <fn/and_then.hpp>
#include <fn/fail.hpp>
#include <fn/filter.hpp>
#include <fn/or_else.hpp>
#include <fn/recover.hpp>
#include <fn/transform.hpp>
#include <fn/transform_error.hpp>

#include <catch2/catch_all.hpp>

#include <type_traits>

// An owner that is an rvalue can give and cannot lend. The rule is one question - does the result
// lend, and does what the callback was handed expire with the carrier - asked by every operation
// whose callback is handed a piece of a carrier and whose result is stored in the new one. This
// file holds the operations against the shapes of that piece, so that an operation or a shape left
// out of the rule fails here.

namespace {

struct S final {
  int i;
};
struct Err final {};

constexpr int referent = 1;

// Results which lend, each from an object which outlives the call: the rule cannot tell that from a
// reference into the argument, and answers the same for both
using RA = fn::copack<int const &>;
constexpr auto ref = [](auto &&...) -> int const & { return referent; };
constexpr auto alt = [](auto &&...) { return RA{std::in_place_type<int const &>, referent}; };
template <typename C>
constexpr auto bind = [](auto &&...) { return C{std::in_place, std::in_place_type<int const &>, referent}; };
template <typename C>
constexpr auto bind_error = [](auto &&...) { return C{fn::unexpect, std::in_place_type<int const &>, referent}; };
template <typename C>
constexpr auto bind_just = [](auto &&...) { return C{RA{std::in_place_type<int const &>, referent}}; };
// ... and results which own what they hold
constexpr auto owned = [](auto &&...) { return fn::copack<int>{1}; };
constexpr auto pred = [](auto &&...) { return true; };

// Every operation, asked with a result which lends, of a carrier of category Q over the piece In.
// `refused` is what the rule answers; the static_assert which fails names the operation, and its
// instantiation names the piece.
template <typename In, bool refused, template <typename> typename Q> constexpr auto operations() -> bool
{
  using J = Q<fn::just<In>>;
  using O = Q<fn::optional<In>>;
  using EV = Q<fn::expected<In, Err>>;  // the callback reads the value ...
  using EE = Q<fn::expected<long, In>>; // ... or the error
  using EF = Q<fn::expected<In, RA>>;   // fail and filter store into the error side
  using ER = Q<fn::expected<RA, In>>;   // recover stores into the value side

  static_assert(fn::applicable_transform<decltype(ref), J> != refused);
  static_assert(fn::applicable_transform<decltype(alt), J> != refused);
  static_assert(fn::applicable_and_then<decltype(bind_just<fn::just<RA>>), J> != refused);
  static_assert(fn::applicable_and_then_across<decltype(bind<fn::optional<RA>>), J> != refused);

  static_assert(fn::applicable_transform<decltype(alt), O> != refused);
  static_assert(fn::applicable_and_then<decltype(bind<fn::optional<RA>>), O> != refused);

  static_assert(fn::applicable_transform<decltype(alt), EV> != refused);
  static_assert(fn::applicable_and_then<decltype(bind<fn::expected<RA, Err>>), EV> != refused);
  static_assert(fn::applicable_fail<decltype(ref), EF> != refused);
  static_assert(fn::applicable_filter<decltype(pred), decltype(ref), EF> != refused);

  static_assert(fn::applicable_transform_error<decltype(alt), EE> != refused);
  static_assert(fn::applicable_or_else<decltype(bind_error<fn::expected<long, RA>>), EE> != refused);
  static_assert(fn::applicable_recover<decltype(ref), ER> != refused);
  static_assert(fn::applicable_recover<decltype(alt), ER> != refused);

  // a result which owns what it holds is given, whatever the carrier
  static_assert(fn::applicable_transform<decltype(owned), J>);
  static_assert(fn::applicable_transform<decltype(owned), EV>);
  static_assert(fn::applicable_transform_error<decltype(owned), EE>);
  return true;
}

template <typename T> using rvalue = T;
template <typename T> using crvalue = T const;
template <typename T> using lvalue = T &;
template <typename T> using clvalue = T const &;

// A piece which owns something expires with an rvalue carrier, and with nothing else
template <typename In, bool owns> constexpr auto piece() -> bool
{
  return operations<In, owns, rvalue>() && operations<In, owns, crvalue>() //
         && operations<In, false, lvalue>() && operations<In, false, clvalue>();
}

} // namespace

TEST_CASE("an rvalue owner gives and does not lend", "[lifetime][reference]")
{
  SECTION("what a payload lends and owns")
  {
    // The two halves of the question are internal, and asked here directly: the table below states
    // what each piece owns by hand, so that it does not take the answer from what it tests.
    using fn::detail::_expiring;
    using fn::detail::_lent;
    using fn::detail::_owned;

    static_assert(_lent<int &> && not _owned<int &>);
    static_assert(not _lent<int> && _owned<int>);
    static_assert(_lent<fn::pack<int &, long>> && _owned<fn::pack<int &, long>>);
    static_assert(_lent<fn::pack<int &>> && not _owned<fn::pack<int &>>);
    static_assert(not _lent<fn::pack<int>> && _owned<fn::pack<int>>);
    static_assert(not _lent<fn::pack<>> && not _owned<fn::pack<>>);
    static_assert(_lent<fn::copack<int &>> && not _owned<fn::copack<int &>>);
    static_assert(_lent<fn::copack_for<int &, long>> && _owned<fn::copack_for<int &, long>>);
    static_assert(_lent<fn::copack<fn::pack<int &>>> && not _owned<fn::copack<fn::pack<int &>>>);
    // cv qualification is seen through ...
    static_assert(_lent<fn::copack<int &> const> && not _owned<fn::copack<int &> const>);
    static_assert(_owned<int const>);
    // ... and any other type is an opaque value, a carrier held as a payload included
    static_assert(not _lent<fn::just<int &>> && _owned<fn::just<int &>>);
    static_assert(not _lent<fn::optional<int &>> && _owned<fn::optional<int &>>);

    static_assert(_expiring<int &&> && _expiring<int const &&> && _expiring<int>);
    static_assert(not _expiring<int &> && not _expiring<int const &>);
    static_assert(_expiring<fn::pack<int &, long> &&>);
    static_assert(not _expiring<fn::pack<int &> &&>);
    static_assert(not _expiring<fn::copack<int &> &&>);
    SUCCEED();
  }

  SECTION("every operation, against every piece")
  {
    static_assert(piece<S, true>());
    static_assert(piece<fn::pack<S, int>, true>());
    static_assert(piece<fn::copack<S>, true>());
    static_assert(piece<fn::copack_for<S, long>, true>());
    // one owned alternative is enough: the callback's result is taken to lend from any of them
    static_assert(piece<fn::copack_for<S &, long>, true>());
    static_assert(piece<fn::copack<fn::pack<S &, int>>, true>());
    // a piece made of references only is a handle: it owns nothing, and lends in every category
    static_assert(piece<fn::pack<S &>, false>());
    static_assert(piece<fn::copack<S &>, false>());
    static_assert(piece<fn::copack_for<S &, long &>, false>());
    static_assert(piece<fn::copack<fn::pack<S &>>, false>());
    SUCCEED();
  }

  SECTION("a carrier of a reference")
  {
    // just<T&> and optional<T&> hand the callback their referent, which they do not own
    static_assert(fn::applicable_transform<decltype(ref), fn::just<S &>>);
    static_assert(fn::applicable_and_then<decltype(bind_just<fn::just<RA>>), fn::just<S &>>);
    static_assert(fn::applicable_transform<decltype(alt), fn::optional<S &>>);
    static_assert(fn::applicable_and_then<decltype(bind<fn::optional<RA>>), fn::optional<S &>>);
    SUCCEED();
  }

  SECTION("optional over a plain value keeps what std::optional keeps")
  {
    constexpr auto opt_ref = [](auto &&...) { return fn::optional<int const &>{referent}; };

    // a reference from transform, and an optional of a reference from and_then ...
    static_assert(fn::applicable_transform<decltype(ref), fn::optional<S>>);
    static_assert(fn::applicable_and_then<decltype(opt_ref), fn::optional<S>>);
    // ... and nothing else: not a copack by value, nor an optional of one
    static_assert(not fn::applicable_transform<decltype(alt), fn::optional<S>>);
    static_assert(not fn::applicable_and_then<decltype(bind<fn::optional<RA>>), fn::optional<S>>);
    // over one of the algebra's own shapes there is no standard optional to follow
    static_assert(not fn::applicable_transform<decltype(ref), fn::optional<fn::copack<S>>>);
    static_assert(not fn::applicable_and_then<decltype(opt_ref), fn::optional<fn::copack<S>>>);
    static_assert(not fn::applicable_and_then<decltype(opt_ref), fn::optional<fn::pack<S, int>>>);
    SUCCEED();
  }
}
