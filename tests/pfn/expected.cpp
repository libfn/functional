// Copyright (c) 2025 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include "catch2/catch_test_macros.hpp"

// Wrappers include the appropriate header and set PFN_TEST_SUBJECT to fn or std.
#ifndef PFN_TEST_NESTED

#include <pfn/expected.hpp>

#define PFN_TEST_SUBJECT pfn

#endif
#include <util/helper_types.hpp>

#include <catch2/catch_all.hpp>

#include <initializer_list>
#include <memory>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

// At global scope, the using-declaration for unexpected would conflict with
// the function declared by MSVC's <eh.h> in C++20 mode.
namespace expected_suite {

using PFN_TEST_SUBJECT::bad_expected_access;
using PFN_TEST_SUBJECT::expected;
using PFN_TEST_SUBJECT::unexpect;
using PFN_TEST_SUBJECT::unexpect_t;
using PFN_TEST_SUBJECT::unexpected;

enum Error { unknown = 1, file_not_found = 5 };

struct greedy_t {
  greedy_t() = delete;
  greedy_t(greedy_t const &) = delete;
  greedy_t(greedy_t &&) = delete;
  template <class U> constexpr greedy_t(U &&) noexcept {}
};

namespace {

struct monadic_copy_only {
  int value;
  constexpr explicit monadic_copy_only(int v = 0) noexcept : value(v) {}
  constexpr monadic_copy_only(monadic_copy_only const &) noexcept = default;
  monadic_copy_only(monadic_copy_only &&) = delete;
  monadic_copy_only(monadic_copy_only const &&) = delete;
};

struct monadic_move_only {
  monadic_move_only() = default;
  monadic_move_only(monadic_move_only const &) = delete;
  monadic_move_only(monadic_move_only &&) = default;
};

template <class R> struct monadic_lvalue_callback {
  constexpr R operator()(int const &) const noexcept { return R{}; }
  R operator()(int const &&) const = delete;
};

template <class O, class F>
concept has_and_then = requires(O &&o, F &&f) { std::forward<O>(o).and_then(std::forward<F>(f)); };
template <class O, class F>
concept has_or_else = requires(O &&o, F &&f) { std::forward<O>(o).or_else(std::forward<F>(f)); };
template <class O, class F>
concept has_transform = requires(O &&o, F &&f) { std::forward<O>(o).transform(std::forward<F>(f)); };
template <class O, class F>
concept has_transform_error = requires(O &&o, F &&f) { std::forward<O>(o).transform_error(std::forward<F>(f)); };

// Result-construction noexcept tests exclude the fn wrappers, whose fixes are separate work (#436).
struct monadic_result_error {};

template <bool CopyNoexcept, bool MoveNoexcept> struct monadic_result {
  int value;
  bool fail;
  constexpr explicit monadic_result(int v, bool throws = false) noexcept : value(v), fail(throws) {}
  constexpr monadic_result(monadic_result const &other) noexcept(CopyNoexcept) : value(other.value), fail(other.fail)
  {
    if constexpr (not CopyNoexcept)
      if (fail)
        throw monadic_result_error{};
  }
  constexpr monadic_result(monadic_result &&other) noexcept(MoveNoexcept) : value(other.value), fail(other.fail)
  {
    if constexpr (not MoveNoexcept)
      if (fail)
        throw monadic_result_error{};
  }
};

template <bool Recover, class S, class F>
  requires(not Recover)
constexpr auto monadic_operation(S &&source,
                                 F &&fn) noexcept(noexcept(std::forward<S>(source).and_then(std::forward<F>(fn))))
{
  return std::forward<S>(source).and_then(std::forward<F>(fn));
}

template <bool Recover, class S, class F>
  requires Recover
constexpr auto monadic_operation(S &&source,
                                 F &&fn) noexcept(noexcept(std::forward<S>(source).or_else(std::forward<F>(fn))))
{
  return std::forward<S>(source).or_else(std::forward<F>(fn));
}

template <bool Error, class R, class... Args> constexpr R make_monadic_result(Args &&...args)
{
  if constexpr (Error)
    return R(unexpect, std::forward<Args>(args)...);
  else
    return R(std::in_place, std::forward<Args>(args)...);
}

template <class O, bool Recover, bool Extension> void check_monadic_result_references()
{
  auto check_source = []<class S> {
    auto check_result = []<class Ref, bool Nothrow> {
      using R = std::remove_cvref_t<Ref>;
      static_assert(not Extension || std::is_nothrow_constructible_v<R, Ref> == Nothrow);
      constexpr auto read_result = [](R const &result) {
        if constexpr (Recover)
          return result.error().value;
        else
          return result->value;
      };
      constexpr auto make_source = []<bool Active> {
        if constexpr (Recover == Active)
          return O(unexpect, 5);
        else
          return O();
      };
      constexpr auto succeeds = [=] {
        O source = make_source.template operator()<true>();
        O bypass = make_source.template operator()<false>();
        R returned = make_monadic_result<Recover, R>(7);
        auto fn = [&returned](auto &&...) noexcept -> Ref { return static_cast<Ref>(returned); };
        static_assert(not Extension || noexcept(monadic_operation<Recover>(std::declval<S>(), fn)) == Nothrow);
        auto result = monadic_operation<Recover>(static_cast<S>(source), fn);
        auto unchanged = monadic_operation<Recover>(static_cast<S>(bypass), fn);
        return result.has_value() != Recover && read_result(result) == 7 && read_result(returned) == 7
               && source.has_value() != Recover && unchanged.has_value() == Recover;
      };
      static_assert(succeeds());
      CHECK(succeeds());
      if constexpr (not Nothrow) {
        O source = make_source.template operator()<true>();
        O bypass = make_source.template operator()<false>();
        R returned = make_monadic_result<Recover, R>(7, true);
        auto fn = [&returned](auto &&...) noexcept -> Ref { return static_cast<Ref>(returned); };
        CHECK_THROWS_AS(monadic_operation<Recover>(static_cast<S>(source), fn), monadic_result_error);
        CHECK(source.has_value() != Recover);
        if constexpr (Recover)
          CHECK(source.error() == 5);
        else if constexpr (not std::is_void_v<typename O::value_type>)
          CHECK(*source == 0);
        CHECK(read_result(returned) == 7);
        CHECK(monadic_operation<Recover>(static_cast<S>(bypass), fn).has_value() == Recover);
      }
    };
    using Copy = std::conditional_t<Recover, expected<typename O::value_type, monadic_result<false, true>>,
                                    expected<monadic_result<false, true>, int>>;
    using Move = std::conditional_t<Recover, expected<typename O::value_type, monadic_result<true, false>>,
                                    expected<monadic_result<true, false>, int>>;
    check_result.template operator()<Copy &, false>();
    check_result.template operator()<Copy const &, false>();
    check_result.template operator()<Copy &&, true>();
    check_result.template operator()<Copy const &&, false>();
    check_result.template operator()<Move &, true>();
    check_result.template operator()<Move &&, false>();
  };
  check_source.template operator()<O &>();
  check_source.template operator()<O const &>();
  check_source.template operator()<O &&>();
  check_source.template operator()<O const &&>();
}

// MSVC 19.52 reports a closure type redefinition (C2011) when this check
// is wrapped in a lambda inside check_monadic_prvalue.
template <class O, bool Recover, bool Extension> constexpr bool run_monadic_prvalue()
{
  using R = std::conditional_t<Recover, expected<typename O::value_type, helper_immovable>,
                               expected<helper_immovable, int>>;
  static_assert(not std::is_copy_constructible_v<R> && not std::is_move_constructible_v<R>);
  O source = [] {
    if constexpr (Recover)
      return O(unexpect, 5);
    else
      return O();
  }();
  auto fn = [](auto &&...) noexcept -> R { return make_monadic_result<Recover, R>(helper_list_t{}, 7); };
  auto cfn = [](auto &&...) noexcept -> R const { return make_monadic_result<Recover, R>(helper_list_t{}, 9); };
  static_assert(not Extension || noexcept(monadic_operation<Recover>(source, fn)));
  static_assert(not Extension || noexcept(monadic_operation<Recover>(source, cfn)));
  auto result = monadic_operation<Recover>(source, fn);
  auto const_result = monadic_operation<Recover>(std::move(source), cfn);
  if constexpr (Recover)
    return not result && result.error().v == 7 && not const_result && const_result.error().v == 9;
  else
    return result && result->v == 7 && const_result && const_result->v == 9;
}

template <class O, bool Recover, bool Extension> void check_monadic_prvalue()
{
  static_assert(run_monadic_prvalue<O, Recover, Extension>());
  CHECK(run_monadic_prvalue<O, Recover, Extension>());
}

} // namespace

TEST_CASE("bad_expected_access", "[expected][polyfill][bad_expected_access]")
{
#ifndef PFN_TEST_VALIDATION
  // std's what() message is implementation-defined ([expected.badaccess]); only pfn pins it, so the
  // validation build instead just checks what() returns a non-empty string at the two sites below.
  std::string const e1 = "bad access to expected";
#endif

  SECTION("bad_expected_access<void>")
  {
    struct T : bad_expected_access<void> {};

    static_assert(noexcept(T{}));
    T a;
    static_assert(noexcept(T{a}));
    static_assert(noexcept(T{std::move(a)}));
    static_assert(noexcept(a.what()));
    static_assert(std::is_same_v<decltype(a.what()), char const *>);
    SECTION("constructors and assignment")
    {
      T a1 = [&]() -> T & { return a; }();
      CHECK(a.what() == a1.what());
      T a2 = [&]() -> T && { return std::move(a); }();
      CHECK(a.what() == a2.what());
      T a3 = [&]() -> T const & { return a; }();
      CHECK(a.what() == a3.what());
      T a4 = [&]() -> T const && { return std::move(a); }();
      CHECK(a.what() == a4.what());

      a = [&]() -> T & { return a; }();
      CHECK(T{}.what() == a.what());
      a = [&]() -> T && { return std::move(a); }();
      CHECK(T{}.what() == a.what());
      a = [&]() -> T const & { return a; }();
      CHECK(T{}.what() == a.what());
      a = [&]() -> T const && { return std::move(a); }();
      CHECK(T{}.what() == a.what());
    }
    std::string const tmp = a.what();
#ifdef PFN_TEST_VALIDATION
    CHECK(not tmp.empty());
#else
    CHECK(tmp.substr(0, e1.size()) == e1);
#endif

    T const b;
    CHECK(&decltype(a)::what == &decltype(b)::what);
    CHECK(a.what() == b.what());

    static_assert(noexcept(T{b}));
    static_assert(noexcept(T{std::move(b)}));
    static_assert(noexcept(b.what()));
    static_assert(std::is_same_v<decltype(b.what()), char const *>);
  }

  SECTION("bad_expected_access<E>")
  {
    using T = bad_expected_access<helper>;
    static_assert(std::is_base_of_v<bad_expected_access<void>, T>);

    SECTION("type and noexcept")
    {
      T a{12};
      static_assert(noexcept(T{a}));
      static_assert(noexcept(T{std::move(a)}));
      static_assert(noexcept(a.what()));
      static_assert(std::is_same_v<decltype(a.what()), char const *>);
      static_assert(std::is_same_v<decltype(a.error()), helper &>);
      static_assert(std::is_same_v<decltype(std::move(a).error()), helper &&>);
    }

    SECTION("copy/move constructors")
    {
      T b{1};

      SECTION("lval")
      {
        b.error().v = 11;
        T c = b;
        CHECK(c.error().v == 11 * from_lval_const);
      }

      SECTION("lval const")
      {
        b.error().v = 13;
        T c = std::as_const(b);
        CHECK(c.error().v == 13 * from_lval_const);
      }

      SECTION("rval cont")
      {
        b.error().v = 19;
        T c = std::move(std::as_const(b));
        CHECK(c.error().v == 19 * from_lval_const);
      }

      SECTION("rval")
      {
        b.error().v = 17;
        T c = std::move(b);
        CHECK(c.error().v == 17 * from_rval);
      }
    }

    SECTION("assignment")
    {
      T a{12};
      T b{1};

      SECTION("lval")
      {
        b.error().v = 11;
        a = b;
        CHECK(a.error().v == 11 * from_lval_const);
      }

      SECTION("lval const")
      {
        b.error().v = 13;
        a = std::as_const(b);
        CHECK(a.error().v == 13 * from_lval_const);
      }

      SECTION("rval const")
      {
        b.error().v = 19;
        a = std::move(std::as_const(b));
        CHECK(a.error().v == 19 * from_lval_const);
      }

      SECTION("rval")
      {
        b.error().v = 17;
        a = std::move(b);
        CHECK(a.error().v == 17 * from_rval);
      }
    }

    SECTION("accessors")
    {
      helper c{1};
      T b{1};

      SECTION("lval")
      {
        b.error().v = 11;
        c = b.error();
        CHECK(c.v == 11 * from_lval);
      }

      SECTION("lval const")
      {
        b.error().v = 13;
        c = std::as_const(b).error();
        CHECK(c.v == 13 * from_lval_const);
      }

      SECTION("rval const")
      {
        b.error().v = 19;
        c = std::move(std::as_const(b)).error();
        CHECK(c.v == 19 * from_rval_const);
      }

      SECTION("rval")
      {
        b.error().v = 17;
        c = std::move(b).error();
        CHECK(c.v == 17 * from_rval);
      }
    }

    SECTION("bad_expected_access")
    {
      T a{12};
      std::string const tmp = a.what();
#ifdef PFN_TEST_VALIDATION
      CHECK(not tmp.empty());
#else
      CHECK(tmp.substr(0, e1.size()) == e1);
#endif
      auto const c = []() {
        struct C : bad_expected_access<void> {};
        return C{};
      }();
      CHECK(a.what() == c.what());
    }
  }
}

template <auto V> struct dummy final {
  decltype(V) value = V;
};

TEST_CASE("unexpect", "[expected][polyfill][unexpect]")
{
  static_assert(std::is_empty_v<unexpect_t>);
  static_assert(noexcept(unexpect_t{}));
  static_assert(std::is_same_v<decltype(unexpect), unexpect_t const>);

  // unexpect can be used as a NTTP
  static_assert(not std::is_empty_v<dummy<unexpect>>);
  static constexpr auto a = unexpect;
  static_assert(not std::is_empty_v<dummy<a>>);
  static_assert(std::is_same_v<decltype(a), unexpect_t const>);
  static_assert(std::is_same_v<dummy<unexpect>, dummy<a>>);

  SUCCEED();
}

TEST_CASE("unexpected", "[expected][polyfill][unexpected]")
{
#ifndef PFN_TEST_VALIDATION
  SECTION("is_valid_unexpected")
  {
    using pfn::detail::_is_valid_unexpected;
    static_assert(not _is_valid_unexpected<void>);
    static_assert(not _is_valid_unexpected<void volatile>);
    static_assert(not _is_valid_unexpected<void const>);
    static_assert(not _is_valid_unexpected<void const volatile>);
    static_assert(not _is_valid_unexpected<int *()>);
    static_assert(not _is_valid_unexpected<void()>);
    static_assert(not _is_valid_unexpected<void(int) const>);
    static_assert(not _is_valid_unexpected<int const>);
    static_assert(not _is_valid_unexpected<int volatile>);
    static_assert(not _is_valid_unexpected<int const volatile>);
    static_assert(not _is_valid_unexpected<::pfn::unexpected<int>>);
    static_assert(not _is_valid_unexpected<::pfn::unexpected<Error>>);
    static_assert(_is_valid_unexpected<int>);
    static_assert(_is_valid_unexpected<Error>);
    static_assert(_is_valid_unexpected<std::optional<int>>);
    SUCCEED();
  }
#endif

  SECTION("constructors")
  {
    SECTION("CTAD")
    {
      constexpr unexpected c{Error::file_not_found};
      static_assert(c.error() == Error::file_not_found);
      static_assert(std::is_same_v<decltype(c), unexpected<Error> const>);
      static_assert(std::is_nothrow_constructible_v<decltype(c), Error>);
      SUCCEED();

      {
        unexpected c{helper{2}};
        CHECK(c.error().v == 2 * from_rval);
        CHECK(c != unexpected{helper(3)});
        static_assert(std::is_same_v<decltype(c), unexpected<helper>>);
        static_assert(std::is_nothrow_constructible_v<decltype(c), helper>);
      }
    }

    SECTION("no CTAD")
    {
      constexpr unexpected<int> c{42};
      static_assert(c.error() == 42);
      static_assert(std::is_nothrow_constructible_v<decltype(c), int>);
      SUCCEED();

      {
        unexpected<helper> c(3);
        CHECK(c.error().v == 3);
        CHECK(c == unexpected<helper>(std::in_place, 3));
        static_assert(not std::is_nothrow_constructible_v<decltype(c), int>);
      }
    }

    SECTION("in-place, no CTAD")
    {
      unexpected<helper> c(std::in_place, 3, 5);
      CHECK(c.error().v == 3 * 5);
      static_assert(not std::is_nothrow_constructible_v<decltype(c), std::in_place_t, int, int>);

      c.error().v *= from_rval;
      CHECK(c == unexpected<helper>(std::in_place, helper{15}));
    }

    SECTION("in_place, not CTAD, initializer_list, noexcept(false)")
    {
      SECTION("forwarded args")
      {
        unexpected<helper> c(std::in_place, {3.0, 5.0});
        auto const d = 3 * 5;
        CHECK(c.error().v == d);
        static_assert(std::is_nothrow_constructible_v<decltype(c), std::in_place_t, helper_list_t>);
      }

      SECTION("no forwarded args")
      {
        unexpected<helper> c(std::in_place, {2.0, 2.5});
        CHECK(c.error().v == 5);
        static_assert(std::is_nothrow_constructible_v<decltype(c), std::in_place_t, helper_list_t>);
      }

      SECTION("exception thrown")
      {
        unexpected<helper> t{13};
        try {
          t = unexpected<helper>{std::in_place, 1, 2, 0};
          FAIL();
        } catch (std::runtime_error const &) {
          SUCCEED();
        }
        CHECK(t.error().v == 13);
      }
    }
  }

  SECTION("accessors")
  {
    helper a{1};

    SECTION("lval")
    {
      unexpected<helper> t{13};
      a = t.error();
      CHECK(a.v == 13 * from_lval);
    }

    SECTION("lval const")
    {
      unexpected<helper> const t{17};
      a = t.error();
      CHECK(a.v == 17 * from_lval_const);
    }

    SECTION("rval")
    {
      unexpected<helper> t{19};
      a = std::move(t).error();
      CHECK(a.v == 19 * from_rval);
    }

    SECTION("rval const")
    {
      unexpected<helper> const t{23};
      a = std::move(t).error();
      CHECK(a.v == 23 * from_rval_const);
    }
  }

  SECTION("assignment")
  {
    unexpected<helper> a{1};

    SECTION("lval")
    {
      unexpected<helper> t{13};
      a = t;
      CHECK(a.error().v == 13 * from_lval_const);
    }

    SECTION("lval const")
    {
      unexpected<helper> const t{17};
      a = t;
      CHECK(a.error().v == 17 * from_lval_const);
    }

    SECTION("rval")
    {
      unexpected<helper> t{19};
      a = std::move(t);
      CHECK(a.error().v == 19 * from_rval);
    }

    SECTION("rval const")
    {
      unexpected<helper> const t{23};
      a = std::move(t);
      CHECK(a.error().v == 23 * from_lval_const);
    }
  }

  SECTION("swap")
  {
    unexpected<helper> a{1};
    a.error().v = 2;
    unexpected b{helper{1}};
    b.error().v = 3;
    a.swap(b);
    CHECK(a.error().v == 3 * swapped);
    CHECK(b.error().v == 2 * swapped);
    b.error() = helper{11};
    swap(a, b);
    CHECK(a.error().v == 11 * from_rval * swapped);
    CHECK(b.error().v == 3 * swapped * swapped);
  }

  SECTION("equality")
  {
#ifndef PFN_TEST_VALIDATION
    constexpr bool extension = true;
#else
    constexpr bool extension = false;
#endif

    static_assert(unexpected<int>{1} == unexpected<int>{1});
    static_assert(unexpected<int>{1} != unexpected<int>{2});

#if !defined(PFN_TEST_VALIDATION) || !defined(_LIBCPP_VERSION) || _LIBCPP_VERSION >= 200000
    // libc++ < 20 rejects heterogeneous comparisons in std::unexpected; fixed in 20
    static_assert(unexpected<int>{1} == unexpected<long>{1L});    // heterogeneous
    static_assert(unexpected<int>{1} != unexpected<long>{2L});    // heterogeneous
    static_assert(unexpected<long>{1L} == unexpected<int>{1});    // heterogeneous, swapped
    static_assert(unexpected<int>{0} == unexpected<bool>{false}); // heterogeneous, narrowing op==
#endif

    unexpected<helper> const a{3};
    unexpected<helper> const b{3};
    unexpected<helper> const c{4};
    CHECK(a == b);
    CHECK(a != c);
    CHECK_FALSE(a == c);
    CHECK_FALSE(a != b);

#if !defined(PFN_TEST_VALIDATION) || !defined(_LIBCPP_VERSION) || _LIBCPP_VERSION >= 200000
    unexpected<int> const d{3};
    unexpected<long> const e{3L};
    unexpected<long> const f{4L};
    CHECK(d == e);
    CHECK(d != f);
    CHECK_FALSE(d == f);
    CHECK_FALSE(d != e);
#endif

    static_assert(noexcept(std::declval<helper const &>() == std::declval<helper const &>())); // prerequisite
    static_assert(not extension
                  || noexcept(std::declval<unexpected<int> const &>() == std::declval<unexpected<int> const &>()));
    static_assert(not extension
                  || noexcept(std::declval<unexpected<int> const &>() == std::declval<unexpected<long> const &>()));
    static_assert(
        not extension
        || noexcept(std::declval<unexpected<helper> const &>() == std::declval<unexpected<helper> const &>()));

    struct E {
      int v;
      constexpr bool operator==(E const &o) const noexcept(false) { return v == o.v; }
      constexpr bool operator==(int o) const noexcept(false) { return v == o; }
    };
    static_assert(not noexcept(std::declval<E const &>() == std::declval<E const &>()));   // prerequisite
    static_assert(not noexcept(std::declval<E const &>() == std::declval<int const &>())); // prerequisite
    static_assert(not noexcept(std::declval<unexpected<E> const &>() == std::declval<unexpected<E> const &>()));
    static_assert(not noexcept(std::declval<unexpected<E> const &>() == std::declval<unexpected<int> const &>()));
  }

  SECTION("constexpr")
  {
    constexpr auto fn = [](auto i) constexpr {
      unexpected a{i};
      unexpected b{i * 5};
      swap(a, b);
      unexpected c{1};
      c = b;
      b.swap(c);
      return unexpected{b.error() * a.error() * 7};
    };

    constexpr auto c = fn(21);
    static_assert(std::is_same_v<decltype(c), unexpected<int> const>);
    static_assert(c.error() == 21 * 21 * 5 * 7);

    SUCCEED();
  }
}

namespace {

template <typename T> struct non_swappable {
  friend void swap(T &, T &) = delete;
};

template <typename T> struct swappable {
  friend void swap(T &, T &) noexcept(false) {}
};

template <typename T> struct nothrow_swappable {
  friend void swap(T &, T &) noexcept(true) {}
};

// NOTE: not the same as std::is_swappable https://eel.is/c++draft/swappable.requirements
// because std::is_swappable brings std::swap https://eel.is/c++draft/utility.swap#lib:swap
// into scope, which we do not want for this check.
template <typename T>
concept is_swappable = requires { swap(std::declval<T &>(), std::declval<T &>()); };

template <typename T>
concept is_nothrow_swappable = requires {
  { swap(std::declval<T &>(), std::declval<T &>()) } noexcept;
};

template <typename A, typename B>
concept can_compare = requires(A const &a, B const &b) { a == b; };

} // namespace

TEST_CASE("expected non void", "[expected][polyfill]")
{
#ifndef PFN_TEST_VALIDATION
  constexpr bool extension = true;
#else
  constexpr bool extension = false;
#endif

  SECTION("type aliases")
  {
    using T = expected<int, helper>;
    static_assert(std::is_same_v<T::value_type, int>);
    static_assert(std::is_same_v<T::error_type, helper>);
    static_assert(std::is_same_v<T::unexpected_type, unexpected<helper>>);
    static_assert(std::is_same_v<T::rebind<bool>, expected<bool, helper>>);
    SUCCEED();
  }

  SECTION("constructors")
  {
    SECTION("default unavailable")
    {
      static_assert(not std::is_default_constructible_v<helper>); // prerequisite
      static_assert(not std::is_default_constructible_v<expected<helper, Error>>);
      static_assert(std::is_default_constructible_v<expected<int, helper>>);
      SUCCEED();
    }

    SECTION("default trivial")
    {
      using T = expected<int, Error>;
      static_assert(std::is_default_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_constructible_v<T>);
      static_assert(not extension || std::is_trivially_destructible_v<T>);

      constexpr T a;
      static_assert(a.has_value());
#ifndef PFN_TEST_VALIDATION
      static_assert(not a.has_error());
#endif
      static_assert(a.value() == 0);
      SUCCEED();
    }

    struct A {
      constexpr A() noexcept(true) {}
      constexpr bool operator==(A const &) const = default;

    private:
      int v = 12;
    };

    SECTION("default noexcept(true) from value type")
    {
      using T = expected<A, Error>;
      static_assert(std::is_default_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_constructible_v<T>);
      static_assert(not extension || std::is_trivially_destructible_v<T>);

      constexpr T a;
      static_assert(a.has_value());
#ifndef PFN_TEST_VALIDATION
      static_assert(not a.has_error());
#endif
      static_assert(a.value() == A());

      T b;
      CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
      CHECK(not b.has_error());
#endif
      CHECK(b.value() == A());
    }

    struct B {
      constexpr B() noexcept(false) {}
      int v = 42;
    };

    SECTION("default noexcept(false) from value type")
    {
      using T = expected<B, Error>;
      static_assert(std::is_default_constructible_v<T>);
      static_assert(not std::is_nothrow_constructible_v<T>);

      constexpr T a;
      static_assert(a.has_value());
#ifndef PFN_TEST_VALIDATION
      static_assert(not a.has_error());
#endif
      static_assert(a.value().v == 42);

      T b;
      CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
      CHECK(not b.has_error());
#endif
      CHECK(b.value().v == 42);
    }

    SECTION("default ignore noexcept from error type")
    {
      using T = expected<int, B>;
      static_assert(std::is_default_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_constructible_v<T>);
      SUCCEED();
    }

    struct C {
      C() noexcept(false) { throw 7; }
    };

    SECTION("default exception thrown")
    {
      try {
        expected<C, bool> b;
        FAIL();
      } catch (int i) {
        CHECK(i == 7);
      }

      // not a problem if error type ctor is throwing
      using T = expected<int, C>;
      static_assert(std::is_default_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_constructible_v<T>);

      T b;
      CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
      CHECK(not b.has_error());
#endif
      CHECK(b.value() == 0);
    }

    SECTION("value from other expected rval")
    {
      using T = expected<helper, Error>;
      static_assert(std::is_constructible_v<T, expected<int, Error>>);
      static_assert(std::is_constructible_v<T, expected<helper_list_t, Error>>);
      static_assert(not std::is_nothrow_constructible_v<T, expected<int, Error>>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, expected<helper_list_t, Error>>);

      constexpr T b(expected<int, Error>(unexpect, Error::unknown));
      static_assert(b.error() == Error::unknown);

      T c(expected<int, Error>(3));
      CHECK(c.value().v == 3);
    }

    SECTION("error from other expected rval")
    {
      using T = expected<int, helper>;
      static_assert(std::is_constructible_v<T, expected<double, helper>>);

      T d(expected<double, helper>(unexpect, 2));
      CHECK(d.error().v == 2 * from_rval);
    }

    SECTION("value from other expected lval const")
    {
      using T = expected<helper, Error>;
      static_assert(std::is_constructible_v<T, expected<int, Error> const &>);
      static_assert(not std::is_nothrow_constructible_v<T, expected<int, Error> const &>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, expected<helper_list_t, Error> const &>);

      constexpr expected<int, Error> v(5);
      constexpr expected<int, Error> e(unexpect, Error::file_not_found);
      constexpr T b(e);
      static_assert(b.error() == Error::file_not_found);

      T c(v);
      CHECK(c.value().v == 5);
      T d(e);
      CHECK(d.error() == Error::file_not_found);
    }

    SECTION("error from other expected lval const")
    {
      using T = expected<int, helper>;
      static_assert(std::is_constructible_v<T, expected<double, helper>>);

      expected<double, helper> const e(unexpect, 3);
      T d(e);
      CHECK(d.error().v == 3 * from_lval_const);
    }

    SECTION("converting")
    {
      using T = expected<helper, Error>;
      static_assert(std::is_constructible_v<T, int>);
      static_assert(not std::is_nothrow_constructible_v<T, int>);
      static_assert(std::is_constructible_v<T, helper>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, helper>);
      static_assert(std::is_constructible_v<T, helper_list_t>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, helper_list_t>);

      T const b(11);
      CHECK(b.value().v == 11);

      T const c(helper(13));
      CHECK(c.value().v == 13 * from_rval);

      using H = expected<greedy_t, Error>;
      static_assert(not std::is_copy_constructible_v<H>);
      static_assert(not std::is_move_constructible_v<H>);
      static_assert(not std::is_constructible_v<H, H &>);
      static_assert(not std::is_constructible_v<H, H const &>);
      static_assert(not std::is_constructible_v<H, H &&>);
      static_assert(not std::is_constructible_v<H, H const &&>);
    }

    SECTION("from unexpected rval")
    {
      using T = expected<int, helper>;
      static_assert(std::is_constructible_v<T, unexpected<int>>);
      static_assert(not std::is_nothrow_constructible_v<T, unexpected<int>>);
      static_assert(std::is_constructible_v<T, unexpected<helper_list_t>>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, unexpected<helper_list_t>>);

      constexpr expected<std::byte, int> a(unexpected<bool>(true));
      static_assert(a.error() == 1);

      T const b(unexpected<int>(5));
      CHECK(b.error().v == 5);
    }

    SECTION("from unexpected lval const")
    {
      using T = expected<int, helper>;
      constexpr auto g1 = unexpected<int>(5);
      constexpr expected<std::byte, int> a(g1);
      static_assert(a.error() == 5);

      T const b(g1);
      CHECK(b.error().v == 5);
    }

    SECTION("with in_place")
    {
      using T = expected<helper, Error>;
      static_assert(std::is_constructible_v<T, std::in_place_t, int>);
      static_assert(not std::is_nothrow_constructible_v<T, std::in_place_t, int>);
      static_assert(std::is_constructible_v<T, std::in_place_t, helper>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, std::in_place_t, helper>);
      static_assert(std::is_constructible_v<T, std::in_place_t, helper_list_t>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, std::in_place_t, helper_list_t>);

      T const b(std::in_place, 11, 13);
      CHECK(b.value().v == 11 * 13);

      T const c(std::in_place, {2.0, 3.0, 5.0});
      CHECK(c.value().v == 2 * 3 * 5.0);

      try {
        T const d(std::in_place, 1, 2, 0);
        FAIL();
      } catch (std::runtime_error const &e) {
        CHECK(std::strcmp(e.what(), "invalid input") == 0);
      }
    }

    SECTION("with unexpect")
    {
      using T = expected<int, helper>;
      static_assert(std::is_constructible_v<T, unexpect_t, int>);
      static_assert(not std::is_nothrow_constructible_v<T, unexpect_t, int>);
      static_assert(std::is_constructible_v<T, unexpect_t, helper>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, unexpect_t, helper>);
      static_assert(std::is_constructible_v<T, unexpect_t, helper_list_t>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, unexpect_t, helper_list_t>);

      T const b(unexpect, 11, 13);
      CHECK(b.error().v == 11 * 13);

      T const c(unexpect, {2.0, 3.0, 5.0});
      CHECK(c.error().v == 2 * 3 * 5.0);

      try {
        T const d(unexpect, 1, 2, 0);
        FAIL();
      } catch (std::runtime_error const &e) {
        CHECK(std::strcmp(e.what(), "invalid input") == 0);
      }
    }

#ifndef PFN_TEST_VALIDATION
    SECTION("from-invoke tag ctor is private")
    {
      // is_constructible_v cannot see inaccessible ctors, so this pins the detail tag
      // ctor (used by transform and transform_error) out of the public interface
      using T = expected<int, Error>;
      static_assert(not std::is_constructible_v<T, pfn::detail::_expected_from_invoke_t, std::in_place_t, int (*)()>);
      static_assert(not std::is_constructible_v<T, pfn::detail::_expected_from_invoke_t, pfn::unexpect_t, Error (*)()>);
      SUCCEED();
    }
#endif
  }

  SECTION("from other expected")
  {
    SECTION("rval")
    {
      SECTION("value")
      {
        using T = expected<helper, Error>;
        static_assert(std::is_constructible_v<T, expected<int, Error>>);
        static_assert(std::is_constructible_v<T, expected<helper_list_t, Error>>);
        static_assert(not std::is_nothrow_constructible_v<T, expected<int, Error>>);
        static_assert(not extension || std::is_nothrow_constructible_v<T, expected<helper_list_t, Error>>);
        static_assert(std::is_convertible_v<expected<int, Error>, T>);
        static_assert(not std::is_constructible_v<T, expected<void, Error>>);

        constexpr expected<int, int> a{expected<bool, bool>{true}};
        static_assert(a.value() == 1);

        T b(expected<int, Error>(5));
        CHECK(b.value().v == 5);
      }

      SECTION("error")
      {
        using T = expected<int, helper>;
        static_assert(std::is_constructible_v<T, expected<double, helper>>);
        static_assert(std::is_constructible_v<T, expected<double, int>>);
        static_assert(not std::is_nothrow_constructible_v<T, expected<double, int>>);
        static_assert(not extension || std::is_nothrow_constructible_v<T, expected<double, helper_list_t>>);
        static_assert(std::is_convertible_v<expected<double, helper>, T>);
        static_assert(not std::is_constructible_v<T, expected<void, helper>>);

        constexpr expected<int, int> a{expected<bool, bool>{unexpect, true}};
        static_assert(a.error() == 1);

        T b(expected<double, helper>(unexpect, 7));
        CHECK(b.error().v == 7 * from_rval);
      }
    }

    SECTION("lval const")
    {
      SECTION("value")
      {
        using T = expected<helper, Error>;
        static_assert(std::is_constructible_v<T, expected<int, Error> const &>);
        static_assert(not std::is_nothrow_constructible_v<T, expected<int, Error> const &>);
        static_assert(not extension || std::is_nothrow_constructible_v<T, expected<helper_list_t, Error> const &>);
        static_assert(std::is_convertible_v<expected<int, Error> const &, T>);
        static_assert(not std::is_constructible_v<T, expected<void, Error> const &>);

        constexpr expected<bool, bool> v{true};
        constexpr expected<int, int> a{v};
        static_assert(a.value() == 1);

        expected<int, Error> const w(11);
        T b(w);
        CHECK(b.value().v == 11);
      }

      SECTION("error")
      {
        using T = expected<int, helper>;
        static_assert(std::is_constructible_v<T, expected<double, helper> const &>);
        static_assert(not std::is_nothrow_constructible_v<T, expected<double, int> const &>);
        static_assert(not extension || std::is_nothrow_constructible_v<T, expected<double, helper_list_t> const &>);
        static_assert(std::is_convertible_v<expected<double, helper> const &, T>);
        static_assert(not std::is_constructible_v<T, expected<void, helper> const &>);

        constexpr expected<bool, bool> e{unexpect, true};
        constexpr expected<int, int> a{e};
        static_assert(a.error() == 1);

        expected<double, helper> const f(unexpect, 13);
        T b(f);
        CHECK(b.error().v == 13 * from_lval_const);
      }
    }
  }

  SECTION("copy, move and dtor")
  {
    struct U {
      U() = default;
      U(U const &) = delete;
    };

    SECTION("unavailable")
    {
      static_assert(not std::is_copy_constructible_v<U>);           // prerequisite
      static_assert(not std::is_trivially_copy_constructible_v<U>); // prerequisite
      static_assert(not std::is_copy_constructible_v<expected<U, Error>>);
      static_assert(not std::is_copy_constructible_v<expected<int, U>>);
      static_assert(not std::is_move_constructible_v<expected<U, Error>>);
      static_assert(not std::is_move_constructible_v<expected<int, U>>);

      // An immovable (non-copyable, non-movable) value or error type is still
      // usable: the expected can be built in place and observed, even though it is
      // itself neither copyable nor movable.
      static_assert(not std::is_copy_constructible_v<expected<helper_immovable, Error>>);
      static_assert(not std::is_move_constructible_v<expected<helper_immovable, Error>>);
      static_assert(not std::is_copy_constructible_v<expected<int, helper_immovable>>);
      static_assert(not std::is_move_constructible_v<expected<int, helper_immovable>>);
      {
        expected<helper_immovable, Error> const a(std::in_place, 6, 7);
        CHECK(a.value().v == 6 * 7);
      }
      {
        expected<int, helper_immovable> const a(unexpect, 6, 7);
        CHECK(a.error().v == 6 * 7);
      }
    }

    SECTION("move-only value type")
    {
      using T = expected<helper_move_only, Error>;
      static_assert(not std::is_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_move_constructible_v<T>);

      T a(std::in_place, 7);
      T b = std::move(a);
      CHECK(b.has_value());
      CHECK(b.value().v == 7 * from_rval);
    }

    SECTION("move-only error type")
    {
      using T = expected<int, helper_move_only>;
      static_assert(not std::is_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_move_constructible_v<T>);

      T a(unexpect, 7);
      T b = std::move(a);
      CHECK(not b.has_value());
      CHECK(b.error().v == 7 * from_rval);
    }

    SECTION("trivial")
    {
      using T = expected<int, Error>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(std::is_trivially_copy_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(std::is_trivially_move_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_move_constructible_v<T>);
      static_assert(std::is_trivially_destructible_v<T>);
      static_assert(std::is_nothrow_destructible_v<T>);

      constexpr T a;
      constexpr T b = a;
      static_assert(b.has_value() && a.value() == b.value());

      {
        T a(std::in_place, 13);
        T b = a;
        CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not b.has_error());
#endif
        CHECK(b.value() == 13);

        T c = std::move(a);
        CHECK(c.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not c.has_error());
#endif
        CHECK(c.value() == 13);
      }
    }

    SECTION("non-trivial value type")
    {
      using T = expected<helper, Error>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(not std::is_trivially_copy_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(std::is_nothrow_move_constructible_v<T>); // required
      static_assert(not std::is_trivially_destructible_v<T>);
      static_assert(std::is_nothrow_destructible_v<T>);

      {
        T a(std::in_place, 13);
        T b = a; // no overload for lval
        CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not b.has_error());
#endif
        CHECK(b.value().v == 13 * from_lval_const);

        T c = std::as_const(a);
        CHECK(c.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not c.has_error());
#endif
        CHECK(c.value().v == 13 * from_lval_const);

        T d = std::move(std::as_const(a)); // no overload for lval const
        CHECK(d.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not d.has_error());
#endif
        CHECK(d.value().v == 13 * from_lval_const);

        T e = std::move(a);
        CHECK(e.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not e.has_error());
#endif
        CHECK(e.value().v == 13 * from_rval);
      }
    }

    SECTION("non-trivial error type")
    {
      using T = expected<int, helper>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(not std::is_trivially_copy_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(std::is_nothrow_move_constructible_v<T>); // required
      static_assert(not std::is_trivially_destructible_v<T>);
      static_assert(std::is_nothrow_destructible_v<T>);

      {
        T a(unexpect, 33);
        T b = a; // no overload for lval
        CHECK(not b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(b.has_error());
#endif
        CHECK(b.error().v == 33 * from_lval_const);

        T c = std::as_const(a);
        CHECK(not c.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(c.has_error());
#endif
        CHECK(c.error().v == 33 * from_lval_const);

        T d = std::move(std::as_const(a)); // no overload for lval const
        CHECK(not d.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(d.has_error());
#endif
        CHECK(d.error().v == 33 * from_lval_const);

        T e = std::move(a);
        CHECK(not e.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(e.has_error());
#endif
        CHECK(e.error().v == 33 * from_rval);
      }
    }

    SECTION("non-trivial both")
    {
      using T = expected<helper, helper_t<prop::throw_value>>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(not std::is_trivially_copy_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(std::is_nothrow_move_constructible_v<T>); // required
      static_assert(not std::is_trivially_destructible_v<T>);
      static_assert(std::is_nothrow_destructible_v<T>);

      {
        T a(std::in_place, 41);
        T b = a; // no overload for lval
        CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not b.has_error());
#endif
        CHECK(b.value().v == 41 * from_lval_const);
      }

      {
        T a(unexpect, 43);
        T b = a; // no overload for lval
        CHECK(not b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(b.has_error());
#endif
        CHECK(b.error().v == 43 * from_lval_const);
      }
    }

    struct B {
      int v;
      constexpr B(int v) : v(v) {}
      constexpr B(B const &s) noexcept(false) : v(s.v) {};
      constexpr B(B &&s) noexcept(false) : v(s.v) {};
    };

    SECTION("noexcept(false) from value type")
    {
      using T = expected<B, Error>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(not std::is_trivially_copy_constructible_v<T>);
      static_assert(not std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(not std::is_nothrow_move_constructible_v<T>); // required
      static_assert(std::is_trivially_destructible_v<T>);
      static_assert(std::is_nothrow_destructible_v<T>);

      constexpr T a(std::in_place, 17);
      constexpr T b = a;
      static_assert(b.has_value() && a.value().v == b.value().v);

      {
        T const a(std::in_place, 19);
        T b = a;
        CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not b.has_error());
#endif
        CHECK(b.value().v == 19);

        T c = std::move(a);
        CHECK(c.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not c.has_error());
#endif
        CHECK(c.value().v == 19);
      }
    }

    SECTION("noexcept(false) from error type")
    {
      using T = expected<int, B>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(not std::is_trivially_copy_constructible_v<T>);
      static_assert(not std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(not std::is_nothrow_move_constructible_v<T>); // required
      static_assert(std::is_trivially_destructible_v<T>);
      static_assert(std::is_nothrow_destructible_v<T>);

      constexpr T a(unexpect, 23);
      constexpr T b = a;
#ifndef PFN_TEST_VALIDATION
      static_assert(b.has_error() && a.error().v == b.error().v);
#else
      static_assert(not b.has_value() && a.error().v == b.error().v);
#endif

      {
        T const a(unexpect, 29);
        T b = a;
        CHECK(not b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(b.has_error());
#endif
        CHECK(b.error().v == 29);

        T c = std::move(a);
        CHECK(not c.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(c.has_error());
#endif
        CHECK(c.error().v == 29);
      }
    }

    struct C {
      constexpr C() noexcept(true) {};
      constexpr C(C const &) noexcept(true) {}; // WORKAROUND:MSVC
      constexpr ~C() noexcept(false) {};
    };

    SECTION("noexcept(false) dtor value type")
    {
      using T = expected<C, Error>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(not std::is_trivially_copy_constructible_v<T>);
      static_assert(not std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(not std::is_nothrow_move_constructible_v<T>); // required
      static_assert(not std::is_trivially_destructible_v<T>);

      constexpr T a(std::in_place);
      constexpr T b = a;
      static_assert(b.has_value());
#ifndef PFN_TEST_VALIDATION
      static_assert(not b.has_error());
#endif

      {
        T const a(std::in_place);
        T b = a;
        CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not b.has_error());
#endif
      }
    }

    SECTION("noexcept(false) dtor error type")
    {
      using T = expected<int, C>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(not std::is_trivially_copy_constructible_v<T>);
      static_assert(not std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(not std::is_nothrow_move_constructible_v<T>); // required
      static_assert(not std::is_trivially_destructible_v<T>);

      constexpr T a(unexpect);
      constexpr T b = a;
      static_assert(not b.has_value());
#ifndef PFN_TEST_VALIDATION
      static_assert(b.has_error());
#endif

      {
        T const a(unexpect);
        T b = a;
        CHECK(not b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(b.has_error());
#endif
      }
    }
  }

  SECTION("assignment")
  {
    using M = helper_t<prop::throw_copy | prop::throw_value>;                    // nothrow move constructible
    using E = helper_t<prop::throw_copy | prop::throw_move | prop::throw_value>; // may throw on move and copy
    using C = helper_t<prop::throw_move | prop::throw_value>;                    // nothrow copy constructible
    using G
        = helper_t<prop::throw_move | prop::runtime_move>; // nothrow copy constructible; throwing move constructible
    using H = helper_t<prop::throw_copy_assign
                       | prop::throw_move_assign>; // nothrow copy/move constructible; throwing copy/move assignable
    static_assert(not std::is_nothrow_copy_constructible_v<M>);
    static_assert(std::is_nothrow_move_constructible_v<M>);
    static_assert(not std::is_nothrow_copy_constructible_v<E>);
    static_assert(not std::is_nothrow_move_constructible_v<E>);
    static_assert(std::is_nothrow_copy_constructible_v<C>);
    static_assert(not std::is_nothrow_move_constructible_v<C>);
    static_assert(std::is_nothrow_copy_constructible_v<G>);
    static_assert(not std::is_nothrow_move_constructible_v<G>);
    static_assert(std::is_nothrow_copy_constructible_v<H>);
    static_assert(std::is_nothrow_move_constructible_v<H>);
    static_assert(not std::is_nothrow_copy_assignable_v<H>);
    static_assert(not std::is_nothrow_move_assignable_v<H>);

    SECTION("default template parameter")
    {
      struct E {
        E() = default;
        E(E const &) = delete;
        E &operator=(E const &) = delete;
      };
      static_assert(requires(expected<int, E> &e) { e = {}; });
      SUCCEED();
    }

    SECTION("from rval")
    {
      SECTION("value to value")
      {
        using T = expected<helper, Error>;

        {
          static_assert(std::is_nothrow_assignable_v<T &, T &&>); // required

          T a(std::in_place, 3);
          a = T(std::in_place, 5);
          CHECK(a.value().v == 5 * from_rval);
        }

        {
          static_assert(not extension || std::is_nothrow_assignable_v<T &, helper &&>);

          T a(std::in_place, 3);
          a = helper(5);
          CHECK(a.value().v == 5 * from_rval);
        }

#ifndef _MSC_VER
        {
          using T = expected<G, G>;
          static_assert(not extension || std::is_nothrow_assignable_v<T &, int>);
          T a(std::in_place, 3);
          a = 5;
          CHECK(a.value().v == 5 * from_rval);
        }
#endif

        {
          using T = expected<int, G>;
          static_assert(not extension || std::is_nothrow_assignable_v<T &, int>);
          T a(std::in_place, 3);
          a = 5;
          CHECK(a.value() == 5);
        }

        { // the rvalue conversion-assignment operator propagates a throwing T::operator=
          using T = expected<H, Error>;
          static_assert(not std::is_nothrow_assignable_v<T &, H &&>);
          T a(std::in_place, 7);
          a = H(11);
          CHECK(a.value().v == 11 * from_rval);

          try {
            a = H({0.0});
            FAIL();
          } catch (std::runtime_error const &e) {
            CHECK(std::strcmp(e.what(), "invalid input") == 0);
            CHECK(a.value().v == 11 * from_rval);
          }
        }
      }

      SECTION("value to error")
      {
        SECTION("nothrow move")
        {
          using T = expected<int, M>;
          static_assert(std::is_nothrow_assignable_v<T &, T &&>); // required

          {
            T a(std::in_place, 3);
            a = T(unexpect, 5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            T a(std::in_place, 4);
            try {
              a = T(unexpect, {0.0});
              SUCCEED();
            } catch (std::runtime_error const &) {
              FAIL();
            }
          }

          {
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<M> &&>);
            T a(std::in_place, 4);
            a = unexpected<M>(5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            T a(std::in_place, 4);
            try {
              a = unexpected<M>({0.0});
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }
        }

        SECTION("throwing")
        {
          using T = expected<int, E>;
          static_assert(not std::is_nothrow_assignable_v<T &, T &&>); // required

          {
            T a(std::in_place, 3);
            a = T(unexpect, 5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            T a(std::in_place, 4);
            try {
              a = T(unexpect, {0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.value() == 4);
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, unexpected<E> &&>);
            T a(std::in_place, 4);
            a = unexpected<E>(5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            T a(std::in_place, 4);
            try {
              a = unexpected<E>({0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.value() == 4);
            }
          }

          {
#ifndef _MSC_VER
            using T = expected<G, G>;
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> &&>);
            T a(std::in_place, 0);
            a = unexpected<int>(11);
            CHECK(a.error().v == 11);
#endif

            {
              using T = expected<int, G>;
              static_assert(not std::is_nothrow_assignable_v<T &, unexpected<G> &&>);
              T a(std::in_place, 7);
              try {
                a = unexpected<G>({0.0});
                FAIL();
              } catch (std::runtime_error const &e) {
                CHECK(std::strcmp(e.what(), "invalid input") == 0);
                CHECK(a.value() == 7);
              }
            }
          }
        }

        SECTION("nothrow copy")
        {
          using T = expected<int, C>;
          static_assert(not std::is_nothrow_assignable_v<T &, T &&>); // required

          {
            T a(std::in_place, 3);
            a = T(unexpect, 5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            T a(std::in_place, 4);
            try {
              a = T(unexpect, {0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.value() == 4);
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, unexpected<C> &&>);
            T a(std::in_place, 4);
            a = unexpected<C>(5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            using T = expected<G, int>;
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> &&>);
            T a(std::in_place, 0);
            a = unexpected<int>(11);
            CHECK(a.error() == 11);
          }

          {
            T a(std::in_place, 4);
            try {
              a = unexpected<C>({0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.value() == 4);
            }
          }
        }
      }

      SECTION("error to value")
      {
        SECTION("nothrow move")
        {
          using T = expected<M, Error>;
          static_assert(std::is_nothrow_assignable_v<T &, T &&>); // required

          {
            T a(unexpect, Error::file_not_found);
            a = T(std::in_place, 5);
            CHECK(a.value().v == 5 * from_rval);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              a = T(std::in_place, {0.0});
              // expected<M, ...> must not use throwing copy constructor
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }

          {
            static_assert(not extension || std::is_nothrow_assignable_v<T &, M>);
            T a(unexpect, Error::file_not_found);
            a = M(5);
            CHECK(a.value().v == 5 * from_rval);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              a = M({0.0});
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }
        }

        SECTION("throwing")
        {
          using T = expected<E, Error>;
          static_assert(not std::is_nothrow_assignable_v<T &, T &&>); // required

          {
            T a(unexpect, Error::file_not_found);
            a = T(std::in_place, 5);
            CHECK(a.value().v == 5 * from_rval);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              a = T(std::in_place, {0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.error() == Error::file_not_found);
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, E>);
            T a(unexpect, Error::file_not_found);
            a = E(5);
            CHECK(a.value().v == 5 * from_rval);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              a = E({0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.error() == Error::file_not_found);
            }
          }

          {
#ifndef _MSC_VER
            using T = expected<G, G>;
            static_assert(not extension || std::is_nothrow_assignable_v<T &, int>);
            T a(unexpect, 0);
            a = 5;
            CHECK(a.value().v == 5);
#endif

            { // the rvalue conversion-assignment operator propagates the underlying throw
              using T = expected<G, Error>;
              static_assert(not std::is_nothrow_assignable_v<T &, G &&>);
              T a(unexpect, Error::file_not_found);
              try {
                a = G({0.0});
                FAIL();
              } catch (std::runtime_error const &e) {
                CHECK(std::strcmp(e.what(), "invalid input") == 0);
                CHECK(a.error() == Error::file_not_found);
              }
            }
          }
        }

        SECTION("nothrow copy")
        {
          using T = expected<C, Error>;
          static_assert(not std::is_nothrow_assignable_v<T &, T &&>); // required

          {
            T a(unexpect, Error::file_not_found);
            a = T(std::in_place, 5);
            CHECK(a.value().v == 5 * from_rval);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              a = T(std::in_place, {0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.error() == Error::file_not_found);
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, C>);
            T a(unexpect, Error::file_not_found);
            a = C(5);
            CHECK(a.value().v == 5 * from_rval);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              a = C({0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.error() == Error::file_not_found);
            }
          }
        }
      }

      SECTION("error to error")
      {
        using T = expected<int, helper>;
        static_assert(std::is_nothrow_assignable_v<T &, T &&>); // required

        T a(unexpect, 3);
        a = T(unexpect, 5);
        CHECK(a.error().v == 5 * from_rval);

        a = unexpected<helper>(7);
        CHECK(a.error().v == 7 * from_rval);

#ifndef _MSC_VER
        {
          using T = expected<G, G>;
          static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> &&>);
          T a(unexpect, 0);
          a = unexpected<int>(11);
          CHECK(a.error().v == 11 * from_rval);
        }
#endif

        { // the rvalue conversion-assignment operator propagates a throwing E::operator=
          using T = expected<int, H>;
          static_assert(not std::is_nothrow_assignable_v<T &, unexpected<H> &&>);
          T a(unexpect, 7);
          a = unexpected<H>(11);
          CHECK(a.error().v == 11 * from_rval);

          try {
            a = unexpected<H>({0.0});
            FAIL();
          } catch (std::runtime_error const &e) {
            CHECK(std::strcmp(e.what(), "invalid input") == 0);
            CHECK(a.error().v == 11 * from_rval);
          }
        }
      }

      SECTION("constexpr")
      {
        using T = expected<helper, Error>;

        SECTION("from error")
        {
          constexpr auto fn = [](T &&v) constexpr -> T {
            T tmp{unexpect, Error::unknown};
            tmp = std::move(v);
            return tmp;
          };

          constexpr T a = fn(T(unexpect, Error::file_not_found));
          static_assert(a.error() == Error::file_not_found);

          constexpr T b = fn(T(std::in_place, helper_list_t(), 7));
          static_assert(b.value().v == 7 * from_rval * from_rval);

          SUCCEED();
        }

        SECTION("from value")
        {
          {
            constexpr auto fn = [](T &&v) constexpr -> T {
              T tmp{std::in_place, helper_list_t(), 13};
              tmp = std::move(v);
              return tmp;
            };

            constexpr T a = fn(T(unexpect, Error::file_not_found));
            static_assert(a.error() == Error::file_not_found);

            constexpr T b = fn(T(std::in_place, helper_list_t(), 11));
            static_assert(b.value().v == 11 * from_rval * from_rval);

            SUCCEED();
          }
        }
      }
    }

    SECTION("from lval const")
    {
      SECTION("value to value")
      {
        using T = expected<helper, Error>;
        {
          static_assert(not extension || std::is_nothrow_assignable_v<T &, T const &>);

          T a(std::in_place, 3);
          T const b(std::in_place, 5);
          a = b;
          CHECK(a.value().v == 5 * from_lval_const);

          T c(std::in_place, 7);
          a = c;
          CHECK(a.value().v == 7 * from_lval_const);

          T const d(std::in_place, 11);
          a = std::move(d);
          CHECK(a.value().v == 11 * from_lval_const);
        }

        {
          static_assert(not extension || std::is_nothrow_assignable_v<T &, helper const &>);

          T a(std::in_place, 3);
          helper const b(5);
          a = b;
          CHECK(a.value().v == 5 * from_lval_const);

          helper c(7);
          a = c;
          CHECK(a.value().v == 7 * from_lval);

          helper const d(11);
          a = std::move(d);
          CHECK(a.value().v == 11 * from_rval_const);
        }

#ifndef _MSC_VER
        {
          using T = expected<G, G>;
          static_assert(not extension || std::is_nothrow_assignable_v<T &, int const &>);
          T a(std::in_place, 3);
          int const i = 5;
          a = i;
          CHECK(a.value().v == 5 * from_rval);
        }
#endif

        { // the const-lvalue conversion-assignment operator propagates a throwing T::operator=
          using T = expected<H, Error>;
          static_assert(not std::is_nothrow_assignable_v<T &, H const &>);
          T a(std::in_place, 7);
          H const b(11);
          a = b;
          CHECK(a.value().v == 11 * from_lval_const);

          try {
            H const c({0.0});
            a = c;
            FAIL();
          } catch (std::runtime_error const &e) {
            CHECK(std::strcmp(e.what(), "invalid input") == 0);
            CHECK(a.value().v == 11 * from_lval_const);
          }
        }
      }

      SECTION("value to error")
      {
        SECTION("nothrow move")
        {
          using T = expected<int, M>;
          static_assert(not std::is_nothrow_assignable_v<T &, T const &>);

          {
            T a(std::in_place, 3);
            T const b(unexpect, 5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const * from_rval);
          }

          {
            T a(std::in_place, 4);
            try {
              T const b(unexpect, {0.0});
              a = b; // copy construction on a side of `New tmp` will throw
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.value() == 4);
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, unexpected<M> const &>);
            T a(std::in_place, 4);
            unexpected<M> const b(5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const * from_rval);
          }

          {
            T a(std::in_place, 4);
            try {
              unexpected<M> const b({0.0});
              a = b;
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.value() == 4);
            }
          }
        }

        SECTION("throwing")
        {
          using T = expected<int, E>;
          static_assert(not std::is_nothrow_assignable_v<T &, T const &>);

          {
            T a(std::in_place, 3);
            T const b(unexpect, 5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const);
          }

          {
            T a(std::in_place, 4);
            try {
              T const b(unexpect, {0.0});
              a = b;
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.value() == 4);
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, unexpected<E> const &>);
            T a(std::in_place, 4);
            unexpected<E> const b(5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const);
          }

          {
            T a(std::in_place, 4);
            try {
              unexpected<E> const b({0.0});
              a = b;
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.value() == 4);
            }
          }

          {
#ifndef _MSC_VER
            using T = expected<G, G>;
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> const &>);
            T a(std::in_place, 0);
            unexpected<int> const b(7);
            a = b;
            CHECK(a.error().v == 7);
#endif

            {
              using T = expected<helper, M>; // M used for throwing copy constructor
              static_assert(not std::is_nothrow_assignable_v<T &, unexpected<M> const &>);
              T a(std::in_place, 7);
              try {
                unexpected<M> const b({0.0});
                a = b;
                FAIL();
              } catch (std::runtime_error const &e) {
                CHECK(std::strcmp(e.what(), "invalid input") == 0);
                CHECK(a.value().v == 7);
              }
            }
          }
        }

        SECTION("nothrow copy")
        {
          using T = expected<int, C>;
          static_assert(not extension || std::is_nothrow_assignable_v<T &, T const &>);

          {
            T a(std::in_place, 3);
            T const b(unexpect, 5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const);
          }

          {
            T a(std::in_place, 4);
            try {
              T const b(unexpect, {0.0});
              a = b;
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }

          {
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<C> const &>);
            T a(std::in_place, 4);
            unexpected<C> const b(5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const);
          }

          {
            using T = expected<G, int>;
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> const &>);
            T a(std::in_place, 0);
            unexpected<int> const b(11);
            a = b;
            CHECK(a.error() == 11);
          }

          {
            T a(std::in_place, 4);
            try {
              unexpected<C> b(std::in_place, {0.0});
              a = b;
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }
        }
      }

      SECTION("error to value")
      {
        SECTION("nothrow move")
        {
          using T = expected<M, Error>;
          static_assert(not std::is_nothrow_assignable_v<T &, T const &>);

          {
            T a(unexpect, Error::file_not_found);
            T const b(std::in_place, 5);
            a = b;
            CHECK(a.value().v == 5 * from_lval_const * from_rval);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              T const b(std::in_place, {0.0});
              a = b; // copy construction on a side of `New tmp` will throw
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.error() == Error::file_not_found);
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, M const &>);
            T a(unexpect, Error::file_not_found);
            M const b(5);
            a = b;
            CHECK(a.value().v == 5 * from_lval_const * from_rval);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              M const b({0.0});
              a = b; // copy construction on a side of `New tmp` will throw
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.error() == Error::file_not_found);
            }
          }
        }

        SECTION("throwing")
        {
          using T = expected<E, Error>;
          static_assert(not std::is_nothrow_assignable_v<T &, T const &>);

          {
            T a(unexpect, Error::file_not_found);
            T const b(std::in_place, 5);
            a = b;
            CHECK(a.value().v == 5 * from_lval_const);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              T const b(std::in_place, {0.0});
              a = b;
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.error() == Error::file_not_found);
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, E const &>);
            T a(unexpect, Error::file_not_found);
            E const b(5);
            a = b;
            CHECK(a.value().v == 5 * from_lval_const);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              E const b({0.0});
              a = b;
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.error() == Error::file_not_found);
            }
          }

          {
#ifndef _MSC_VER
            using T = expected<G, G>;
            static_assert(not extension || std::is_nothrow_assignable_v<T &, int const &>);
            T a(unexpect, 0);
            int const i = 5;
            a = i;
            CHECK(a.value().v == 5);
#endif

            {
              using T = expected<M, Error>; // M used for throwing copy constructor
              static_assert(not std::is_nothrow_assignable_v<T &, M const &>);
              T a(unexpect, Error::file_not_found);
              try {
                M const b({0.0});
                a = b;
                FAIL();
              } catch (std::runtime_error const &e) {
                CHECK(std::strcmp(e.what(), "invalid input") == 0);
                CHECK(a.error() == Error::file_not_found);
              }
            }
          }
        }

        SECTION("nothrow copy")
        {
          using T = expected<C, Error>;
          static_assert(not extension || std::is_nothrow_assignable_v<T &, T const &>);

          {
            T a(unexpect, Error::file_not_found);
            T const b(std::in_place, 5);
            a = b;
            CHECK(a.value().v == 5 * from_lval_const);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              T const b(std::in_place, {0.0});
              a = b;
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }

          {
            static_assert(not extension || std::is_nothrow_assignable_v<T &, C const &>);
            T a(unexpect, Error::file_not_found);
            C const b(5);
            a = b;
            CHECK(a.value().v == 5 * from_lval_const);
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              C const b({0.0});
              a = b;
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }
        }
      }

      SECTION("error to error")
      {
        using T = expected<int, helper>;
        static_assert(not extension || std::is_nothrow_assignable_v<T &, T const &>);

        T a(unexpect, 3);
        T const b(unexpect, 5);
        a = b;
        CHECK(a.error().v == 5 * from_lval_const);

        unexpected<helper> const c(7);
        a = c;
        CHECK(a.error().v == 7 * from_lval_const);

#ifndef _MSC_VER
        {
          using T = expected<G, G>;
          static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> const &>);
          T a(unexpect, 0);
          unexpected<int> const u(7);
          a = u;
          CHECK(a.error().v == 7 * from_rval);
        }
#endif

        { // the const-lvalue conversion-assignment operator propagates a throwing E::operator=
          using T = expected<int, H>;
          static_assert(not std::is_nothrow_assignable_v<T &, unexpected<H> const &>);
          T a(unexpect, 7);
          unexpected<H> const b(11);
          a = b;
          CHECK(a.error().v == 11 * from_lval_const);

          try {
            unexpected<H> const c({0.0});
            a = c;
            FAIL();
          } catch (std::runtime_error const &e) {
            CHECK(std::strcmp(e.what(), "invalid input") == 0);
            CHECK(a.error().v == 11 * from_lval_const);
          }
        }
      }
    }

    SECTION("move-only value type")
    {
      // Copy-assignment is deleted, so only rval (move) assignment is available.
      using T = expected<helper_move_only, Error>;
      static_assert(not std::is_copy_assignable_v<T>);
      static_assert(std::is_move_assignable_v<T>);

      SECTION("value to value")
      {
        T a(std::in_place, 3);
        a = T(std::in_place, 7);
        CHECK(a.value().v == 7 * from_rval);
      }

      SECTION("error to value")
      {
        T a(unexpect, Error::unknown);
        a = T(std::in_place, 7);
        CHECK(a.value().v == 7 * from_rval);
      }
    }

    SECTION("move-only error type")
    {
      using T = expected<int, helper_move_only>;
      static_assert(not std::is_copy_assignable_v<T>);
      static_assert(std::is_move_assignable_v<T>);

      SECTION("error to error")
      {
        T a(unexpect, 3);
        a = T(unexpect, 7);
        CHECK(a.error().v == 7 * from_rval);
      }

      SECTION("value to error")
      {
        T a(std::in_place, 5);
        a = T(unexpect, 7);
        CHECK(a.error().v == 7 * from_rval);
      }
    }

    SECTION("constexpr")
    {
      SECTION("nothrow move")
      {
        using T = expected<helper, Error>;
        static_assert(std::is_nothrow_move_constructible_v<helper>);

        constexpr T c{unexpect, Error::file_not_found};
        constexpr T d{std::in_place, helper_list_t(), 5};

        SECTION("from error")
        {
          constexpr auto fn = [](auto &&v) constexpr -> T {
            T tmp{unexpect, Error::unknown};
            tmp = std::forward<decltype(v)>(v);
            return tmp;
          };

          constexpr T a = fn(c);
          static_assert(a.error() == Error::file_not_found);

          constexpr T b = fn(d);
          static_assert(b.value().v == 5 * from_lval_const * from_rval);

          constexpr T e = fn(T{std::in_place, helper_list_t(), 7});
          static_assert(e.value().v == 7 * from_rval * from_rval);

          SUCCEED();
        }

        SECTION("from value")
        {
          constexpr auto fn = [](auto &&v) constexpr -> T {
            T tmp{std::in_place, helper_list_t(), 13};
            tmp = std::forward<decltype(v)>(v);
            return tmp;
          };

          constexpr T a = fn(c);
          static_assert(a.error() == Error::file_not_found);

          constexpr T b = fn(d);
          static_assert(b.value().v == 5 * from_lval_const * from_rval);

          constexpr T e = fn(T{std::in_place, helper_list_t(), 7});
          static_assert(e.value().v == 7 * from_rval * from_rval);

          SUCCEED();
        }
      }

      SECTION("no nothrow move")
      {
        // Not actually throwing here (that wouldn't be constexpr) but use type E
        // which potentially could throw when move-constructed inside assignment.
        static_assert(not std::is_nothrow_move_constructible_v<E>);

        SECTION("from error")
        {
          using T = expected<E, Error>; // error->value: Old=Error, New=E
          constexpr T c{unexpect, Error::file_not_found};
          constexpr T d{std::in_place, helper_list_t(), 5};

          constexpr auto fn = [](auto &&v) constexpr -> T {
            T tmp{unexpect, Error::unknown};
            tmp = std::forward<decltype(v)>(v);
            return tmp;
          };

          constexpr T a = fn(c);
          static_assert(a.error() == Error::file_not_found);

          constexpr T b = fn(d);
          static_assert(b.value().v == 5 * from_lval_const * from_rval);

          constexpr T e = fn(T{std::in_place, helper_list_t(), 7});
          static_assert(e.value().v == 7 * from_rval * from_rval);

          SUCCEED();
        }

        SECTION("from value")
        {
          using T = expected<int, E>; // value->error: Old=int, New=E
          constexpr T c{unexpect, helper_list_t(), 12};
          constexpr T d{std::in_place, 42};

          constexpr auto fn = [](auto &&v) constexpr -> T {
            T tmp{std::in_place, 13};
            tmp = std::forward<decltype(v)>(v);
            return tmp;
          };

          constexpr T a = fn(c);
          static_assert(a.error().v == 12 * from_lval_const * from_rval);

          constexpr T b = fn(d);
          static_assert(b.value() == 42);

          constexpr T e = fn(T{unexpect, helper_list_t(), 3});
          static_assert(e.error().v == 3 * from_rval * from_rval);

          SUCCEED();
        }
      }
    }

    SECTION("trivial")
    {
      // [expected.object.assign] p5/p10: assignment is trivial iff T and E are both trivially
      // copy/move constructible, trivially copy/move assignable and trivially destructible
      SECTION("all trivial")
      {
        using T = expected<int, Error>;
// std::expected's assignment became trivial late: libstdc++ in GCC 16; libc++ (22) not yet
#if !defined(PFN_TEST_VALIDATION) || (defined(__GLIBCXX__) && _GLIBCXX_RELEASE >= 16)
        static_assert(std::is_trivially_copy_assignable_v<T>);
        static_assert(std::is_trivially_move_assignable_v<T>);
        static_assert(std::is_trivially_copyable_v<T>);
#endif
        static_assert(not extension || std::is_nothrow_copy_assignable_v<T>);
        static_assert(std::is_nothrow_move_assignable_v<T>);

        // all four state transitions through the trivial assignment
        static_assert([] {
          T const a(std::in_place, 12);
          T b(std::in_place, 1);
          b = a; // value to value
          T c(unexpect, Error::unknown);
          c = a; // error to value
          T d(std::in_place, 3);
          d = T(unexpect, Error::unknown); // value to error
          T e(unexpect, Error::file_not_found);
          e = T(unexpect, Error::unknown); // error to error
          return b.value() == 12 && c.value() == 12 && d.error() == Error::unknown && e.error() == Error::unknown;
        }());

        T const a(std::in_place, 12);
        T b(std::in_place, 1);
        b = a;
        CHECK(b.value() == 12);
        T c(unexpect, Error::unknown);
        c = a;
        CHECK(c.value() == 12);
        T d(std::in_place, 3);
        d = T(unexpect, Error::unknown);
        CHECK(d.error() == Error::unknown);
        T e(unexpect, Error::file_not_found);
        e = T(unexpect, Error::unknown);
        CHECK(e.error() == Error::unknown);
      }

      SECTION("non-trivial destructor")
      {
        struct dtor_t {
          int v;
          dtor_t(dtor_t const &) = default;
          dtor_t(dtor_t &&) = default;
          dtor_t &operator=(dtor_t const &) = default;
          dtor_t &operator=(dtor_t &&) = default;
          constexpr ~dtor_t() {}
        };
        static_assert(std::is_trivially_copy_assignable_v<dtor_t> && not std::is_trivially_destructible_v<dtor_t>);
        static_assert(std::is_copy_assignable_v<expected<dtor_t, Error>>);
        static_assert(not std::is_trivially_copy_assignable_v<expected<dtor_t, Error>>);
        static_assert(not std::is_trivially_move_assignable_v<expected<dtor_t, Error>>);
        static_assert(std::is_copy_assignable_v<expected<int, dtor_t>>);
        static_assert(not std::is_trivially_copy_assignable_v<expected<int, dtor_t>>);
        static_assert(not std::is_trivially_move_assignable_v<expected<int, dtor_t>>);
        SUCCEED();
      }

      SECTION("non-trivial assignment")
      {
        struct assign_t {
          int v;
          assign_t(assign_t const &) = default;
          assign_t(assign_t &&) = default;
          constexpr assign_t &operator=(assign_t const &o)
          {
            v = o.v;
            return *this;
          }
          constexpr assign_t &operator=(assign_t &&o)
          {
            v = o.v;
            return *this;
          }
        };
        static_assert(std::is_trivially_copy_constructible_v<assign_t> && std::is_trivially_destructible_v<assign_t>
                      && not std::is_trivially_copy_assignable_v<assign_t>);
        static_assert(std::is_copy_assignable_v<expected<assign_t, Error>>);
        static_assert(not std::is_trivially_copy_assignable_v<expected<assign_t, Error>>);
        static_assert(not std::is_trivially_move_assignable_v<expected<assign_t, Error>>);
        static_assert(std::is_copy_assignable_v<expected<int, assign_t>>);
        static_assert(not std::is_trivially_copy_assignable_v<expected<int, assign_t>>);
        static_assert(not std::is_trivially_move_assignable_v<expected<int, assign_t>>);
        SUCCEED();
      }

      SECTION("non-trivial construction")
      {
        // the value-to-error and error-to-value transitions construct, so a non-trivial
        // copy constructor alone disqualifies the trivial assignment
        struct ctor_t {
          int v;
          constexpr ctor_t(ctor_t const &o) : v(o.v) {}
          constexpr ctor_t(ctor_t &&o) : v(o.v) {}
          ctor_t &operator=(ctor_t const &) = default;
          ctor_t &operator=(ctor_t &&) = default;
        };
        static_assert(std::is_trivially_copy_assignable_v<ctor_t> && std::is_trivially_destructible_v<ctor_t>
                      && not std::is_trivially_copy_constructible_v<ctor_t>);
        static_assert(std::is_copy_assignable_v<expected<ctor_t, Error>>);
        static_assert(not std::is_trivially_copy_assignable_v<expected<ctor_t, Error>>);
        static_assert(not std::is_trivially_move_assignable_v<expected<ctor_t, Error>>);
        static_assert(std::is_copy_assignable_v<expected<int, ctor_t>>);
        static_assert(not std::is_trivially_copy_assignable_v<expected<int, ctor_t>>);
        static_assert(not std::is_trivially_move_assignable_v<expected<int, ctor_t>>);
        SUCCEED();
      }

      SECTION("copy and move split")
      {
        struct move_split_t { // trivial copy assignment; user-provided move assignment
          int v;
          move_split_t(move_split_t const &) = default;
          move_split_t(move_split_t &&) = default;
          move_split_t &operator=(move_split_t const &) = default;
          constexpr move_split_t &operator=(move_split_t &&o)
          {
            v = o.v;
            return *this;
          }
        };
// std::expected's assignment became trivial late: libstdc++ in GCC 16; libc++ (22) not yet
#if !defined(PFN_TEST_VALIDATION) || (defined(__GLIBCXX__) && _GLIBCXX_RELEASE >= 16)
        static_assert(std::is_trivially_copy_assignable_v<expected<move_split_t, Error>>);
#endif
        static_assert(not std::is_trivially_move_assignable_v<expected<move_split_t, Error>>);

        struct copy_split_t { // user-provided copy assignment; trivial move assignment
          int v;
          copy_split_t(copy_split_t const &) = default;
          copy_split_t(copy_split_t &&) = default;
          constexpr copy_split_t &operator=(copy_split_t const &o)
          {
            v = o.v;
            return *this;
          }
          copy_split_t &operator=(copy_split_t &&) = default;
        };
        static_assert(not std::is_trivially_copy_assignable_v<expected<copy_split_t, Error>>);
// std::expected's assignment became trivial late: libstdc++ in GCC 16; libc++ (22) not yet
#if !defined(PFN_TEST_VALIDATION) || (defined(__GLIBCXX__) && _GLIBCXX_RELEASE >= 16)
        static_assert(std::is_trivially_move_assignable_v<expected<copy_split_t, Error>>);
#endif
        SUCCEED();
      }

      SECTION("not nothrow move constructible")
      {
        // [expected.object.assign] p4: the copy assignment additionally requires
        // is_nothrow_move_constructible_v of T or E; a trivially copyable type with a
        // deleted move constructor fails it, and no trivial trait can restore it
        struct no_move_t {
          int v;
          no_move_t(no_move_t const &) = default;
          no_move_t(no_move_t &&) = delete;
          no_move_t &operator=(no_move_t const &) = default;
        };
        static_assert(std::is_trivially_copy_constructible_v<no_move_t>
                      && std::is_trivially_copy_assignable_v<no_move_t> && std::is_trivially_destructible_v<no_move_t>);
        static_assert(not std::is_move_constructible_v<no_move_t>);
        static_assert(not std::is_copy_assignable_v<expected<no_move_t, no_move_t>>);
        // one nothrow-move-constructible side restores the operator, in its trivial form
        static_assert(std::is_copy_assignable_v<expected<no_move_t, Error>>);
        static_assert(std::is_copy_assignable_v<expected<int, no_move_t>>);
// std::expected's assignment became trivial late: libstdc++ in GCC 16; libc++ (22) not yet
#if !defined(PFN_TEST_VALIDATION) || (defined(__GLIBCXX__) && _GLIBCXX_RELEASE >= 16)
        static_assert(std::is_trivially_copy_assignable_v<expected<no_move_t, Error>>);
        static_assert(std::is_trivially_copy_assignable_v<expected<int, no_move_t>>);
#endif
        SUCCEED();
      }

      SECTION("deleted assignment")
      {
        struct no_assign_t {
          int v;
          no_assign_t(no_assign_t const &) = default;
          no_assign_t &operator=(no_assign_t const &) = delete;
        };
        static_assert(not std::is_copy_assignable_v<expected<no_assign_t, Error>>);
        static_assert(not std::is_copy_assignable_v<expected<int, no_assign_t>>);
        SUCCEED();
      }
    }
  }

  SECTION("emplace")
  {
    using T = expected<helper_t<prop::regular>, Error>;
    SECTION("value to value")
    {
      {
        T a(std::in_place, 13);
        a.emplace(2, 3, 5);
        CHECK(a.value().v == 2 * 3 * 5);
      }

      {
        T a(std::in_place, 13);
        a.emplace({7.0, 11.0});
        CHECK(a.value().v == 7 * 11);
      }
    }

    SECTION("error to value")
    {
      {
        T a(unexpect, Error::file_not_found);
        a.emplace(2, 3, 5);
        CHECK(a.value().v == 2 * 3 * 5);
      }

      {
        T a(unexpect, Error::file_not_found);
        a.emplace({7.0, 11.0});
        CHECK(a.value().v == 7 * 11);
      }
    }

    SECTION("move-only value type")
    {
      // emplace constructs in place, so it needs neither copy nor move of the value.
      expected<helper_move_only_t<prop::regular>, Error> a(unexpect, Error::file_not_found);
      a.emplace(7);
      CHECK(a.value().v == 7);
    }

    SECTION("immovable value type")
    {
      expected<helper_immovable_t<prop::regular>, Error> a(unexpect, Error::unknown);
      a.emplace(6, 7);
      CHECK(a.value().v == 6 * 7);
    }

    SECTION("constexpr")
    {
      using T = expected<helper, Error>;
      constexpr helper c{helper_list_t(), 5};

      SECTION("from error")
      {
        constexpr auto fn = [](auto &&...args) constexpr -> T {
          T tmp{unexpect, Error::unknown};
          tmp.emplace(std::forward<decltype(args)>(args)...);
          return tmp;
        };

        constexpr T a = fn(c);
        static_assert(a.value().v == 5 * from_lval_const * from_rval);

        constexpr T b = fn(helper_list_t{3.0, 11.0}, 7);
        static_assert(b.value().v == 3 * 11 * 7 * from_rval);

        SUCCEED();
      }

      SECTION("from value")
      {
        {
          constexpr auto fn = [](auto &&...args) constexpr -> T {
            T tmp{std::in_place, helper_list_t(), 13};
            tmp.emplace(std::forward<decltype(args)>(args)...);
            return tmp;
          };

          constexpr T a = fn(c);
          static_assert(a.value().v == 5 * from_lval_const * from_rval);

          constexpr T b = fn(helper_list_t{3.0, 11.0}, 7);
          static_assert(b.value().v == 3 * 11 * 7 * from_rval);

          SUCCEED();
        }
      }

      SECTION("throwing constructor")
      {
        constexpr auto fn = [](auto &&...args) constexpr -> bool {
          return requires { std::declval<T>().emplace(std::forward<decltype(args)>(args)...); };
        };

        static_assert(not fn(1, 2));

        SUCCEED();
      }
    }
  }

  SECTION("swap")
  {
    SECTION("non-swappable")
    {
      struct A : non_swappable<A> {};
      static_assert(not std::is_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(std::is_nothrow_move_constructible_v<A>);

      static_assert(not extension || not is_swappable<expected<int, A>>);
      static_assert(not extension || not is_swappable<expected<A, int>>);

      SUCCEED();
    }

    SECTION("non-move-constructible")
    {
      struct A : swappable<A> {
        A(A &&) = delete;
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(not std::is_nothrow_swappable_v<A>);
      static_assert(not std::is_move_constructible_v<A>);

      static_assert(not is_swappable<expected<int, A>>);
      static_assert(not is_swappable<expected<A, int>>);

      SUCCEED();
    }

    SECTION("non-nothrow-move-constructible")
    {
      struct A : swappable<A> {
        A(A &&) noexcept(false) {}
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(not std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(not std::is_nothrow_move_constructible_v<A>);

      struct B : swappable<B> {
        B(B &&) noexcept(false) {}
      };
      static_assert(std::is_swappable_v<B>);
      static_assert(not std::is_nothrow_swappable_v<B>);
      static_assert(std::is_move_constructible_v<B>);
      static_assert(not std::is_nothrow_move_constructible_v<B>);

      static_assert(is_swappable<expected<int, A>>);
      static_assert(not is_nothrow_swappable<expected<int, A>>);
      static_assert(is_swappable<expected<A, int>>);
      static_assert(not is_nothrow_swappable<expected<A, int>>);
      static_assert(not is_swappable<expected<A, B>>);

      SUCCEED();
    }

    SECTION("nothrow-swappable, no-nothrow-move-constructible")
    {
      struct A : nothrow_swappable<A> {
        A(A &&) noexcept(false) {}
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(not std::is_nothrow_move_constructible_v<A>);

      struct B : nothrow_swappable<B> {
        B(B &&) noexcept(false) {}
      };
      static_assert(std::is_swappable_v<B>);
      static_assert(std::is_nothrow_swappable_v<B>);
      static_assert(std::is_move_constructible_v<B>);
      static_assert(not std::is_nothrow_move_constructible_v<B>);

      static_assert(is_swappable<expected<int, A>>);
      static_assert(not is_nothrow_swappable<expected<int, A>>);
      static_assert(is_swappable<expected<A, int>>);
      static_assert(not is_nothrow_swappable<expected<A, int>>);
      static_assert(not is_swappable<expected<A, B>>);

      SUCCEED();
    }

    SECTION("swappable, non-nothrow-move-constructible")
    {
      struct A : swappable<A> {
        A(A &&) noexcept(false) {}
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(not std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(not std::is_nothrow_move_constructible_v<A>);

      struct B : swappable<B> {
        B(B &&) noexcept(true) = default;
      };
      static_assert(std::is_swappable_v<B>);
      static_assert(not std::is_nothrow_swappable_v<B>);
      static_assert(std::is_move_constructible_v<B>);
      static_assert(std::is_nothrow_move_constructible_v<B>);

      static_assert(is_swappable<expected<int, A>>);
      static_assert(not is_nothrow_swappable<expected<int, A>>);
      static_assert(is_swappable<expected<A, int>>);
      static_assert(not is_nothrow_swappable<expected<A, int>>);

      {
        using T = expected<A, B>;
        static_assert(is_swappable<T>);
        static_assert(not is_nothrow_swappable<T>);
      }
      {
        using T = expected<B, A>;
        static_assert(is_swappable<T>);
        static_assert(not is_nothrow_swappable<T>);
      }

      SUCCEED();
    }

    SECTION("nothrow-swappable, mixed-nothrow-move-constructible")
    {
      struct A : nothrow_swappable<A> {
        A(A &&) noexcept(false) {}
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(not std::is_nothrow_move_constructible_v<A>);

      struct B : nothrow_swappable<B> {
        B(B &&) noexcept(true) = default;
      };
      static_assert(std::is_swappable_v<B>);
      static_assert(std::is_nothrow_swappable_v<B>);
      static_assert(std::is_move_constructible_v<B>);
      static_assert(std::is_nothrow_move_constructible_v<B>);

      static_assert(is_swappable<expected<int, A>>);
      static_assert(not is_nothrow_swappable<expected<int, A>>);
      static_assert(is_swappable<expected<A, int>>);
      static_assert(not is_nothrow_swappable<expected<A, int>>);

      {
        using T = expected<A, B>;
        static_assert(is_swappable<T>);
        static_assert(not is_nothrow_swappable<T>);
      }
      {
        using T = expected<B, A>;
        static_assert(is_swappable<T>);
        static_assert(not is_nothrow_swappable<T>);
      }

      SUCCEED();
    }

    SECTION("nothrow-swappable, nothrow-move-constructible")
    {
      struct A : nothrow_swappable<A> {
        A(A &&) noexcept(true) = default;
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(std::is_nothrow_move_constructible_v<A>);

      struct B : nothrow_swappable<B> {
        B(B &&) noexcept(true) = default;
      };
      static_assert(std::is_swappable_v<B>);
      static_assert(std::is_nothrow_swappable_v<B>);
      static_assert(std::is_move_constructible_v<B>);
      static_assert(std::is_nothrow_move_constructible_v<B>);

      static_assert(is_swappable<expected<int, A>>);
      static_assert(is_nothrow_swappable<expected<int, A>>);
      static_assert(is_swappable<expected<A, int>>);
      static_assert(is_nothrow_swappable<expected<A, int>>);

      {
        using T = expected<A, B>;
        static_assert(is_swappable<T>);
        static_assert(is_nothrow_swappable<T>);
      }
      {
        using T = expected<B, A>;
        static_assert(is_swappable<T>);
        static_assert(is_nothrow_swappable<T>);
      }

      SUCCEED();
    }

    SECTION("swappable, nothrow-move-constructible")
    {
      struct A : swappable<A> {
        A(A &&) noexcept(true) = default;
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(not std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(std::is_nothrow_move_constructible_v<A>);

      struct B : swappable<B> {
        B(B &&) noexcept(true) = default;
      };
      static_assert(std::is_swappable_v<B>);
      static_assert(not std::is_nothrow_swappable_v<B>);
      static_assert(std::is_move_constructible_v<B>);
      static_assert(std::is_nothrow_move_constructible_v<B>);

      static_assert(is_swappable<expected<int, A>>);
      static_assert(not is_nothrow_swappable<expected<int, A>>);
      static_assert(is_swappable<expected<A, int>>);
      static_assert(not is_nothrow_swappable<expected<A, int>>);

      {
        using T = expected<A, B>;
        static_assert(is_swappable<T>);
        static_assert(not is_nothrow_swappable<T>);
      }
      {
        using T = expected<B, A>;
        static_assert(is_swappable<T>);
        static_assert(not is_nothrow_swappable<T>);
      }

      SUCCEED();
    }

    SECTION("swap same")
    {
      SECTION("value")
      {
        using T = expected<helper, Error>;
        T a(7);
        T b(13);
        swap(a, b);
        CHECK(a.value().v == 13 * swapped);
        CHECK(b.value().v == 7 * swapped);
      }

      SECTION("error")
      {
        using T = expected<int, helper>;
        T a(unexpect, 17);
        T b(unexpect, 23);
        swap(a, b);
        CHECK(a.error().v == 23 * swapped);
        CHECK(b.error().v == 17 * swapped);
      }
    }

    SECTION("swap error/value")
    {
      using T = expected<helper, helper_t<prop::throw_value>>;
      T a(unexpect, 19);
      T b(27);
      swap(a, b);
      CHECK(a.value().v == 27 * from_rval);
      CHECK(b.error().v == 19 * from_rval * from_rval);
    }

    SECTION("swap value/error")
    {
      SECTION("nothrow")
      {
        using T = expected<helper, helper_t<prop::throw_value>>;
        T a(17);
        T b(unexpect, 29);
        swap(a, b);
        CHECK(a.error().v == 29 * from_rval * from_rval);
        CHECK(b.value().v == 17 * from_rval);
      }

      static_assert(not std::is_nothrow_move_constructible_v<helper_t<prop::throw_move | prop::runtime_move>>);
      static_assert(std::is_nothrow_move_constructible_v<helper_t<prop::runtime_move>>);
      SECTION("nothrow error")
      {
        using T = expected<helper_t<prop::throw_move | prop::runtime_move>, helper_t<prop::runtime_move>>;
        SECTION("happy path")
        {
          T a(13);
          T b(unexpect, 23);
          swap(a, b);
          CHECK(a.error().v == 23 * from_rval * from_rval);
          CHECK(b.value().v == 13 * from_rval);
        }

        SECTION("exception")
        {
          T a(std::in_place, {0.0});
          T b(unexpect, 23);
          try {
            swap(a, b);
            FAIL();
          } catch (std::runtime_error const &) {
            CHECK(a.value().v == 0);
            CHECK(b.error().v == 23 * from_rval * from_rval);
          }
        }
      }

      SECTION("nothrow value")
      {
        using T = expected<helper_t<prop::runtime_move>, helper_t<prop::throw_move | prop::runtime_move>>;
        SECTION("happy path")
        {
          T a(7);
          T b(unexpect, 11);
          swap(a, b);
          CHECK(a.error().v == 11 * from_rval);
          CHECK(b.value().v == 7 * from_rval * from_rval);
        }

        SECTION("exception")
        {
          T a(std::in_place, 13);
          T b(unexpect, {0.0});
          try {
            swap(a, b);
            FAIL();
          } catch (std::runtime_error const &) {
            CHECK(a.value().v == 13 * from_rval * from_rval);
            CHECK(b.error().v == 0);
          }
        }
      }
    }

    SECTION("constexpr")
    {
      using T = expected<int, Error>;

      SECTION("to error")
      {
        constexpr auto fn = [](T &&v) constexpr -> T {
          T tmp{unexpect, Error::unknown};
          swap(tmp, v);
          return v;
        };

        constexpr T a = fn(T(unexpect, Error::file_not_found));
        static_assert(a.error() == Error::unknown);

        constexpr T b = fn(T(12));
        static_assert(b.error() == Error::unknown);

        SUCCEED();
      }

      SECTION("to value")
      {
        constexpr auto fn = [](T &&v) constexpr -> T {
          T tmp{7};
          swap(tmp, v);
          return v;
        };

        constexpr T a = fn(T(unexpect, Error::file_not_found));
        static_assert(a.value() == 7);

        constexpr T b = fn(T(12));
        static_assert(b.value() == 7);

        SUCCEED();
      }
    }
  }

  SECTION("accessors")
  {
    SECTION("value")
    {
      using T = expected<helper, Error>;

      {
        T a = {11};
        CHECK(a.value().v == 11);
        CHECK(std::as_const(a).value().v == 11);
        CHECK(std::move(std::as_const(a)).value().v == 11);
        CHECK(std::move(a).value().v == 11);

        static_assert(std::is_same_v<decltype(a.value()), helper &>);
        static_assert(std::is_same_v<decltype(std::as_const(a).value()), helper const &>);
        static_assert(std::is_same_v<decltype(std::move(a).value()), helper &&>);
        static_assert(std::is_same_v<decltype(std::move(std::as_const(a)).value()), helper const &&>);
      }

      {
        T a = {13};
        CHECK(a);
        helper b{1};
        CHECK((b = a.value()).v == 13 * from_lval);
        CHECK((b = std::as_const(a).value()).v == 13 * from_lval_const);
        CHECK((b = std::move(std::as_const(a)).value()).v == 13 * from_rval_const);
        CHECK((b = std::move(a).value()).v == 13 * from_rval);
      }

      SECTION("operators")
      {
        static_assert(std::is_same_v<decltype(std::declval<T &>().operator->()), helper *>);
        static_assert(std::is_same_v<decltype(std::declval<T const &>().operator->()), helper const *>);
        static_assert(std::is_same_v<decltype(std::declval<T &&>().operator->()), helper *>);
        static_assert(std::is_same_v<decltype(std::declval<T const &&>().operator->()), helper const *>);
        static_assert(noexcept(std::declval<T &>().operator->()));
        static_assert(noexcept(std::declval<T const &>().operator->()));
        static_assert(noexcept(std::declval<T &&>().operator->()));
        static_assert(noexcept(std::declval<T const &&>().operator->()));
        static_assert(std::is_same_v<decltype(*std::declval<T &>()), helper &>);
        static_assert(std::is_same_v<decltype(*std::declval<T const &>()), helper const &>);
        static_assert(std::is_same_v<decltype(*std::declval<T &&>()), helper &&>);
        static_assert(std::is_same_v<decltype(*std::declval<T const &&>()), helper const &&>);
        static_assert(noexcept(*std::declval<T &>()));
        static_assert(noexcept(*std::declval<T const &>()));
        static_assert(noexcept(*std::declval<T &&>()));
        static_assert(noexcept(*std::declval<T const &&>()));

        {
          static_assert([] {
            T a{std::in_place, helper_list_t{}, 1};
            a->v = 13;
            return (                                    //
                a->v == 13                              //
                && std::as_const(a)->v == 13            //
                && std::move(a)->v == 13                //
                && std::move(std::as_const(a))->v == 13 //
                && (*a).v == 13                         //
                && (*std::as_const(a)).v == 13          //
                && (*std::move(a)).v == 13              //
                && (*std::move(std::as_const(a))).v == 13);
          }());

          T a = {17};
          helper b{1};
          CHECK(a);
          CHECK((b = *a).v == 17 * from_lval);
          CHECK((b = *std::as_const(a)).v == 17 * from_lval_const);
          CHECK((b = *std::move(std::as_const(a))).v == 17 * from_rval_const);
          CHECK((b = *std::move(a)).v == 17 * from_rval);
        }
      }

      SECTION("throwing")
      {
        T a{unexpect, Error::file_not_found};
        CHECK(!a);

        try {
          auto _ = a.value();
          FAIL();
        } catch (bad_expected_access<Error> const &e) {
          CHECK(e.error() == Error::file_not_found);
        }

        try {
          auto _ = std::as_const(a).value();
          FAIL();
        } catch (bad_expected_access<Error> const &e) {
          CHECK(e.error() == Error::file_not_found);
        }

        try {
          auto _ = std::move(std::as_const(a)).value();
          FAIL();
        } catch (bad_expected_access<Error> const &e) {
          CHECK(e.error() == Error::file_not_found);
        }

        try {
          auto _ = std::move(a).value();
          FAIL();
        } catch (bad_expected_access<Error> const &e) {
          CHECK(e.error() == Error::file_not_found);
        }
      }
    }

    SECTION("error")
    {
      using T = expected<int, helper>;
      static_assert(std::is_same_v<decltype(std::declval<T &>().error()), helper &>);
      static_assert(std::is_same_v<decltype(std::declval<T const &>().error()), helper const &>);
      static_assert(std::is_same_v<decltype(std::declval<T &&>().error()), helper &&>);
      static_assert(std::is_same_v<decltype(std::declval<T const &&>().error()), helper const &&>);
      static_assert(noexcept(std::declval<T &>().error()));
      static_assert(noexcept(std::declval<T const &>().error()));
      static_assert(noexcept(std::declval<T &&>().error()));
      static_assert(noexcept(std::declval<T const &&>().error()));

      T a{unexpect, 17};
      CHECK(a.error().v == 17);
      CHECK(std::as_const(a).error().v == 17);
      CHECK(std::move(std::as_const(a)).error().v == 17);
      CHECK(std::move(a).error().v == 17);

      {
        helper b{1};
        CHECK((b = a.error()).v == 17 * from_lval);
        CHECK((b = std::as_const(a).error()).v == 17 * from_lval_const);
        CHECK((b = std::move(std::as_const(a)).error()).v == 17 * from_rval_const);
        CHECK((b = std::move(a).error()).v == 17 * from_rval);
      }
    }

    SECTION("value_or")
    {
      using T = expected<helper, Error>;
      static_assert(not noexcept(std::declval<T>().value_or(std::declval<int>())));
      static_assert(not extension || noexcept(std::declval<T>().value_or(std::declval<helper_list_t>())));
      static_assert(not noexcept(std::declval<T &>().value_or(std::declval<int>())));
      static_assert(not extension || noexcept(std::declval<T &>().value_or(std::declval<helper_list_t>())));

      SECTION("default template parameter")
      {
        // std::expected's value_or gained the `= remove_cv_t<T>` default late: libstdc++ in GCC 15,
        // libc++ in LLVM 22. Older implementations don't have this default, so we can't test it there.
#if !defined(PFN_TEST_VALIDATION) || (defined(_LIBCPP_VERSION) && _LIBCPP_VERSION >= 220000)                           \
    || (defined(__GLIBCXX__) && _GLIBCXX_RELEASE >= 15)
        using D = expected<int, Error>;
        static_assert(requires(D &e) { e.value_or({}); });             // const & overload
        static_assert(requires(D &&e) { std::move(e).value_or({}); }); // && overload
#endif
        SUCCEED();
      }

#ifndef _MSC_VER
      SECTION("value")
      {
        T a(7);
        CHECK(a.value_or(0) == helper(7 * from_lval_const));
        CHECK(std::as_const(a).value_or(0) == helper(7 * from_lval_const));
        CHECK(std::move(std::as_const(a)).value_or(0) == helper(7 * from_lval_const));
        CHECK(std::move(a).value_or(0) == helper(7 * from_rval));
      }

      SECTION("error")
      {
        {
          T a(unexpect, Error::file_not_found);
          CHECK(a.value_or(13) == helper(13));
          CHECK(std::move(a).value_or(5) == helper(5));
        }

        {
          T const a(unexpect, Error::unknown);
          helper b(11);
          CHECK(a.value_or(b) == helper(11 * from_lval));
          CHECK(a.value_or(std::as_const(b)) == helper(11 * from_lval_const));
          CHECK(a.value_or(std::move(std::as_const(b))) == helper(11 * from_rval_const));
          CHECK(a.value_or(std::move(b)) == helper(11 * from_rval));
        }
      }
#endif

      SECTION("noexcept extension")
      {
        {
          using T = expected<helper_t<prop::throw_copy | prop::throw_value>, Error>;
          static_assert(not std::is_nothrow_copy_constructible_v<T::value_type>);
          static_assert(std::is_nothrow_move_constructible_v<T::value_type>);
          static_assert(not std::is_nothrow_convertible_v<int, T::value_type>);
          static_assert(std::is_nothrow_convertible_v<helper_list_t, T::value_type>);

          static_assert(not noexcept(std::declval<T>().value_or(std::declval<int>())));
          static_assert(not extension || noexcept(std::declval<T>().value_or(std::declval<helper_list_t>())));
          static_assert(not noexcept(std::declval<T &>().value_or(std::declval<int>())));
          static_assert(not noexcept(std::declval<T &>().value_or(std::declval<helper_list_t>())));
        }

        {
          using T = expected<helper_t<prop::throw_move | prop::throw_value>, Error>;
          static_assert(std::is_nothrow_copy_constructible_v<T::value_type>);
          static_assert(not std::is_nothrow_move_constructible_v<T::value_type>);
          static_assert(not std::is_nothrow_convertible_v<int, T::value_type>);
          static_assert(std::is_nothrow_convertible_v<helper_list_t, T::value_type>);

          static_assert(not noexcept(std::declval<T>().value_or(std::declval<int>())));
          static_assert(not noexcept(std::declval<T>().value_or(std::declval<helper_list_t>())));
          static_assert(not noexcept(std::declval<T &>().value_or(std::declval<int>())));
          static_assert(not extension || noexcept(std::declval<T &>().value_or(std::declval<helper_list_t>())));
        }

        SUCCEED();
      }

#ifndef _MSC_VER
      SECTION("constexpr")
      {
        using T = expected<helper, Error>;
        constexpr helper c{helper_list_t(), 7};

        SECTION("lval const")
        {
          {
            constexpr T a(std::in_place, {3.0}, 5);
            static_assert(a.value_or(c).v == 3 * 5 * from_lval_const);
          }
          {
            constexpr T a(unexpect, Error::unknown);
            static_assert(a.value_or(c).v == 7 * from_lval_const);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{std::in_place, {3.0}, 5}.value_or(c).v == 3 * 5 * from_rval);
          static_assert(T{unexpect, Error::unknown}.value_or(c).v == 7 * from_lval_const);
          static_assert(T{unexpect, Error::unknown}.value_or(helper(helper_list_t{7.0}, 3)).v == 7 * 3 * from_rval);

          SUCCEED();
        }
      }
#endif
    }

    SECTION("error_or")
    {
      using T = expected<int, helper>;
      SECTION("noexcept")
      {
        static_assert(not noexcept(std::declval<T>().error_or(std::declval<int>())));
        static_assert(not extension || noexcept(std::declval<T>().error_or(std::declval<helper_list_t>())));
        static_assert(not noexcept(std::declval<T &>().error_or(std::declval<int>())));
        static_assert(not extension || noexcept(std::declval<T &>().error_or(std::declval<helper_list_t>())));
      }

      SECTION("error")
      {
        T a(unexpect, 7);
        CHECK(a.error_or(0) == helper(7 * from_lval_const));
        CHECK(std::as_const(a).error_or(0) == helper(7 * from_lval_const));
        CHECK(std::move(std::as_const(a)).error_or(0) == helper(7 * from_lval_const));
        CHECK(std::move(a).error_or(0) == helper(7 * from_rval));
      }

      SECTION("value")
      {
        {
          T a(17);
          CHECK(a.error_or(17) == helper(17));
          CHECK(std::move(a).error_or(5) == helper(5));
        }

        {
          T const a(23);
          helper b(11);
          CHECK(a.error_or(b) == helper(11 * from_lval));
          CHECK(a.error_or(std::as_const(b)) == helper(11 * from_lval_const));
          CHECK(a.error_or(std::move(std::as_const(b))) == helper(11 * from_rval_const));
          CHECK(a.error_or(std::move(b)) == helper(11 * from_rval));
        }
      }

      SECTION("noexcept extension")
      {
        {
          using T = expected<int, helper_t<prop::throw_copy | prop::throw_value>>;
          static_assert(not std::is_nothrow_copy_constructible_v<T::error_type>);
          static_assert(std::is_nothrow_move_constructible_v<T::error_type>);
          static_assert(not std::is_nothrow_convertible_v<int, T::error_type>);
          static_assert(std::is_nothrow_convertible_v<helper_list_t, T::error_type>);

          static_assert(not noexcept(std::declval<T>().error_or(std::declval<int>())));
          static_assert(not extension || noexcept(std::declval<T>().error_or(std::declval<helper_list_t>())));
          static_assert(not noexcept(std::declval<T &>().error_or(std::declval<int>())));
          static_assert(not noexcept(std::declval<T &>().error_or(std::declval<helper_list_t>())));
        }

        {
          using T = expected<int, helper_t<prop::throw_move | prop::throw_value>>;
          static_assert(std::is_nothrow_copy_constructible_v<T::error_type>);
          static_assert(not std::is_nothrow_move_constructible_v<T::error_type>);
          static_assert(not std::is_nothrow_convertible_v<int, T::error_type>);
          static_assert(std::is_nothrow_convertible_v<helper_list_t, T::error_type>);

          static_assert(not noexcept(std::declval<T>().error_or(std::declval<int>())));
          static_assert(not noexcept(std::declval<T>().error_or(std::declval<helper_list_t>())));
          static_assert(not noexcept(std::declval<T &>().error_or(std::declval<int>())));
          static_assert(not extension || noexcept(std::declval<T &>().error_or(std::declval<helper_list_t>())));
        }

        SUCCEED();
      }

      SECTION("constexpr")
      {
        using T = expected<int, helper>;
        constexpr helper c{helper_list_t(), 7};

        SECTION("lval const")
        {
          {
            constexpr T a(unexpect, {3.0}, 5);
            static_assert(a.error_or(c).v == 3 * 5 * from_lval_const);
          }

          {
            constexpr T a(std::in_place, 13);
            static_assert(a.error_or(c).v == 7 * from_lval_const);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{unexpect, {3.0}, 5}.error_or(c).v == 3 * 5 * from_rval);
          static_assert(T{std::in_place, 13}.error_or(c).v == 7 * from_lval_const);
          static_assert(T{std::in_place, 13}.error_or(helper(helper_list_t{7.0}, 3)).v == 7 * 3 * from_rval);

          SUCCEED();
        }
      }
    }

    SECTION("predicates")
    {
      using T = expected<int, helper>;
      static_assert(std::is_same_v<decltype(std::declval<T const &>().operator bool()), bool>);
      static_assert(std::is_same_v<decltype(std::declval<T const &>().has_value()), bool>);
      static_assert(noexcept(std::declval<T const &>().operator bool()));
      static_assert(noexcept(std::declval<T const &>().has_value()));
#ifndef PFN_TEST_VALIDATION
      static_assert(std::is_same_v<decltype(std::declval<T const &>().has_error()), bool>);
      static_assert(noexcept(std::declval<T const &>().has_error()));
#endif

      SUCCEED();
    }
  }

  SECTION("monadic functions")
  {
    SECTION("and_then")
    {
#if !defined(PFN_TEST_NESTED) || defined(PFN_TEST_VALIDATION)
      SECTION("result references") { check_monadic_result_references<expected<int, int>, false, extension>(); }
      SECTION("immovable prvalue") { check_monadic_prvalue<expected<int, int>, false, extension>(); }
#endif
      SECTION("constructibility constraints")
      {
        using O = expected<int, monadic_move_only>;
        using F = decltype([](int) -> expected<int, monadic_move_only> { return {}; });
        static_assert(not has_and_then<O &, F>);
        static_assert(not has_and_then<O const &, F>);
        static_assert(not has_and_then<O const &&, F>);
        static_assert(has_and_then<O &&, F>);
        static_assert(not has_and_then<O &, int>);
        SUCCEED();
      }

      SECTION("copy fallback")
      {
        using O = expected<int, monadic_copy_only>;
        using F = monadic_lvalue_callback<expected<int, monadic_copy_only>>;
        static_assert(std::is_constructible_v<monadic_copy_only, monadic_copy_only const &>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only &&>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only const &&>);
        static_assert(std::is_invocable_v<F, int const &>);
        static_assert(not std::is_invocable_v<F, int &&>);
        static_assert(not std::is_invocable_v<F, int const &&>);
        constexpr auto check = [] {
          O a(7);
          O e(unexpect, 9);
          auto value = std::move(a).and_then(F{});
          auto error = std::move(e).and_then(F{});
          return value.has_value() && not error.has_value() && *value == 0 && error.error().value == 9;
        };
        static_assert(check());
        CHECK(check());
      }

      SECTION("value")
      {
        using T = expected<helper, Error>;
        constexpr auto fn
            = [](auto &&a) constexpr -> expected<int, Error> { return helper(std::forward<decltype(a)>(a)).v * 2; };

        T a(7);

        // extension: conditional noexcept, keyed on the callable and on copying the error
        constexpr auto nx = [](auto &&) noexcept -> expected<int, Error> { return {0}; };
        static_assert(not extension || noexcept(a.and_then(nx)));
        static_assert(not extension || not noexcept(a.and_then(fn)));

        CHECK(a.and_then(fn).value() == 7 * 2 * from_lval);
        CHECK(std::as_const(a).and_then(fn).value() == 7 * 2 * from_lval_const);
        CHECK(std::move(std::as_const(a)).and_then(fn).value() == 7 * 2 * from_rval_const);
        CHECK(std::move(a).and_then(fn).value() == 7 * 2 * from_rval);
      }

      SECTION("error")
      {
        using T = expected<int, helper>;
        constexpr auto fn = [](auto &&) constexpr -> expected<int, helper> { return {0}; };

        T a(unexpect, 11);
        CHECK(a.and_then(fn).error().v == 11 * from_lval);
        CHECK(std::as_const(a).and_then(fn).error().v == 11 * from_lval_const);
        CHECK(std::move(std::as_const(a)).and_then(fn).error().v == 11 * from_rval_const);
        CHECK(std::move(a).and_then(fn).error().v == 11 * from_rval);
      }

      SECTION("constexpr")
      {
        using T = expected<helper, Error>;
        constexpr helper c{helper_list_t(), 7};
        constexpr auto fn
            = [](auto &&a) constexpr -> expected<int, Error> { return helper(std::forward<decltype(a)>(a)).v * 3; };

        SECTION("lval const")
        {
          {
            constexpr T a(std::in_place, {3.0}, 5);
            static_assert(a.and_then(fn).value() == 3 * 3 * 5 * from_lval_const);
          }

          {
            constexpr T a(unexpect, Error::file_not_found);
            static_assert(a.and_then(fn).error() == Error::file_not_found);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{std::in_place, {3.0}, 5}.and_then(fn) == 3 * 3 * 5 * from_rval);
          static_assert(T{unexpect, Error::file_not_found}.and_then(fn).error() == Error::file_not_found);

          SUCCEED();
        }

        SECTION("lval")
        {
          static_assert([&fn] {
            T a{std::in_place, {3.0}, 5};
            T b{unexpect, Error::file_not_found};
            return a.and_then(fn).value() == 3 * 3 * 5 * from_lval //
                   && b.and_then(fn).error() == Error::file_not_found;
          }());

          SUCCEED();
        }

        SECTION("rval const")
        {
          static_assert([&fn] {
            T a{std::in_place, {3.0}, 5};
            T b{unexpect, Error::file_not_found};
            return std::move(std::as_const(a)).and_then(fn).value() == 3 * 3 * 5 * from_rval_const //
                   && std::move(std::as_const(b)).and_then(fn).error() == Error::file_not_found;
          }());

          SUCCEED();
        }
      }

      SECTION("move-only type")
      {
        using T = std::unique_ptr<int>;
        expected<T, Error> e(std::in_place, std::make_unique<int>(42));
        static_assert(std::is_same_v<decltype(std::move(e)), expected<T, Error> &&>);
        auto res = std::move(e).and_then([](T p) -> expected<int, Error> { return *p + 1; });
        CHECK(res.value() == 43);
      }
    }

    SECTION("or_else")
    {
#if !defined(PFN_TEST_NESTED) || defined(PFN_TEST_VALIDATION)
      SECTION("result references") { check_monadic_result_references<expected<int, int>, true, extension>(); }
      SECTION("immovable prvalue") { check_monadic_prvalue<expected<int, int>, true, extension>(); }
#endif
      SECTION("constructibility constraints")
      {
        using O = expected<monadic_move_only, int>;
        using F = decltype([](int) -> expected<monadic_move_only, int> { return {}; });
        static_assert(not has_or_else<O &, F>);
        static_assert(not has_or_else<O const &, F>);
        static_assert(not has_or_else<O const &&, F>);
        static_assert(has_or_else<O &&, F>);
        static_assert(not has_or_else<O &, int>);
        SUCCEED();
      }

      SECTION("copy fallback")
      {
        using O = expected<monadic_copy_only, int>;
        using F = monadic_lvalue_callback<expected<monadic_copy_only, int>>;
        static_assert(std::is_constructible_v<monadic_copy_only, monadic_copy_only const &>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only &&>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only const &&>);
        static_assert(std::is_invocable_v<F, int const &>);
        static_assert(not std::is_invocable_v<F, int &&>);
        static_assert(not std::is_invocable_v<F, int const &&>);
        constexpr auto check = [] {
          O a(std::in_place, 7);
          O e(unexpect, 9);
          auto value = std::move(a).or_else(F{});
          auto error = std::move(e).or_else(F{});
          return value.has_value() && error.has_value() && value->value == 7 && error->value == 0;
        };
        static_assert(check());
        CHECK(check());
      }

      SECTION("error")
      {
        using T = expected<bool, helper>;
        constexpr auto fn = [](auto &&a) constexpr -> expected<bool, int> {
          return unexpected<int>(helper(std::forward<decltype(a)>(a)).v * 3);
        };

        T a(unexpect, 5);
        CHECK(a.or_else(fn).error() == 5 * 3 * from_lval);
        CHECK(std::as_const(a).or_else(fn).error() == 5 * 3 * from_lval_const);
        CHECK(std::move(std::as_const(a)).or_else(fn).error() == 5 * 3 * from_rval_const);
        CHECK(std::move(a).or_else(fn).error() == 5 * 3 * from_rval);
      }

      SECTION("value")
      {
        using T = expected<helper, Error>;
        constexpr auto fn = [](auto &&) constexpr -> expected<helper, int> { return {0}; };

        T a(13);

        // extension: conditional noexcept, keyed on the callable and on copying the value
        // (helper's copy constructor is noexcept; a throwing copy makes that conjunct false)
        constexpr auto nx = [](auto &&) noexcept -> expected<helper, int> { return {0}; };
        static_assert(not extension || noexcept(a.or_else(nx)));
        static_assert(not extension || not noexcept(a.or_else(fn)));
        struct throwing_copy_t {
          throwing_copy_t() = default;
          throwing_copy_t(throwing_copy_t const &) {}
        };
        constexpr auto nxt = [](auto &&) noexcept -> expected<throwing_copy_t, int> { return {}; };
        static_assert(not extension
                      || not noexcept(std::declval<expected<throwing_copy_t, Error> const &>().or_else(nxt)));

        CHECK(a.or_else(fn).value().v == 13 * from_lval);
        CHECK(std::as_const(a).or_else(fn).value().v == 13 * from_lval_const);
        CHECK(std::move(std::as_const(a)).or_else(fn).value().v == 13 * from_rval_const);
        CHECK(std::move(a).or_else(fn).value().v == 13 * from_rval);
      }

      SECTION("constexpr")
      {
        using T = expected<int, helper>;
        constexpr helper c{helper_list_t(), 7};
        constexpr auto fn
            = [](auto &&a) constexpr -> expected<int, int> { return helper(std::forward<decltype(a)>(a)).v * 3; };

        SECTION("lval const")
        {
          {
            constexpr T a(std::in_place, 5);
            static_assert(a.or_else(fn).value() == 5);
          }

          {
            constexpr T a(unexpect, {3.0}, 5);
            static_assert(a.or_else(fn).value() == 3 * 3 * 5 * from_lval_const);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{unexpect, {3.0}, 5}.or_else(fn).value() == 3 * 3 * 5 * from_rval);
          static_assert(T{std::in_place, 13}.or_else(fn).value() == 13);

          SUCCEED();
        }

        SECTION("lval")
        {
          static_assert([&fn] {
            T a{std::in_place, 13};
            T b{unexpect, {3.0}, 5};
            return a.or_else(fn).value() == 13 //
                   && b.or_else(fn).value() == 3 * 3 * 5 * from_lval;
          }());

          SUCCEED();
        }

        SECTION("rval const")
        {
          static_assert([&fn] {
            T a{std::in_place, 13};
            T b{unexpect, {3.0}, 5};
            return std::move(std::as_const(a)).or_else(fn).value() == 13 //
                   && std::move(std::as_const(b)).or_else(fn).value() == 3 * 3 * 5 * from_rval_const;
          }());

          SUCCEED();
        }
      }

      SECTION("move-only type")
      {
        using T = std::unique_ptr<int>;
        expected<int, T> e(unexpect, std::make_unique<int>(42));
        auto res = std::move(e).or_else([](T p) -> expected<int, int> { return unexpected(*p + 1); });
        CHECK(res.error() == 43);
      }
    }

    SECTION("transform")
    {
      SECTION("constructibility constraints")
      {
        using O = expected<int, monadic_move_only>;
        using F = decltype([](int) -> int { return {}; });
        static_assert(not has_transform<O &, F>);
        static_assert(not has_transform<O const &, F>);
        static_assert(not has_transform<O const &&, F>);
        static_assert(has_transform<O &&, F>);
        static_assert(not has_transform<O &, int>);
        SUCCEED();
      }

      SECTION("copy fallback")
      {
        using O = expected<int, monadic_copy_only>;
        using F = monadic_lvalue_callback<int>;
        static_assert(std::is_constructible_v<monadic_copy_only, monadic_copy_only const &>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only &&>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only const &&>);
        static_assert(std::is_invocable_v<F, int const &>);
        static_assert(not std::is_invocable_v<F, int &&>);
        static_assert(not std::is_invocable_v<F, int const &&>);
        constexpr auto check = [] {
          O a(7);
          O e(unexpect, 9);
          auto value = std::move(a).transform(F{});
          auto error = std::move(e).transform(F{});
          return value.has_value() && not error.has_value() && *value == 0 && error.error().value == 9;
        };
        static_assert(check());
        CHECK(check());
      }

      SECTION("value")
      {
        using T = expected<helper, Error>;
        constexpr auto fn = [](auto &&a) constexpr -> int { return helper(std::forward<decltype(a)>(a)).v * 2; };

        T a(7);

        // extension: conditional noexcept, keyed on the callable and the error copy -- the
        // result is direct-initialized from the invoke expression (guaranteed elision), so
        // even an immovable result type keeps it
        constexpr auto nx = [](auto &&) noexcept { return 1; };
        static_assert(not extension || noexcept(a.transform(nx)));
        static_assert(not extension || not noexcept(a.transform(fn)));
        constexpr auto nxi = [](auto &&) noexcept { return helper_immovable(3, 4); };
        static_assert(not extension || noexcept(a.transform(nxi)));

        CHECK(a.transform(fn).value() == 7 * 2 * from_lval);
        CHECK(std::as_const(a).transform(fn).value() == 7 * 2 * from_lval_const);
        CHECK(std::move(std::as_const(a)).transform(fn).value() == 7 * 2 * from_rval_const);
        CHECK(std::move(a).transform(fn).value() == 7 * 2 * from_rval);
        CHECK(a.transform([](auto &&) {}).has_value());
      }

      SECTION("error")
      {
        using T = expected<int, helper>;
        constexpr auto fn = [](auto &&) constexpr -> int { return 0; };

        T a(unexpect, 11);
        CHECK(a.transform(fn).error().v == 11 * from_lval);
        CHECK(std::as_const(a).transform(fn).error().v == 11 * from_lval_const);
        CHECK(std::move(std::as_const(a)).transform(fn).error().v == 11 * from_rval_const);
        CHECK(std::move(a).transform(fn).error().v == 11 * from_rval);
        CHECK(a.transform([](auto &&) {}).error().v == 11 * from_lval);
      }

      SECTION("direct initialization")
      {
        // the new value is direct-non-list-initialized from the invoke result: guaranteed
        // elision, so no copy/move witness factor and an immovable type works
        using T = expected<int, Error>;
        T a(7);
        auto r = a.transform([](int v) { return helper(v); });
        static_assert(std::is_same_v<decltype(r), expected<helper, Error>>);
        CHECK(r.value().v == 7);

        static_assert(not std::is_move_constructible_v<helper_immovable>);
        auto ri = a.transform([](int v) { return helper_immovable(v, 3); });
        static_assert(std::is_same_v<decltype(ri), expected<helper_immovable, Error>>);
        CHECK(ri.value().v == 7 * 3);
      }

      SECTION("constexpr")
      {
        using T = expected<helper, Error>;
        constexpr helper c{helper_list_t(), 7};
        constexpr auto fn = [](auto &&a) constexpr -> int { return helper(std::forward<decltype(a)>(a)).v * 3; };

        SECTION("lval const")
        {
          {
            constexpr T a(std::in_place, {3.0}, 5);
            static_assert(a.transform(fn).value() == 3 * 3 * 5 * from_lval_const);
          }

          {
            constexpr T a(unexpect, Error::file_not_found);
            static_assert(a.transform(fn).error() == Error::file_not_found);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{std::in_place, {3.0}, 5}.transform(fn) == 3 * 3 * 5 * from_rval);
          static_assert(T{unexpect, Error::file_not_found}.transform(fn).error() == Error::file_not_found);

          SUCCEED();
        }

        SECTION("lval")
        {
          static_assert([&fn] {
            T a{std::in_place, {3.0}, 5};
            T b{unexpect, Error::file_not_found};
            return a.transform(fn).value() == 3 * 3 * 5 * from_lval //
                   && b.transform(fn).error() == Error::file_not_found;
          }());

          SUCCEED();
        }

        SECTION("rval const")
        {
          static_assert([&fn] {
            T a{std::in_place, {3.0}, 5};
            T b{unexpect, Error::file_not_found};
            return std::move(std::as_const(a)).transform(fn).value() == 3 * 3 * 5 * from_rval_const //
                   && std::move(std::as_const(b)).transform(fn).error() == Error::file_not_found;
          }());

          SUCCEED();
        }
      }

      SECTION("move-only type")
      {
        using T = std::unique_ptr<int>;
        expected<T, Error> e(std::in_place, std::make_unique<int>(42));
        auto res = std::move(e).transform([](T p) { return *p + 1; });
        CHECK(res.value() == 43);
      }
    }

    SECTION("transform_error")
    {
      SECTION("constructibility constraints")
      {
        using O = expected<monadic_move_only, int>;
        using F = decltype([](int) -> int { return {}; });
        static_assert(not has_transform_error<O &, F>);
        static_assert(not has_transform_error<O const &, F>);
        static_assert(not has_transform_error<O const &&, F>);
        static_assert(has_transform_error<O &&, F>);
        static_assert(not has_transform_error<O &, int>);
        SUCCEED();
      }

      SECTION("copy fallback")
      {
        using O = expected<monadic_copy_only, int>;
        using F = monadic_lvalue_callback<int>;
        static_assert(std::is_constructible_v<monadic_copy_only, monadic_copy_only const &>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only &&>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only const &&>);
        static_assert(std::is_invocable_v<F, int const &>);
        static_assert(not std::is_invocable_v<F, int &&>);
        static_assert(not std::is_invocable_v<F, int const &&>);
        constexpr auto check = [] {
          O a(std::in_place, 7);
          O e(unexpect, 9);
          auto value = std::move(a).transform_error(F{});
          auto error = std::move(e).transform_error(F{});
          return value.has_value() && not error.has_value() && value->value == 7 && error.error() == 0;
        };
        static_assert(check());
        CHECK(check());
      }

      SECTION("error")
      {
        using T = expected<bool, helper>;
        constexpr auto fn = [](auto &&a) constexpr -> int { return helper(std::forward<decltype(a)>(a)).v * 3; };

        T a(unexpect, 5);
        CHECK(a.transform_error(fn).error() == 5 * 3 * from_lval);
        CHECK(std::as_const(a).transform_error(fn).error() == 5 * 3 * from_lval_const);
        CHECK(std::move(std::as_const(a)).transform_error(fn).error() == 5 * 3 * from_rval_const);
        CHECK(std::move(a).transform_error(fn).error() == 5 * 3 * from_rval);
      }

      SECTION("value")
      {
        using T = expected<helper, Error>;
        constexpr auto fn = [](auto &&) constexpr -> int { return 0; };

        T a(13);

        // extension: conditional noexcept, keyed on the callable and the value copy -- the
        // new error is direct-initialized from the invoke expression (guaranteed elision), so
        // even an immovable error type keeps it
        constexpr auto nx = [](auto &&) noexcept { return 1; };
        static_assert(not extension || noexcept(a.transform_error(nx)));
        static_assert(not extension || not noexcept(a.transform_error(fn)));
        constexpr auto nxi = [](auto &&) noexcept { return helper_immovable(3, 4); };
        static_assert(not extension || noexcept(a.transform_error(nxi)));

        CHECK(a.transform_error(fn).value().v == 13 * from_lval);
        CHECK(std::as_const(a).transform_error(fn).value().v == 13 * from_lval_const);
        CHECK(std::move(std::as_const(a)).transform_error(fn).value().v == 13 * from_rval_const);
        CHECK(std::move(a).transform_error(fn).value().v == 13 * from_rval);
      }

      SECTION("direct initialization")
      {
        // the new error is direct-non-list-initialized from the invoke result: no witness
        // factor, and an immovable type works
        using T = expected<bool, int>;
        T a(unexpect, 5);
        auto r = a.transform_error([](int e) { return helper(e); });
        static_assert(std::is_same_v<decltype(r), expected<bool, helper>>);
        CHECK(r.error().v == 5);

        static_assert(not std::is_move_constructible_v<helper_immovable>);
        auto ri = a.transform_error([](int e) { return helper_immovable(e, 3); });
        static_assert(std::is_same_v<decltype(ri), expected<bool, helper_immovable>>);
        CHECK(ri.error().v == 5 * 3);
      }

      SECTION("constexpr")
      {
        using T = expected<int, helper>;
        constexpr helper c{helper_list_t(), 7};
        constexpr auto fn = [](auto &&a) constexpr -> int { return helper(std::forward<decltype(a)>(a)).v * 3; };

        SECTION("lval const")
        {
          {
            constexpr T a(std::in_place, 5);
            static_assert(a.transform_error(fn).value() == 5);
          }

          {
            constexpr T a(unexpect, {3.0}, 5);
            static_assert(a.transform_error(fn).error() == 3 * 3 * 5 * from_lval_const);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{unexpect, {3.0}, 5}.transform_error(fn).error() == 3 * 3 * 5 * from_rval);
          static_assert(T{std::in_place, 13}.transform_error(fn).value() == 13);

          SUCCEED();
        }

        SECTION("lval")
        {
          static_assert([&fn] {
            T a{std::in_place, 13};
            T b{unexpect, {3.0}, 5};
            return a.transform_error(fn).value() == 13 //
                   && b.transform_error(fn).error() == 3 * 3 * 5 * from_lval;
          }());

          SUCCEED();
        }

        SECTION("rval const")
        {
          static_assert([&fn] {
            T a{std::in_place, 13};
            T b{unexpect, {3.0}, 5};
            return std::move(std::as_const(a)).transform_error(fn).value() == 13 //
                   && std::move(std::as_const(b)).transform_error(fn).error() == 3 * 3 * 5 * from_rval_const;
          }());

          SUCCEED();
        }
      }

      SECTION("move-only type")
      {
        using T = std::unique_ptr<int>;
        expected<int, T> e(unexpect, std::make_unique<int>(42));
        auto res = std::move(e).transform_error([](T p) { return *p + 1; });
        CHECK(res.error() == 43);
      }
    }
  }

  SECTION("equality operators")
  {
    SECTION("operand expected")
    {
      using T = expected<helper, int>;
      using U = expected<helper, bool>;

      SECTION("value and error")
      {
        T const t1{std::in_place, {12.0}};
        U const u1{unexpect, false};
        CHECK(not(t1 == u1));
        CHECK((t1 != u1));

        constexpr T t2{unexpect, 12};
        constexpr U u2{std::in_place, helper_list_t(), 13};
        static_assert(not(t2 == u2));
        static_assert(t2 != u2);
      }

      SECTION("value")
      {
        SECTION("same type")
        {
          T const t1{std::in_place, {12.0}};
          U const u1{std::in_place, {3.0}};
          CHECK(not(t1 == u1));
          CHECK((t1 != u1));

          constexpr T t2{std::in_place, {3.0}, 4};
          constexpr U u2{std::in_place, {3.0}, 2, 2};
          static_assert(t2 == u2);
          static_assert(not(t2 != u2));
          CHECK((t1 == t2));
        }

        SECTION("different types")
        {
          using V = expected<int, bool>;
          using W = expected<double, bool>;
          static_assert(V{12} == W{12.0});
          static_assert(V{15} != W{12.0});

          SUCCEED();
        }
      }

      SECTION("error")
      {
        SECTION("same type")
        {
          using V = expected<int, helper>;
          using W = expected<double, helper>;

          V const v1{unexpect, {12.0}};
          W const w1{unexpect, {3.0}};
          CHECK(not(v1 == w1));
          CHECK((v1 != w1));

          constexpr V v2{unexpect, {3.0}, 4};
          constexpr W w2{unexpect, {3.0}, 2, 2};
          static_assert(v2 == w2);
          static_assert(not(v2 != w2));
          CHECK((v1 == v2));
        }

        SECTION("different types")
        {
          using V = expected<int, int>;
          using W = expected<int, double>;
          static_assert(V{unexpect, 12} == W{unexpect, 12.0});
          static_assert(V{unexpect, 15} != W{unexpect, 12.0});

          SUCCEED();
        }
      }
    }

    SECTION("operand value")
    {
      SECTION("same type")
      {
        using T = expected<helper, int>;
        T const t1{std::in_place, {12.0}};
        helper const u1{3.0};
        helper const v1{3, 4};
        CHECK(not(t1 == u1));
        CHECK((t1 != u1));
        CHECK((t1 == v1));

        constexpr T t2{std::in_place, {3.0}, 4};
        constexpr helper u2{helper_list_t(), 3, 2, 2};
        static_assert(t2 == u2);
        static_assert(not(t2 != u2));
        CHECK((t1 == t2));
      }

      SECTION("different types")
      {
        using T = expected<int, bool>;
        constexpr T t1{std::in_place, 12};
        constexpr double u1 = 12.0;
        static_assert(t1 == u1);
        static_assert(T{15.0} != u1);

        SUCCEED();
      };

      SECTION("error state")
      {
        using T = expected<helper, int>;
        T const t1{unexpect, 12};
        helper const u1{12.0};
        CHECK(not(t1 == u1));
        CHECK((t1 != u1));

        constexpr T t2{unexpect, 12};
        constexpr helper u2{helper_list_t(), 3, 2, 2};
        static_assert(not(t2 == u2));
        static_assert(t2 != u2);
      }

      SECTION("a left operand which is not this expected answers")
      {
        // This comparison constrains itself on the OTHER operand, so its own operand is deduced
        // rather than named: naming it would leave deduction unable to reject anything, and the
        // constraint would then be evaluated for every left operand there is - including ones that
        // reach this same operator by ADL, where satisfaction would depend on itself.
        using T = expected<int, bool>;
        using F = T (*)(int); // a function pointer whose ADL reaches T
        static_assert(not can_compare<int, F>);
        static_assert(not can_compare<double, F>);
        static_assert(not can_compare<bool, F>);
        static_assert(can_compare<T, int>); // ... while the comparison it exists for still applies
        static_assert(can_compare<T, T>);
        SUCCEED();
      }

      SUCCEED();
    }

    SECTION("operand unexpected")
    {
      SECTION("same type")
      {
        using T = expected<int, helper>;
        using U = unexpected<helper>;
        T const t1{unexpect, {12.0}};
        U const u1{std::in_place, {3.0}};
        U const v1{std::in_place, {3.0, 4.0}};
        CHECK(not(t1 == u1));
        CHECK((t1 == v1));
        CHECK((t1 != u1));

        constexpr T t2{unexpect, {3.0}, 4};
        constexpr U u2{std::in_place, helper_list_t(), 3, 2, 2};
        static_assert(t2 == u2);
        static_assert(not(t2 != u2));
        CHECK((t1 == t2));
      }

      SECTION("different types")
      {
        using T = expected<int, int>;
        using U = unexpected<Error>;
        constexpr T t1{unexpect, 1};
        static_assert(t1 == U{Error::unknown});
        static_assert(t1 != U{Error::file_not_found});

        SUCCEED();
      }

      SECTION("value state")
      {
        using T = expected<int, helper>;
        using U = unexpected<helper>;
        T const t1{std::in_place, 12};
        U const u1{std::in_place, {12.0}};
        CHECK(not(t1 == u1));
        CHECK((t1 != u1));

        constexpr T t2{std::in_place, 12};
        constexpr U u2{std::in_place, helper_list_t(), 3, 2, 2};
        static_assert(not(t2 == u2));
        static_assert(t2 != u2);
      }
    }
  }
}

TEST_CASE("expected void", "[expected_void][polyfill]")
{
#ifndef PFN_TEST_VALIDATION
  constexpr bool extension = true;
#else
  constexpr bool extension = false;
#endif

  SECTION("type aliases")
  {
    using T = expected<void, helper>;
    static_assert(std::is_same_v<T::value_type, void>);
    static_assert(std::is_same_v<T::error_type, helper>);
    static_assert(std::is_same_v<T::unexpected_type, unexpected<helper>>);
    static_assert(std::is_same_v<T::rebind<int>, expected<int, helper>>);
    SUCCEED();
  }

  SECTION("constructors")
  {
    SECTION("default unavailable")
    {
      static_assert(not std::is_default_constructible_v<helper>); // prerequisite
      static_assert(not std::is_default_constructible_v<expected<helper, Error>>);
      static_assert(std::is_default_constructible_v<expected<int, helper>>);
      SUCCEED();
    }

    SECTION("default trivial")
    {
      using T = expected<void, Error>;
      static_assert(std::is_default_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_constructible_v<T>);

      constexpr T a;
      static_assert(a.has_value());
#ifndef PFN_TEST_VALIDATION
      static_assert(not a.has_error());
#endif
      SUCCEED();
    }

    struct A {
      constexpr A() noexcept(true) {}
      constexpr bool operator==(A const &) const = default;

    private:
      int v = 12;
    };

    SECTION("default noexcept(true) from value type")
    {
      using T = expected<void, Error>;
      static_assert(std::is_default_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_constructible_v<T>);

      constexpr T a;
      static_assert(a.has_value());
#ifndef PFN_TEST_VALIDATION
      static_assert(not a.has_error());
#endif

      T b;
      CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
      CHECK(not b.has_error());
#endif
    }

    struct B {
      constexpr B() noexcept(false) {}
      int v = 42;
    };

    SECTION("default ignore noexcept from error type")
    {
      using T = expected<void, B>;
      static_assert(std::is_default_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_constructible_v<T>);
      SUCCEED();
    }

    struct C {
      C() noexcept(false) { throw 7; }
    };

    SECTION("default exception thrown")
    {
      // not a problem if error type ctor is throwing
      using T = expected<void, C>;
      static_assert(std::is_default_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_constructible_v<T>);

      T b;
      CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
      CHECK(not b.has_error());
#endif
    }

    SECTION("from unexpected rval")
    {
      using T = expected<void, helper>;
      static_assert(std::is_constructible_v<T, unexpected<int>>);
      static_assert(not std::is_nothrow_constructible_v<T, unexpected<int>>);
      static_assert(std::is_constructible_v<T, unexpected<helper_list_t>>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, unexpected<helper_list_t>>);

      constexpr expected<std::byte, int> a(unexpected<bool>(true));
      static_assert(a.error() == 1);

      T const b(unexpected<int>(5));
      CHECK(b.error().v == 5);
    }

    SECTION("from unexpected lval const")
    {
      using T = expected<void, helper>;
      constexpr auto g1 = unexpected<int>(5);
      constexpr expected<std::byte, int> a(g1);
      static_assert(a.error() == 5);

      T const b(g1);
      CHECK(b.error().v == 5);
    }

    SECTION("with in_place")
    {
      using T = expected<void, Error>;
      static_assert(std::is_constructible_v<T, std::in_place_t>);
      static_assert(std::is_nothrow_constructible_v<T, std::in_place_t>);

      T const b(std::in_place);
      CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
      CHECK(not b.has_error());
#endif
    }

#ifndef PFN_TEST_VALIDATION
    SECTION("from-invoke tag ctor is private")
    {
      // is_constructible_v cannot see inaccessible ctors, so this pins the detail tag
      // ctor (used by transform_error) out of the public interface
      using T = expected<void, Error>;
      static_assert(not std::is_constructible_v<T, pfn::detail::_expected_from_invoke_t, pfn::unexpect_t, Error (*)()>);
      SUCCEED();
    }
#endif
  }

  SECTION("from other expected")
  {
    using T = expected<void, helper>;

    SECTION("rval")
    {
      static_assert(std::is_constructible_v<T, expected<void, int>>);
      static_assert(not std::is_nothrow_constructible_v<T, expected<void, int>>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, expected<void, helper_list_t>>);
      static_assert(std::is_convertible_v<expected<void, int>, T>);
      static_assert(not std::is_constructible_v<T, expected<int, helper>>);

      SECTION("value")
      {
        constexpr expected<void, int> a{expected<void, bool>{}};
        static_assert(a.has_value());

        T b{expected<void, int>{}};
        CHECK(b.has_value());
      }

      SECTION("error")
      {
        constexpr expected<void, int> a{expected<void, bool>{unexpect, true}};
        static_assert(a.error() == 1);

        T b{expected<void, int>{unexpect, 5}};
        CHECK(b.error().v == 5);
      }
    }

    SECTION("lval const")
    {
      static_assert(std::is_constructible_v<T, expected<void, int> const &>);
      static_assert(not std::is_nothrow_constructible_v<T, expected<void, int> const &>);
      static_assert(not extension || std::is_nothrow_constructible_v<T, expected<void, helper_list_t> const &>);
      static_assert(std::is_convertible_v<expected<void, int> const &, T>);
      static_assert(not std::is_constructible_v<T, expected<int, int> const &>);

      SECTION("value")
      {
        constexpr expected<void, bool> v;
        constexpr expected<void, int> a{v};
        static_assert(a.has_value());

        expected<void, int> const w;
        T b{w};
        CHECK(b.has_value());
      }

      SECTION("error")
      {
        constexpr expected<void, bool> e{unexpect, true};
        constexpr expected<void, int> a{e};
        static_assert(a.error() == 1);

        expected<void, int> const f{unexpect, 11};
        T b{f};
        CHECK(b.error().v == 11);
      }
    }
  }

  SECTION("copy, move and dtor")
  {
    SECTION("immovable error type")
    {
      // An immovable (non-copyable, non-movable) error type leaves the expected
      // neither copyable nor movable, yet it can still be built in place and observed.
      static_assert(not std::is_copy_constructible_v<expected<void, helper_immovable>>);
      static_assert(not std::is_move_constructible_v<expected<void, helper_immovable>>);

      expected<void, helper_immovable> const a(unexpect, 6, 7);
      CHECK(a.error().v == 6 * 7);

      expected<void, helper_immovable> const b(std::in_place);
      CHECK(b.has_value());
    }

    SECTION("move-only error type")
    {
      using T = expected<void, helper_move_only>;
      static_assert(not std::is_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_move_constructible_v<T>);

      T a(unexpect, 7);
      T b = std::move(a);
      CHECK(not b.has_value());
      CHECK(b.error().v == 7 * from_rval);
    }

    SECTION("trivial")
    {
      using T = expected<void, Error>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(std::is_trivially_copy_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(std::is_trivially_move_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_move_constructible_v<T>);
      static_assert(std::is_trivially_destructible_v<T>);
      static_assert(std::is_nothrow_destructible_v<T>);

      constexpr T a;
      constexpr T b = a;
      static_assert(b.has_value());
#ifndef PFN_TEST_VALIDATION
      static_assert(not b.has_error());
#endif

      {
        T a(std::in_place);
        T b = a;
        CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not b.has_error());
#endif

        T c = std::move(a);
        CHECK(c.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not c.has_error());
#endif
      }
    }

    SECTION("non-trivial error type")
    {
      using T = expected<void, helper>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(not std::is_trivially_copy_constructible_v<T>);
      static_assert(not extension || std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(std::is_nothrow_move_constructible_v<T>); // required
      static_assert(not std::is_trivially_destructible_v<T>);
      static_assert(std::is_nothrow_destructible_v<T>);

      {
        T a(unexpect, 33);
        T b = a; // no overload for lval
        CHECK(not b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(b.has_error());
#endif
        CHECK(b.error().v == 33 * from_lval_const);

        T c = std::as_const(a);
        CHECK(not c.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(c.has_error());
#endif
        CHECK(c.error().v == 33 * from_lval_const);

        T d = std::move(std::as_const(a)); // no overload for lval const
        CHECK(not d.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(d.has_error());
#endif
        CHECK(d.error().v == 33 * from_lval_const);

        T e = std::move(a);
        CHECK(not e.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(e.has_error());
#endif
        CHECK(e.error().v == 33 * from_rval);
      }
    }

    struct B {
      int v;
      constexpr B(int v) : v(v) {}
      constexpr B(B const &s) noexcept(false) : v(s.v) {};
      constexpr B(B &&s) noexcept(false) : v(s.v) {};
    };

    SECTION("noexcept(false) from error type")
    {
      using T = expected<void, B>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(not std::is_trivially_copy_constructible_v<T>);
      static_assert(not std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(not std::is_nothrow_move_constructible_v<T>); // required
      static_assert(std::is_trivially_destructible_v<T>);
      static_assert(std::is_nothrow_destructible_v<T>);

      constexpr T a(unexpect, 23);
      constexpr T b = a;
#ifndef PFN_TEST_VALIDATION
      static_assert(b.has_error() && a.error().v == b.error().v);
#else
      static_assert(not b.has_value() && a.error().v == b.error().v);
#endif

      {
        T const a(unexpect, 29);
        T b = a;
        CHECK(not b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(b.has_error());
#endif
        CHECK(b.error().v == 29);

        T c = std::move(a);
        CHECK(not c.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(c.has_error());
#endif
        CHECK(c.error().v == 29);
      }
    }

    struct C {
      constexpr C() noexcept(true) {};
      constexpr C(C const &) noexcept(true) {}; // WORKAROUND:MSVC
      constexpr ~C() noexcept(false) {};
    };

    SECTION("noexcept(false) dtor error type")
    {
      using T = expected<void, C>;
      static_assert(std::is_copy_constructible_v<T>);
      static_assert(not std::is_trivially_copy_constructible_v<T>);
      static_assert(not std::is_nothrow_copy_constructible_v<T>);
      static_assert(std::is_move_constructible_v<T>);
      static_assert(not std::is_trivially_move_constructible_v<T>);
      static_assert(not std::is_nothrow_move_constructible_v<T>); // required
      static_assert(not std::is_trivially_destructible_v<T>);

      constexpr T a(unexpect);
      constexpr T b = a;
      static_assert(not b.has_value());
#ifndef PFN_TEST_VALIDATION
      static_assert(b.has_error());
#endif

      {
        T const a(unexpect);
        T b = a;
        CHECK(not b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(b.has_error());
#endif
      }
    }
  }

  SECTION("assignment")
  {
    using M = helper_t<prop::throw_copy | prop::throw_value>;                    // nothrow move constructible
    using E = helper_t<prop::throw_copy | prop::throw_move | prop::throw_value>; // may throw on move and copy
    using C = helper_t<prop::throw_move | prop::throw_value>;                    // nothrow copy constructible
    using G
        = helper_t<prop::throw_move | prop::runtime_move>; // nothrow copy constructible; throwing move constructible
    using H = helper_t<prop::throw_copy_assign
                       | prop::throw_move_assign>; // nothrow copy/move constructible; throwing copy/move assignable
    static_assert(not std::is_nothrow_copy_constructible_v<M>);
    static_assert(std::is_nothrow_move_constructible_v<M>);
    static_assert(not std::is_nothrow_copy_constructible_v<E>);
    static_assert(not std::is_nothrow_move_constructible_v<E>);
    static_assert(std::is_nothrow_copy_constructible_v<C>);
    static_assert(not std::is_nothrow_move_constructible_v<C>);
    static_assert(std::is_nothrow_copy_constructible_v<G>);
    static_assert(not std::is_nothrow_move_constructible_v<G>);
    static_assert(std::is_nothrow_copy_constructible_v<H>);
    static_assert(std::is_nothrow_move_constructible_v<H>);
    static_assert(not std::is_nothrow_copy_assignable_v<H>);
    static_assert(not std::is_nothrow_move_assignable_v<H>);

    SECTION("from rval")
    {
      SECTION("value to value")
      {
        using T = expected<void, Error>;

        {
          static_assert(std::is_nothrow_assignable_v<T &, T &&>); // required

          T a(std::in_place);
          a = T(std::in_place);
          CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
          CHECK(not a.has_error());
#endif
        }
      }

      SECTION("value to error")
      {
        SECTION("nothrow move")
        {
          using T = expected<void, M>;
          static_assert(std::is_nothrow_assignable_v<T &, T &&>); // required

          {
            T a(std::in_place);
            a = T(unexpect, 5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<M> &&>);
            T a(std::in_place);
            a = unexpected<M>(5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            T a(std::in_place);
            try {
              a = unexpected<M>({0.0});
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }
        }

        SECTION("throwing")
        {
          using T = expected<void, E>;
          static_assert(not std::is_nothrow_assignable_v<T &, T &&>); // required

          {
            T a(std::in_place);
            a = T(unexpect, 5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            T a(std::in_place);
            try {
              a = T(unexpect, {0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
              CHECK(not a.has_error());
#endif
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, unexpected<E> &&>);
            T a(std::in_place);
            a = unexpected<E>(5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            T a(std::in_place);
            try {
              a = unexpected<E>({0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
              CHECK(not a.has_error());
#endif
            }
          }

#ifndef _MSC_VER
          {
            using T = expected<void, G>;
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> &&>);
            T a(std::in_place);
            a = unexpected<int>(11);
            CHECK(a.error().v == 11);
          }
#endif
        }

        SECTION("nothrow copy")
        {
          using T = expected<void, C>;
          static_assert(not std::is_nothrow_assignable_v<T &, T &&>); // required

          {
            T a(std::in_place);
            a = T(unexpect, 5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            T a(std::in_place);
            try {
              a = T(unexpect, {0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
              CHECK(not a.has_error());
#endif
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, unexpected<C> &&>);
            T a(std::in_place);
            a = unexpected<C>(5);
            CHECK(a.error().v == 5 * from_rval);
          }

          {
            using T = expected<void, int>;
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> &&>);
            T a(std::in_place);
            a = unexpected<int>(11);
            CHECK(a.error() == 11);
          }

          {
            T a(std::in_place);
            try {
              a = unexpected<C>({0.0});
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
              CHECK(not a.has_error());
#endif
            }
          }
        }
      }

      SECTION("error to value")
      {
        SECTION("nothrow move")
        {
          using T = expected<void, Error>;
          static_assert(std::is_nothrow_assignable_v<T &, T &&>); // required

          {
            T a(unexpect, Error::file_not_found);
            a = T(std::in_place);
            CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
            CHECK(not a.has_error());
#endif
          }

          {
            T a(unexpect, Error::file_not_found);
            try {
              a = T(std::in_place);
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }
        }
      }

      SECTION("error to error")
      {
        using T = expected<void, helper>;
        static_assert(std::is_nothrow_assignable_v<T &, T &&>); // required

        T a(unexpect, 3);
        a = T(unexpect, 5);
        CHECK(a.error().v == 5 * from_rval);

        a = unexpected<helper>(7);
        CHECK(a.error().v == 7 * from_rval);

        {
          using T = expected<void, G>;
#ifndef _MSC_VER
          static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> &&>);
#endif
          T a(unexpect, 0);
          a = unexpected<int>(11);
          CHECK(a.error().v == 11 * from_rval);
        }

        { // the rvalue conversion-assignment operator propagates a throwing E::operator=
          using T = expected<void, H>;
          static_assert(not std::is_nothrow_assignable_v<T &, unexpected<H> &&>);
          T a(unexpect, 7);
          a = unexpected<H>(11);
          CHECK(a.error().v == 11 * from_rval);

          try {
            a = unexpected<H>({0.0});
            FAIL();
          } catch (std::runtime_error const &e) {
            CHECK(std::strcmp(e.what(), "invalid input") == 0);
            CHECK(a.error().v == 11 * from_rval);
          }
        }
      }

      SECTION("constexpr")
      {
        using T = expected<void, Error>;

        SECTION("from error")
        {
          constexpr auto fn = [](T &&v) constexpr -> T {
            T tmp{unexpect, Error::unknown};
            tmp = std::move(v);
            return tmp;
          };

          constexpr T a = fn(T(unexpect, Error::file_not_found));
          static_assert(a.error() == Error::file_not_found);

// clang+libstdc++: constexpr eval can't track std::expected's _M_unex across error->value transition
#if !(defined(__clang__) && defined(__GLIBCXX__) && defined(PFN_TEST_VALIDATION))
          constexpr T b = fn(T(std::in_place));
          static_assert(b.has_value());
#ifndef PFN_TEST_VALIDATION
          static_assert(not b.has_error());
#endif
#endif

          SUCCEED();
        }

        SECTION("from value")
        {
          {
            constexpr auto fn = [](T &&v) constexpr -> T {
              T tmp{std::in_place};
              tmp = std::move(v);
              return tmp;
            };

            constexpr T a = fn(T(unexpect, Error::file_not_found));
            static_assert(a.error() == Error::file_not_found);

            constexpr T b = fn(T(std::in_place));
            static_assert(b.has_value());
#ifndef PFN_TEST_VALIDATION
            static_assert(not b.has_error());
#endif

            SUCCEED();
          }
        }
      }
    }

    SECTION("from lval const")
    {
      SECTION("value to error")
      {
        SECTION("nothrow move")
        {
          using T = expected<void, M>;
          static_assert(not std::is_nothrow_assignable_v<T &, T const &>);

          {
            T a(std::in_place);
            T const b(unexpect, 5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const);
          }

          {
            T a(std::in_place);
            try {
              T const b(unexpect, {0.0});
              a = b; // copy construction on a side of `New tmp` will throw
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
              CHECK(not a.has_error());
#endif
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, unexpected<M> const &>);
            T a(std::in_place);
            unexpected<M> const b(5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const);
          }

          {
            T a(std::in_place);
            try {
              unexpected<M> const b({0.0});
              a = b;
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
              CHECK(not a.has_error());
#endif
            }
          }
        }

        SECTION("throwing")
        {
          using T = expected<void, E>;
          static_assert(not std::is_nothrow_assignable_v<T &, T const &>);

          {
            T a(std::in_place);
            T const b(unexpect, 5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const);
          }

          {
            T a(std::in_place);
            try {
              T const b(unexpect, {0.0});
              a = b;
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
              CHECK(not a.has_error());
#endif
            }
          }

          {
            static_assert(not std::is_nothrow_assignable_v<T &, unexpected<E> const &>);
            T a(std::in_place);
            unexpected<E> const b(5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const);
          }

          {
            T a(std::in_place);
            try {
              unexpected<E> const b({0.0});
              a = b;
              FAIL();
            } catch (std::runtime_error const &e) {
              CHECK(std::strcmp(e.what(), "invalid input") == 0);
              CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
              CHECK(not a.has_error());
#endif
            }
          }

#ifndef _MSC_VER
          {
            using T = expected<void, G>;
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> const &>);
            T a(std::in_place);
            unexpected<int> const b(11);
            a = b;
            CHECK(a.error().v == 11);
          }
#endif
        }

        SECTION("nothrow copy")
        {
          using T = expected<void, C>;
          static_assert(not extension || std::is_nothrow_assignable_v<T &, T const &>);

          {
            T a(std::in_place);
            T const b(unexpect, 5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const);
          }

          {
            T a(std::in_place);
            try {
              T const b(unexpect, {0.0});
              a = b;
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }

          {
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<C> const &>);
            T a(std::in_place);
            unexpected<C> const b(5);
            a = b;
            CHECK(a.error().v == 5 * from_lval_const);
          }

          {
            using T = expected<void, int>;
            static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> const &>);
            T a(std::in_place);
            unexpected<int> const b(11);
            a = b;
            CHECK(a.error() == 11);
          }

          {
            T a(std::in_place);
            try {
              unexpected<C> b(std::in_place, {0.0});
              a = b;
              SUCCEED();
            } catch (std::runtime_error const &e) {
              FAIL();
            }
          }
        }
      }

      SECTION("error to value")
      {
        using T = expected<void, Error>;
        static_assert(std::is_nothrow_assignable_v<T &, T const &>);

        {
          T a(unexpect, Error::file_not_found);
          T const b(std::in_place);
          a = b;
          CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
          CHECK(not a.has_error());
#endif
        }
      }

      SECTION("error to error")
      {
        using T = expected<void, helper>;
        static_assert(not extension || std::is_nothrow_assignable_v<T &, T const &>);

        T a(unexpect, 3);
        T const b(unexpect, 5);
        a = b;
#ifndef PFN_TEST_VALIDATION
        CHECK((a.has_error() && a.error().v == 5 * from_lval_const));
#else
        CHECK((not a.has_value() && a.error().v == 5 * from_lval_const));
#endif
        unexpected<helper> const c(7);
        a = c;
#ifndef PFN_TEST_VALIDATION
        CHECK((a.has_error() && a.error().v == 7 * from_lval_const));
#else
        CHECK((not a.has_value() && a.error().v == 7 * from_lval_const));
#endif

        {
          using T = expected<void, G>;
#ifndef _MSC_VER
          static_assert(not extension || std::is_nothrow_assignable_v<T &, unexpected<int> const &>);
#endif
          T a(unexpect, 0);
          unexpected<int> const u(7);
          a = u;
          CHECK(a.error().v == 7 * from_rval);
        }

        { // the const-lvalue conversion-assignment operator propagates a throwing E::operator=
          using T = expected<void, H>;
          static_assert(not std::is_nothrow_assignable_v<T &, unexpected<H> const &>);
          T a(unexpect, 7);
          unexpected<H> const b(11);
          a = b;
          CHECK(a.error().v == 11 * from_lval_const);

          try {
            unexpected<H> const c({0.0});
            a = c;
            FAIL();
          } catch (std::runtime_error const &e) {
            CHECK(std::strcmp(e.what(), "invalid input") == 0);
            CHECK(a.error().v == 11 * from_lval_const);
          }
        }
      }
    }

    SECTION("move-only error type")
    {
      // Copy-assignment is deleted, so only rval (move) assignment is available.
      using T = expected<void, helper_move_only>;
      static_assert(not std::is_copy_assignable_v<T>);
      static_assert(std::is_move_assignable_v<T>);

      SECTION("error to error")
      {
        T a(unexpect, 3);
        a = T(unexpect, 7);
        CHECK(a.error().v == 7 * from_rval);
      }

      SECTION("value to error")
      {
        T a(std::in_place);
        a = T(unexpect, 7);
        CHECK(a.error().v == 7 * from_rval);
      }
    }

    SECTION("constexpr")
    {
      using T = expected<void, Error>;
      constexpr T c{unexpect, Error::file_not_found};
      constexpr T d{std::in_place};

      SECTION("from error")
      {
        constexpr auto fn = [](T const &v) constexpr -> T {
          T tmp{unexpect, Error::unknown};
          tmp = v;
          return tmp;
        };

        constexpr T a = fn(c);
#ifndef PFN_TEST_VALIDATION
        static_assert(a.has_error() && a.error() == Error::file_not_found);
#else
        static_assert(not a.has_value() && a.error() == Error::file_not_found);
#endif

// clang+libstdc++: constexpr eval can't track std::expected's _M_unex across error->value transition
#if !(defined(__clang__) && defined(__GLIBCXX__) && defined(PFN_TEST_VALIDATION))
        constexpr T b = fn(d);
        static_assert(b.has_value());
#ifndef PFN_TEST_VALIDATION
        static_assert(not b.has_error());
#endif
#endif

        SUCCEED();
      }

      SECTION("from value")
      {
        {
          constexpr auto fn = [](T const &v) constexpr -> T {
            T tmp{std::in_place};
            tmp = v;
            return tmp;
          };

          constexpr T a = fn(c);
#ifndef PFN_TEST_VALIDATION
          static_assert(a.has_error() && a.error() == Error::file_not_found);
#else
          static_assert(not a.has_value() && a.error() == Error::file_not_found);
#endif

          constexpr T b = fn(d);
          static_assert(b.has_value());
#ifndef PFN_TEST_VALIDATION
          static_assert(not b.has_error());
#endif

          SUCCEED();
        }
      }
    }

    SECTION("trivial")
    {
      // [expected.void.assign] p4/p9: assignment is trivial iff E is trivially copy/move
      // constructible, trivially copy/move assignable and trivially destructible
      SECTION("all trivial")
      {
        using T = expected<void, Error>;
// std::expected's assignment became trivial late: libstdc++ in GCC 16; libc++ (22) not yet
#if !defined(PFN_TEST_VALIDATION) || (defined(__GLIBCXX__) && _GLIBCXX_RELEASE >= 16)
        static_assert(std::is_trivially_copy_assignable_v<T>);
        static_assert(std::is_trivially_move_assignable_v<T>);
        static_assert(std::is_trivially_copyable_v<T>);
#endif
        static_assert(not extension || std::is_nothrow_copy_assignable_v<T>);
        static_assert(std::is_nothrow_move_assignable_v<T>);

        // all four state transitions through the trivial assignment
        static_assert([] {
          T const a(std::in_place);
          T b(std::in_place);
          b = T(unexpect, Error::unknown); // value to error
          T c(unexpect, Error::unknown);
          c = a; // error to value
          T d(std::in_place);
          d = a; // value to value
          T e(unexpect, Error::file_not_found);
          e = T(unexpect, Error::unknown); // error to error
          return b.error() == Error::unknown && c.has_value() && d.has_value() && e.error() == Error::unknown;
        }());

        T const a(std::in_place);
        T b(std::in_place);
        b = T(unexpect, Error::unknown);
        CHECK(b.error() == Error::unknown);
        T c(unexpect, Error::unknown);
        c = a;
        CHECK(c.has_value());
        T d(std::in_place);
        d = a;
        CHECK(d.has_value());
        T e(unexpect, Error::file_not_found);
        e = T(unexpect, Error::unknown);
        CHECK(e.error() == Error::unknown);
      }

      SECTION("non-trivial destructor")
      {
        struct dtor_t {
          int v;
          dtor_t(dtor_t const &) = default;
          dtor_t(dtor_t &&) = default;
          dtor_t &operator=(dtor_t const &) = default;
          dtor_t &operator=(dtor_t &&) = default;
          constexpr ~dtor_t() {}
        };
        static_assert(std::is_trivially_copy_assignable_v<dtor_t> && not std::is_trivially_destructible_v<dtor_t>);
        using T = expected<void, dtor_t>;
        static_assert(std::is_copy_assignable_v<T> && std::is_move_assignable_v<T>);
        static_assert(not std::is_trivially_copy_assignable_v<T>);
        static_assert(not std::is_trivially_move_assignable_v<T>);
        SUCCEED();
      }

      SECTION("non-trivial assignment")
      {
        struct assign_t {
          int v;
          assign_t(assign_t const &) = default;
          assign_t(assign_t &&) = default;
          constexpr assign_t &operator=(assign_t const &o)
          {
            v = o.v;
            return *this;
          }
          constexpr assign_t &operator=(assign_t &&o)
          {
            v = o.v;
            return *this;
          }
        };
        static_assert(std::is_trivially_copy_constructible_v<assign_t> && std::is_trivially_destructible_v<assign_t>
                      && not std::is_trivially_copy_assignable_v<assign_t>);
        using T = expected<void, assign_t>;
        static_assert(std::is_copy_assignable_v<T> && std::is_move_assignable_v<T>);
        static_assert(not std::is_trivially_copy_assignable_v<T>);
        static_assert(not std::is_trivially_move_assignable_v<T>);
        SUCCEED();
      }

      SECTION("non-trivial construction")
      {
        // the value-to-error transition constructs, so a non-trivial copy constructor
        // alone disqualifies the trivial assignment
        struct ctor_t {
          int v;
          constexpr ctor_t(ctor_t const &o) : v(o.v) {}
          constexpr ctor_t(ctor_t &&o) : v(o.v) {}
          ctor_t &operator=(ctor_t const &) = default;
          ctor_t &operator=(ctor_t &&) = default;
        };
        static_assert(std::is_trivially_copy_assignable_v<ctor_t> && std::is_trivially_destructible_v<ctor_t>
                      && not std::is_trivially_copy_constructible_v<ctor_t>);
        using T = expected<void, ctor_t>;
        static_assert(std::is_copy_assignable_v<T> && std::is_move_assignable_v<T>);
        static_assert(not std::is_trivially_copy_assignable_v<T>);
        static_assert(not std::is_trivially_move_assignable_v<T>);
        SUCCEED();
      }

      SECTION("copy and move split")
      {
        struct move_split_t { // trivial copy assignment; user-provided move assignment
          int v;
          move_split_t(move_split_t const &) = default;
          move_split_t(move_split_t &&) = default;
          move_split_t &operator=(move_split_t const &) = default;
          constexpr move_split_t &operator=(move_split_t &&o)
          {
            v = o.v;
            return *this;
          }
        };
// std::expected's assignment became trivial late: libstdc++ in GCC 16; libc++ (22) not yet
#if !defined(PFN_TEST_VALIDATION) || (defined(__GLIBCXX__) && _GLIBCXX_RELEASE >= 16)
        static_assert(std::is_trivially_copy_assignable_v<expected<void, move_split_t>>);
#endif
        static_assert(not std::is_trivially_move_assignable_v<expected<void, move_split_t>>);

        struct copy_split_t { // user-provided copy assignment; trivial move assignment
          int v;
          copy_split_t(copy_split_t const &) = default;
          copy_split_t(copy_split_t &&) = default;
          constexpr copy_split_t &operator=(copy_split_t const &o)
          {
            v = o.v;
            return *this;
          }
          copy_split_t &operator=(copy_split_t &&) = default;
        };
        static_assert(not std::is_trivially_copy_assignable_v<expected<void, copy_split_t>>);
// std::expected's assignment became trivial late: libstdc++ in GCC 16; libc++ (22) not yet
#if !defined(PFN_TEST_VALIDATION) || (defined(__GLIBCXX__) && _GLIBCXX_RELEASE >= 16)
        static_assert(std::is_trivially_move_assignable_v<expected<void, copy_split_t>>);
#endif
        SUCCEED();
      }

      SECTION("deleted assignment")
      {
        struct no_assign_t {
          int v;
          no_assign_t(no_assign_t const &) = default;
          no_assign_t &operator=(no_assign_t const &) = delete;
        };
        using T = expected<void, no_assign_t>;
        static_assert(not std::is_copy_assignable_v<T>);
        static_assert(not std::is_move_assignable_v<T>);
        SUCCEED();
      }
    }
  }

  SECTION("emplace")
  {
    using T = expected<void, Error>;
    SECTION("value to value")
    {
      T a(std::in_place);
      a.emplace();
      CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
      CHECK(not a.has_error());
#endif
    }

    SECTION("error to value")
    {
      T a(unexpect, Error::file_not_found);
      a.emplace();
      CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
      CHECK(not a.has_error());
#endif
    }

    SECTION("move-only error type")
    {
      // emplace() destroys the error and sets the value state, so the error type
      // need be neither copyable nor movable.
      expected<void, helper_move_only> a(unexpect, 7);
      a.emplace();
      CHECK(a.has_value());
    }

    SECTION("immovable error type")
    {
      expected<void, helper_immovable> a(unexpect, 6, 7);
      a.emplace();
      CHECK(a.has_value());
    }

    SECTION("constexpr")
    {
      using T = expected<void, Error>;

      SECTION("from error")
      {
// clang+libstdc++: constexpr eval can't track std::expected's _M_unex across error->value transition
#if !(defined(__clang__) && defined(__GLIBCXX__) && defined(PFN_TEST_VALIDATION))
        constexpr auto fn = []() constexpr -> T {
          T tmp{unexpect, Error::unknown};
          tmp.emplace();
          return tmp;
        };

        constexpr T a = fn();
        static_assert(a.has_value());
#ifndef PFN_TEST_VALIDATION
        static_assert(not a.has_error());
#endif
#endif

        SUCCEED();
      }

      SECTION("from value")
      {
        {
          constexpr auto fn = []() constexpr -> T {
            T tmp{std::in_place};
            tmp.emplace();
            return tmp;
          };

          constexpr T a = fn();
          static_assert(a.has_value());
#ifndef PFN_TEST_VALIDATION
          static_assert(not a.has_error());
#endif

          SUCCEED();
        }
      }

      SECTION("throwing constructor")
      {
        constexpr auto fn = [](auto &&...args) constexpr -> bool {
          return requires { std::declval<T>().emplace(std::forward<decltype(args)>(args)...); };
        };

        static_assert(not fn(1, 2));

        SUCCEED();
      }
    }
  }

  SECTION("swap")
  {
    SECTION("non-swappable")
    {
      struct A : non_swappable<A> {};
      static_assert(not std::is_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(std::is_nothrow_move_constructible_v<A>);

      static_assert(not extension || not is_swappable<expected<void, A>>);

      SUCCEED();
    }

    SECTION("non-move-constructible")
    {
      struct A : swappable<A> {
        A(A &&) = delete;
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(not std::is_nothrow_swappable_v<A>);
      static_assert(not std::is_move_constructible_v<A>);

      static_assert(not is_swappable<expected<void, A>>);

      SUCCEED();
    }

    SECTION("non-nothrow-move-constructible")
    {
      struct A : swappable<A> {
        A(A &&) noexcept(false) {}
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(not std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(not std::is_nothrow_move_constructible_v<A>);

      static_assert(is_swappable<expected<void, A>>);
      static_assert(not is_nothrow_swappable<expected<void, A>>);

      SUCCEED();
    }

    SECTION("nothrow-swappable non-nothrow-move-constructible")
    {
      struct A : nothrow_swappable<A> {
        A(A &&) noexcept(false) {}
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(not std::is_nothrow_move_constructible_v<A>);

      static_assert(is_swappable<expected<void, A>>);
      static_assert(not is_nothrow_swappable<expected<void, A>>);

      SUCCEED();
    }

    SECTION("swappable, non-nothrow-move-constructible")
    {
      struct A : swappable<A> {
        A(A &&) noexcept(false) {}
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(not std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(not std::is_nothrow_move_constructible_v<A>);

      static_assert(is_swappable<expected<void, A>>);
      static_assert(not is_nothrow_swappable<expected<void, A>>);

      SUCCEED();
    }

    SECTION("nothrow-swappable, nothrow-move-constructible")
    {
      struct A : nothrow_swappable<A> {
        A(A &&) noexcept(true) = default;
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(std::is_nothrow_move_constructible_v<A>);

      static_assert(is_swappable<expected<void, A>>);
      static_assert(is_nothrow_swappable<expected<void, A>>);

      SUCCEED();
    }

    SECTION("swappable, nothrow-move-constructible")
    {
      struct A : swappable<A> {
        A(A &&) noexcept(true) = default;
      };
      static_assert(std::is_swappable_v<A>);
      static_assert(not std::is_nothrow_swappable_v<A>);
      static_assert(std::is_move_constructible_v<A>);
      static_assert(std::is_nothrow_move_constructible_v<A>);

      static_assert(is_swappable<expected<void, A>>);
      static_assert(not is_nothrow_swappable<expected<void, A>>);

      SUCCEED();
    }

    SECTION("swap same")
    {
      SECTION("value")
      {
        using T = expected<void, Error>;
        T a;
        T b;
        swap(a, b);
        CHECK(a.has_value());
        CHECK(b.has_value());
#ifndef PFN_TEST_VALIDATION
        CHECK(not a.has_error());
        CHECK(not b.has_error());
#endif
      }

      SECTION("error")
      {
        using T = expected<void, helper>;
        T a(unexpect, 17);
        T b(unexpect, 23);
        swap(a, b);
        CHECK(a.error().v == 23 * swapped);
        CHECK(b.error().v == 17 * swapped);
      }
    }

    SECTION("swap error/value")
    {
      using T = expected<void, helper_t<prop::throw_value>>;
      T a(unexpect, 19);
      T b;
      swap(a, b);
      CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
      CHECK((b.has_error() && b.error().v == 19 * from_rval));
#else
      CHECK((not b.has_value() && b.error().v == 19 * from_rval));
#endif
    }

    SECTION("swap value/error")
    {
      SECTION("nothrow")
      {
        using T = expected<void, helper_t<prop::throw_value>>;
        T a;
        T b(unexpect, 29);
        swap(a, b);
#ifndef PFN_TEST_VALIDATION
        CHECK((a.has_error() && a.error().v == 29 * from_rval));
#else
        CHECK((not a.has_value() && a.error().v == 29 * from_rval));
#endif
        CHECK(b.has_value());
      }

      static_assert(not std::is_nothrow_move_constructible_v<helper_t<prop::throw_move | prop::runtime_move>>);
      static_assert(std::is_nothrow_move_constructible_v<helper_t<prop::runtime_move>>);

      SECTION("throw error")
      {
        using T = expected<void, helper_t<prop::throw_move | prop::runtime_move>>;
        SECTION("happy path")
        {
          T a;
          T b(unexpect, 11);
          swap(a, b);
#ifndef PFN_TEST_VALIDATION
          CHECK((a.has_error() && a.error().v == 11 * from_rval));
#else
          CHECK((not a.has_value() && a.error().v == 11 * from_rval));
#endif
          CHECK(b.has_value());
        }

        SECTION("exception")
        {
          T a(std::in_place);
          T b(unexpect, {0.0});
          try {
            swap(a, b);
            FAIL();
          } catch (std::runtime_error const &) {
            CHECK(a.has_value());
#ifndef PFN_TEST_VALIDATION
            CHECK((b.has_error() && b.error().v == 0));
#else
            CHECK((not b.has_value() && b.error().v == 0));
#endif
          }
        }
      }
    }

    SECTION("constexpr")
    {
      using T = expected<void, Error>;

      SECTION("to error")
      {
        constexpr auto fn = [](T &&v) constexpr -> T {
          T tmp{unexpect, Error::unknown};
          swap(tmp, v);
          return v;
        };

        constexpr T a = fn(T(unexpect, Error::file_not_found));
#ifndef PFN_TEST_VALIDATION
        static_assert(a.has_error() && a.error() == Error::unknown);
#else
        static_assert(not a.has_value() && a.error() == Error::unknown);
#endif

        constexpr T b = fn(T());
#ifndef PFN_TEST_VALIDATION
        static_assert(b.has_error() && b.error() == Error::unknown);
#else
        static_assert(not b.has_value() && b.error() == Error::unknown);
#endif

        SUCCEED();
      }

      SECTION("to value")
      {
        constexpr auto fn = [](T &&v) constexpr -> T {
          T tmp{std::in_place};
          swap(tmp, v);
          return v;
        };

// clang+libstdc++: constexpr eval can't track std::expected's _M_unex across error->value transition
#if !(defined(__clang__) && defined(__GLIBCXX__) && defined(PFN_TEST_VALIDATION))
        constexpr T a = fn(T(unexpect, Error::file_not_found));
        static_assert(a.has_value());
#ifndef PFN_TEST_VALIDATION
        static_assert(not a.has_error());
#endif
#endif

        constexpr T b = fn(T());
        static_assert(b.has_value());
#ifndef PFN_TEST_VALIDATION
        static_assert(not b.has_error());
#endif

        SUCCEED();
      }
    }
  }

  SECTION("accessors")
  {
    SECTION("value")
    {
      using T = expected<void, Error>;

      T a;
      static_assert(std::is_same_v<decltype(a.value()), void>);

      {
        T a;
        a.value();
        std::as_const(a).value();
        std::move(std::as_const(a)).value();
        std::move(a).value();

        static_assert(std::is_same_v<decltype(a.value()), void>);
        static_assert(std::is_same_v<decltype(std::as_const(a).value()), void>);
        static_assert(std::is_same_v<decltype(std::move(a).value()), void>);
        static_assert(std::is_same_v<decltype(std::move(std::as_const(a)).value()), void>);
      }

      SECTION("operators")
      {
        static_assert(std::is_same_v<decltype(*a), void>);
        static_assert(std::is_same_v<decltype(*std::as_const(a)), void>);
        static_assert(std::is_same_v<decltype(*std::move(a)), void>);
        static_assert(std::is_same_v<decltype(*std::move(std::as_const(a))), void>);
        static_assert(noexcept(*a));
        static_assert(noexcept(*std::as_const(a)));
        static_assert(noexcept(*std::move(a)));
        static_assert(noexcept(*std::move(std::as_const(a))));
        *a;
        *std::as_const(a);
        *std::move(a);
        *std::move(std::as_const(a));
        SUCCEED();
      }

      SECTION("throwing")
      {
        T a{unexpect, Error::file_not_found};
        CHECK(!a);

        try {
          a.value();
          FAIL();
        } catch (bad_expected_access<Error> const &e) {
          CHECK(e.error() == Error::file_not_found);
        }

        try {
          std::as_const(a).value();
          FAIL();
        } catch (bad_expected_access<Error> const &e) {
          CHECK(e.error() == Error::file_not_found);
        }

        try {
          std::move(std::as_const(a)).value();
          FAIL();
        } catch (bad_expected_access<Error> const &e) {
          CHECK(e.error() == Error::file_not_found);
        }

        try {
          std::move(a).value();
          FAIL();
        } catch (bad_expected_access<Error> const &e) {
          CHECK(e.error() == Error::file_not_found);
        }
      }
    }

    SECTION("error")
    {
      using T = expected<void, helper>;
      static_assert(std::is_same_v<decltype(std::declval<T &>().error()), helper &>);
      static_assert(std::is_same_v<decltype(std::declval<T const &>().error()), helper const &>);
      static_assert(std::is_same_v<decltype(std::declval<T &&>().error()), helper &&>);
      static_assert(std::is_same_v<decltype(std::declval<T const &&>().error()), helper const &&>);
      static_assert(noexcept(std::declval<T &>().error()));
      static_assert(noexcept(std::declval<T const &>().error()));
      static_assert(noexcept(std::declval<T &&>().error()));
      static_assert(noexcept(std::declval<T const &&>().error()));

      T a{unexpect, 17};
#ifndef PFN_TEST_VALIDATION
      CHECK((a.has_error() && a.error().v == 17));
#endif
      CHECK((not a.has_value() && a.error().v == 17));
      CHECK(std::as_const(a).error().v == 17);
      CHECK(std::move(std::as_const(a)).error().v == 17);
      CHECK(std::move(a).error().v == 17);

      {
        helper b{1};
        CHECK((b = a.error()).v == 17 * from_lval);
        CHECK((b = std::as_const(a).error()).v == 17 * from_lval_const);
        CHECK((b = std::move(std::as_const(a)).error()).v == 17 * from_rval_const);
        CHECK((b = std::move(a).error()).v == 17 * from_rval);
      }
    }

    SECTION("error_or")
    {
      using T = expected<void, helper>;
      SECTION("noexcept")
      {
        static_assert(not noexcept(std::declval<T>().error_or(std::declval<int>())));
        static_assert(not extension || noexcept(std::declval<T>().error_or(std::declval<helper_list_t>())));
        static_assert(not noexcept(std::declval<T &>().error_or(std::declval<int>())));
        static_assert(not extension || noexcept(std::declval<T &>().error_or(std::declval<helper_list_t>())));
      }

      SECTION("error")
      {
        T a(unexpect, 7);
        CHECK(a.error_or(0) == helper(7 * from_lval_const));
        CHECK(std::as_const(a).error_or(0) == helper(7 * from_lval_const));
        CHECK(std::move(std::as_const(a)).error_or(0) == helper(7 * from_lval_const));
        CHECK(std::move(a).error_or(0) == helper(7 * from_rval));
      }

      SECTION("value")
      {
        {
          T a{};
          CHECK(a.error_or(17) == helper(17));
          CHECK(std::move(a).error_or(5) == helper(5));
        }

        {
          T const a{};
          helper b(11);
          CHECK(a.error_or(b) == helper(11 * from_lval));
          CHECK(a.error_or(std::as_const(b)) == helper(11 * from_lval_const));
          CHECK(a.error_or(std::move(std::as_const(b))) == helper(11 * from_rval_const));
          CHECK(a.error_or(std::move(b)) == helper(11 * from_rval));
        }
      }

      SECTION("noexcept extension")
      {
        {
          using T = expected<void, helper_t<prop::throw_copy | prop::throw_value>>;
          static_assert(not std::is_nothrow_copy_constructible_v<T::error_type>);
          static_assert(std::is_nothrow_move_constructible_v<T::error_type>);
          static_assert(not std::is_nothrow_convertible_v<int, T::error_type>);
          static_assert(std::is_nothrow_convertible_v<helper_list_t, T::error_type>);

          static_assert(not noexcept(std::declval<T>().error_or(std::declval<int>())));
          static_assert(not extension || noexcept(std::declval<T>().error_or(std::declval<helper_list_t>())));
          static_assert(not noexcept(std::declval<T &>().error_or(std::declval<int>())));
          static_assert(not noexcept(std::declval<T &>().error_or(std::declval<helper_list_t>())));
        }

        {
          using T = expected<void, helper_t<prop::throw_move | prop::throw_value>>;
          static_assert(std::is_nothrow_copy_constructible_v<T::error_type>);
          static_assert(not std::is_nothrow_move_constructible_v<T::error_type>);
          static_assert(not std::is_nothrow_convertible_v<int, T::error_type>);
          static_assert(std::is_nothrow_convertible_v<helper_list_t, T::error_type>);

          static_assert(not noexcept(std::declval<T>().error_or(std::declval<int>())));
          static_assert(not noexcept(std::declval<T>().error_or(std::declval<helper_list_t>())));
          static_assert(not noexcept(std::declval<T &>().error_or(std::declval<int>())));
          static_assert(not extension || noexcept(std::declval<T &>().error_or(std::declval<helper_list_t>())));
        }

        SUCCEED();
      }

      SECTION("constexpr")
      {
        using T = expected<void, helper>;
        constexpr helper c{helper_list_t(), 7};

        SECTION("lval const")
        {
          {
            constexpr T a(unexpect, {3.0}, 5);
            static_assert(a.error_or(c).v == 3 * 5 * from_lval_const);
          }

          {
            constexpr T a(std::in_place);
            static_assert(a.error_or(c).v == 7 * from_lval_const);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{unexpect, {3.0}, 5}.error_or(c).v == 3 * 5 * from_rval);
          static_assert(T{std::in_place}.error_or(c).v == 7 * from_lval_const);
          static_assert(T{std::in_place}.error_or(helper(helper_list_t{7.0}, 3)).v == 7 * 3 * from_rval);

          SUCCEED();
        }
      }
    }

    SECTION("predicates")
    {
      using T = expected<void, helper>;
      static_assert(std::is_same_v<decltype(std::declval<T const &>().operator bool()), bool>);
      static_assert(std::is_same_v<decltype(std::declval<T const &>().has_value()), bool>);
      static_assert(noexcept(std::declval<T const &>().operator bool()));
      static_assert(noexcept(std::declval<T const &>().has_value()));
#ifndef PFN_TEST_VALIDATION
      static_assert(std::is_same_v<decltype(std::declval<T const &>().has_error()), bool>);
      static_assert(noexcept(std::declval<T const &>().has_error()));
#endif

      SUCCEED();
    }
  }

  SECTION("monadic functions")
  {
    SECTION("and_then")
    {
#if !defined(PFN_TEST_NESTED) || defined(PFN_TEST_VALIDATION)
      SECTION("result references") { check_monadic_result_references<expected<void, int>, false, extension>(); }
      SECTION("immovable prvalue") { check_monadic_prvalue<expected<void, int>, false, extension>(); }
#endif
      SECTION("constructibility constraints")
      {
        using O = expected<void, monadic_move_only>;
        using F = decltype([]() -> expected<int, monadic_move_only> { return {}; });
        static_assert(not has_and_then<O &, F>);
        static_assert(not has_and_then<O const &, F>);
        static_assert(not has_and_then<O const &&, F>);
        static_assert(has_and_then<O &&, F>);
        static_assert(not has_and_then<O &, int>);
        SUCCEED();
      }

      SECTION("copy fallback")
      {
        using O = expected<void, monadic_copy_only>;
        static_assert(std::is_constructible_v<monadic_copy_only, monadic_copy_only const &>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only &&>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only const &&>);
        constexpr auto check = [] {
          O a;
          O e(unexpect, 9);
          constexpr auto fn
              = []() noexcept -> expected<int, monadic_copy_only> { return expected<int, monadic_copy_only>{7}; };
          auto value = std::move(a).and_then(fn);
          auto error = std::move(e).and_then(fn);
          return value.has_value() && *value == 7 && not error.has_value() && error.error().value == 9;
        };
        static_assert(check());
        CHECK(check());
      }

      SECTION("value")
      {
        using T = expected<void, Error>;
        constexpr auto fn = []() constexpr -> expected<int, Error> { return {2}; };

        T a;

        // extension: conditional noexcept, keyed on the callable and on copying the error
        constexpr auto nx = []() noexcept -> expected<int, Error> { return {2}; };
        static_assert(not extension || noexcept(a.and_then(nx)));
        static_assert(not extension || not noexcept(a.and_then(fn)));

        CHECK(a.and_then(fn).value() == 2);
      }

      SECTION("error")
      {
        using T = expected<void, helper>;
        constexpr auto fn = []() constexpr -> expected<int, helper> { return {0}; };

        T a(unexpect, 11);
        CHECK(a.and_then(fn).error().v == 11 * from_lval);
        CHECK(std::as_const(a).and_then(fn).error().v == 11 * from_lval_const);
        CHECK(std::move(std::as_const(a)).and_then(fn).error().v == 11 * from_rval_const);
        CHECK(std::move(a).and_then(fn).error().v == 11 * from_rval);
      }

      SECTION("constexpr")
      {
        using T = expected<void, Error>;
        constexpr auto fn = []() constexpr -> expected<int, Error> { return {3}; };

        SECTION("lval const")
        {
          {
            constexpr T a(std::in_place);
            static_assert(a.and_then(fn).value() == 3);
          }

          {
            constexpr T a(unexpect, Error::file_not_found);
            static_assert(a.and_then(fn).error() == Error::file_not_found);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{std::in_place}.and_then(fn) == 3);
          static_assert(T{unexpect, Error::file_not_found}.and_then(fn).error() == Error::file_not_found);

          SUCCEED();
        }

        SECTION("lval")
        {
          static_assert([&fn] {
            T a{std::in_place};
            T b{unexpect, Error::file_not_found};
            return a.and_then(fn).value() == 3 //
                   && b.and_then(fn).error() == Error::file_not_found;
          }());

          SUCCEED();
        }

        SECTION("rval const")
        {
          static_assert([&fn] {
            T a{std::in_place};
            T b{unexpect, Error::file_not_found};
            return std::move(std::as_const(a)).and_then(fn).value() == 3 //
                   && std::move(std::as_const(b)).and_then(fn).error() == Error::file_not_found;
          }());

          SUCCEED();
        }
      }
    }

    SECTION("or_else")
    {
#if !defined(PFN_TEST_NESTED) || defined(PFN_TEST_VALIDATION)
      SECTION("result references") { check_monadic_result_references<expected<void, int>, true, extension>(); }
      SECTION("immovable prvalue") { check_monadic_prvalue<expected<void, int>, true, extension>(); }
#endif
      SECTION("immovable error")
      {
        using O = expected<void, helper_immovable>;
        static_assert(not std::is_copy_constructible_v<helper_immovable>);
        static_assert(not std::is_move_constructible_v<helper_immovable>);
        constexpr auto check = []<class S> {
          O a;
          O e(unexpect, helper_list_t{}, 5);
          constexpr auto fn = [](helper_immovable const &) noexcept -> expected<void, int> {
            return expected<void, int>{unexpect, 7};
          };
          static_assert(not extension || noexcept(std::declval<S>().or_else(fn)));
          auto value = static_cast<S>(a).or_else(fn);
          auto error = static_cast<S>(e).or_else(fn);
          return value.has_value() && not error.has_value() && error.error() == 7 && e.error().v == 5;
        };
        static_assert(check.template operator()<O &>());
        static_assert(check.template operator()<O const &>());
        static_assert(check.template operator()<O &&>());
        static_assert(check.template operator()<O const &&>());
        CHECK(check.template operator()<O &>());
        CHECK(check.template operator()<O const &>());
        CHECK(check.template operator()<O &&>());
        CHECK(check.template operator()<O const &&>());
      }

      SECTION("error")
      {
        using T = expected<void, helper>;
        constexpr auto fn = [](auto &&a) constexpr -> expected<void, int> {
          return expected<void, int>{unexpect, helper(std::forward<decltype(a)>(a)).v * 3};
        };

        T a(unexpect, 5);

        // extension: conditional noexcept, keyed on the callable (T is void: no value copy)
        constexpr auto nx = [](auto &&) noexcept -> expected<void, int> { return {}; };
        static_assert(not extension || noexcept(a.or_else(nx)));
        static_assert(not extension || not noexcept(a.or_else(fn)));

        CHECK(a.or_else(fn).error() == 5 * 3 * from_lval);
        CHECK(std::as_const(a).or_else(fn).error() == 5 * 3 * from_lval_const);
        CHECK(std::move(std::as_const(a)).or_else(fn).error() == 5 * 3 * from_rval_const);
        CHECK(std::move(a).or_else(fn).error() == 5 * 3 * from_rval);
      }

      SECTION("value")
      {
        using T = expected<void, Error>;
        constexpr auto fn = [](auto &&) constexpr -> expected<void, int> { return expected<void, int>{unexpect, 13}; };

        T a;
        CHECK(a.or_else(fn).has_value());
      }

      SECTION("constexpr")
      {
        using T = expected<void, helper>;
        constexpr helper c{helper_list_t(), 7};
        constexpr auto fn = [](auto &&a) constexpr -> expected<void, int> {
          return expected<void, int>{unexpect, helper(std::forward<decltype(a)>(a)).v * 3};
        };

        SECTION("lval const")
        {
          {
            constexpr T a(std::in_place);
            static_assert(a.or_else(fn).has_value());
          }

          {
            constexpr T a(unexpect, {3.0}, 5);
            static_assert(a.or_else(fn).error() == 3 * 3 * 5 * from_lval_const);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{unexpect, {3.0}, 5}.or_else(fn).error() == 3 * 3 * 5 * from_rval);
          static_assert(T{std::in_place}.or_else(fn).has_value());

          SUCCEED();
        }

        SECTION("lval")
        {
          static_assert([&fn] {
            T a{std::in_place};
            T b{unexpect, {3.0}, 5};
            return a.or_else(fn).has_value() //
                   && b.or_else(fn).error() == 3 * 3 * 5 * from_lval;
          }());

          SUCCEED();
        }

        SECTION("rval const")
        {
          static_assert([&fn] {
            T a{std::in_place};
            T b{unexpect, {3.0}, 5};
            return std::move(std::as_const(a)).or_else(fn).has_value() //
                   && std::move(std::as_const(b)).or_else(fn).error() == 3 * 3 * 5 * from_rval_const;
          }());

          SUCCEED();
        }
      }

      SECTION("move-only type")
      {
        using T = std::unique_ptr<int>;
        expected<void, T> e(unexpect, std::make_unique<int>(42));
        auto res = std::move(e).or_else([](T p) -> expected<void, int> { return unexpected(*p + 1); });
        CHECK(res.error() == 43);
      }
    }

    SECTION("transform")
    {
      SECTION("constructibility constraints")
      {
        using O = expected<void, monadic_move_only>;
        using F = decltype([]() -> int { return {}; });
        static_assert(not has_transform<O &, F>);
        static_assert(not has_transform<O const &, F>);
        static_assert(not has_transform<O const &&, F>);
        static_assert(has_transform<O &&, F>);
        static_assert(not has_transform<O &, int>);
        SUCCEED();
      }

      SECTION("copy fallback")
      {
        using O = expected<void, monadic_copy_only>;
        static_assert(std::is_constructible_v<monadic_copy_only, monadic_copy_only const &>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only &&>);
        static_assert(not std::is_constructible_v<monadic_copy_only, monadic_copy_only const &&>);
        constexpr auto check = [] {
          O a;
          O e(unexpect, 9);
          constexpr auto fn = []() noexcept -> int { return int{7}; };
          auto value = std::move(a).transform(fn);
          auto error = std::move(e).transform(fn);
          return value.has_value() && *value == 7 && not error.has_value() && error.error().value == 9;
        };
        static_assert(check());
        CHECK(check());
      }

      SECTION("value")
      {
        using T = expected<void, Error>;
        constexpr auto fn = []() constexpr -> int { return 2; };

        T a;

        // extension: conditional noexcept, keyed on the callable and the error copy -- the
        // result is direct-initialized from the invoke expression (guaranteed elision), so
        // even an immovable result type keeps it
        constexpr auto nx = []() noexcept { return 1; };
        static_assert(not extension || noexcept(a.transform(nx)));
        static_assert(not extension || not noexcept(a.transform(fn)));
        constexpr auto nxi = []() noexcept { return helper_immovable(3, 4); };
        static_assert(not extension || noexcept(a.transform(nxi)));

        CHECK(a.transform(fn).value() == 2);
        CHECK(a.transform([]() {}).has_value());
      }

      SECTION("direct initialization")
      {
        // no witness factor, and an immovable type works
        using T = expected<void, Error>;
        T a;
        static_assert(not std::is_move_constructible_v<helper_immovable>);
        auto r = a.transform([] { return helper_immovable(6, 7); });
        static_assert(std::is_same_v<decltype(r), expected<helper_immovable, Error>>);
        CHECK(r.value().v == 6 * 7);
      }

      SECTION("error")
      {
        using T = expected<void, helper>;
        constexpr auto fn = []() constexpr -> int { return 0; };

        T a(unexpect, 11);
        CHECK(a.transform(fn).error().v == 11 * from_lval);
        CHECK(std::as_const(a).transform(fn).error().v == 11 * from_lval_const);
        CHECK(std::move(std::as_const(a)).transform(fn).error().v == 11 * from_rval_const);
        CHECK(std::move(a).transform(fn).error().v == 11 * from_rval);
        CHECK(a.transform([]() {}).error().v == 11 * from_lval);
      }

      SECTION("constexpr")
      {
        using T = expected<void, Error>;
        constexpr auto fn = []() constexpr -> int { return 3; };

        SECTION("lval const")
        {
          {
            constexpr T a(std::in_place);
            static_assert(a.transform(fn).value() == 3);
          }

          {
            constexpr T a(unexpect, Error::file_not_found);
            static_assert(a.transform(fn).error() == Error::file_not_found);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{std::in_place}.transform(fn) == 3);
          static_assert(T{unexpect, Error::file_not_found}.transform(fn).error() == Error::file_not_found);

          SUCCEED();
        }

        SECTION("lval")
        {
          static_assert([&fn] {
            T a{std::in_place};
            T b{unexpect, Error::file_not_found};
            return a.transform(fn).value() == 3 //
                   && b.transform(fn).error() == Error::file_not_found;
          }());

          SUCCEED();
        }

        SECTION("rval const")
        {
          static_assert([&fn] {
            T a{std::in_place};
            T b{unexpect, Error::file_not_found};
            return std::move(std::as_const(a)).transform(fn).value() == 3 //
                   && std::move(std::as_const(b)).transform(fn).error() == Error::file_not_found;
          }());

          SUCCEED();
        }
      }
    }

    SECTION("transform_error")
    {
      SECTION("immovable error")
      {
        using O = expected<void, helper_immovable>;
        static_assert(not std::is_copy_constructible_v<helper_immovable>);
        static_assert(not std::is_move_constructible_v<helper_immovable>);
        constexpr auto check = []<class S> {
          O a;
          O e(unexpect, helper_list_t{}, 5);
          constexpr auto fn = [](helper_immovable const &) noexcept -> int { return 7; };
          static_assert(not extension || noexcept(std::declval<S>().transform_error(fn)));
          auto value = static_cast<S>(a).transform_error(fn);
          auto error = static_cast<S>(e).transform_error(fn);
          return value.has_value() && not error.has_value() && error.error() == 7 && e.error().v == 5;
        };
        static_assert(check.template operator()<O &>());
        static_assert(check.template operator()<O const &>());
        static_assert(check.template operator()<O &&>());
        static_assert(check.template operator()<O const &&>());
        CHECK(check.template operator()<O &>());
        CHECK(check.template operator()<O const &>());
        CHECK(check.template operator()<O &&>());
        CHECK(check.template operator()<O const &&>());
      }

      SECTION("error")
      {
        using T = expected<void, helper>;
        constexpr auto fn = [](auto &&a) constexpr -> int { return helper(std::forward<decltype(a)>(a)).v * 3; };

        T a(unexpect, 5);

        // extension: conditional noexcept, keyed on the callable alone (T is void: no value
        // copy) -- the new error is direct-initialized from the invoke expression (guaranteed
        // elision), so even an immovable error type keeps it
        constexpr auto nx = [](auto &&) noexcept { return 1; };
        static_assert(not extension || noexcept(a.transform_error(nx)));
        static_assert(not extension || not noexcept(a.transform_error(fn)));
        constexpr auto nxi = [](auto &&) noexcept { return helper_immovable(3, 4); };
        static_assert(not extension || noexcept(a.transform_error(nxi)));

        CHECK(a.transform_error(fn).error() == 5 * 3 * from_lval);
        CHECK(std::as_const(a).transform_error(fn).error() == 5 * 3 * from_lval_const);
        CHECK(std::move(std::as_const(a)).transform_error(fn).error() == 5 * 3 * from_rval_const);
        CHECK(std::move(a).transform_error(fn).error() == 5 * 3 * from_rval);
      }

      SECTION("value")
      {
        using T = expected<void, Error>;
        constexpr auto fn = [](auto &&) constexpr -> int { return 0; };

        T a{};
        CHECK(a.transform_error(fn).has_value());
      }

      SECTION("direct initialization")
      {
        // covers the void specialization's from-invoke union constructor: the new error is
        // direct-non-list-initialized, so no witness factor and an immovable type works
        using T = expected<void, int>;
        T a(unexpect, 5);
        static_assert(not std::is_move_constructible_v<helper_immovable>);
        auto r = a.transform_error([](int e) { return helper_immovable(e, 3); });
        static_assert(std::is_same_v<decltype(r), expected<void, helper_immovable>>);
        CHECK(r.error().v == 5 * 3);
      }

      SECTION("constexpr")
      {
        using T = expected<void, helper>;
        constexpr helper c{helper_list_t(), 7};
        constexpr auto fn = [](auto &&a) constexpr -> int { return helper(std::forward<decltype(a)>(a)).v * 3; };

        SECTION("lval const")
        {
          {
            constexpr T a(std::in_place);
            static_assert(a.transform_error(fn).has_value());
          }

          {
            constexpr T a(unexpect, {3.0}, 5);
            static_assert(a.transform_error(fn).error() == 3 * 3 * 5 * from_lval_const);
          }

          SUCCEED();
        }

        SECTION("rval")
        {
          static_assert(T{unexpect, {3.0}, 5}.transform_error(fn).error() == 3 * 3 * 5 * from_rval);
          static_assert(T{std::in_place}.transform_error(fn).has_value());

          SUCCEED();
        }

        SECTION("lval")
        {
          static_assert([&fn] {
            T a{std::in_place};
            T b{unexpect, {3.0}, 5};
            return a.transform_error(fn).has_value() //
                   && b.transform_error(fn).error() == 3 * 3 * 5 * from_lval;
          }());

          SUCCEED();
        }

        SECTION("rval const")
        {
          static_assert([&fn] {
            T a{std::in_place};
            T b{unexpect, {3.0}, 5};
            return std::move(std::as_const(a)).transform_error(fn).has_value() //
                   && std::move(std::as_const(b)).transform_error(fn).error() == 3 * 3 * 5 * from_rval_const;
          }());

          SUCCEED();
        }
      }

      SECTION("move-only type")
      {
        using T = std::unique_ptr<int>;
        expected<void, T> e(unexpect, std::make_unique<int>(42));
        auto res = std::move(e).transform_error([](T p) { return *p + 1; });
        CHECK(res.error() == 43);
      }
    }
  }

  SECTION("equality operators")
  {
    SECTION("operand expected")
    {
      using T = expected<void, int>;
      using U = expected<void, bool>;

      SECTION("value and error")
      {
        T const t1{std::in_place};
        U const u1{unexpect, false};
        CHECK(not(t1 == u1));
        CHECK((t1 != u1));

        constexpr T t2{unexpect, 12};
        constexpr U u2{std::in_place};
        static_assert(not(t2 == u2));
        static_assert(t2 != u2);
      }

      SECTION("value")
      {
        T const t1{std::in_place};
        U const u1{std::in_place};
        CHECK((t1 == u1));
      }

      SECTION("error")
      {
        SECTION("same type")
        {
          using V = expected<void, helper>;
          using W = expected<void, helper>;

          V const v1{unexpect, {12.0}};
          W const w1{unexpect, {3.0}};
          CHECK(not(v1 == w1));
          CHECK((v1 != w1));

          constexpr V v2{unexpect, {3.0}, 4};
          constexpr W w2{unexpect, {3.0}, 2, 2};
          static_assert(v2 == w2);
          static_assert(not(v2 != w2));
          CHECK((v1 == v2));
        }

        SECTION("different types")
        {
          using V = expected<void, int>;
          using W = expected<void, double>;
          static_assert(V{unexpect, 12} == W{unexpect, 12.0});
          static_assert(V{unexpect, 15} != W{unexpect, 12.0});

          SUCCEED();
        }
      }
    }

    SECTION("operand unexpected")
    {
      SECTION("same type")
      {
        using T = expected<void, helper>;
        using U = unexpected<helper>;
        T const t1{unexpect, {12.0}};
        U const u1{std::in_place, {3.0}};
        U const v1{std::in_place, {3.0, 4.0}};
        CHECK(not(t1 == u1));
        CHECK((t1 == v1));
        CHECK((t1 != u1));

        constexpr T t2{unexpect, {3.0}, 4};
        constexpr U u2{std::in_place, helper_list_t(), 3, 2, 2};
        static_assert(t2 == u2);
        static_assert(not(t2 != u2));
        CHECK((t1 == t2));
      }

      SECTION("different types")
      {
        using T = expected<void, int>;
        using U = unexpected<Error>;
        constexpr T t1{unexpect, 1};
        static_assert(t1 == U{Error::unknown});
        static_assert(t1 != U{Error::file_not_found});

        SUCCEED();
      }

      SECTION("value state")
      {
        using T = expected<void, helper>;
        using U = unexpected<helper>;
        T const t1{std::in_place};
        U const u1{std::in_place, {12.0}};
        CHECK(not(t1 == u1));
        CHECK((t1 != u1));

        constexpr T t2{std::in_place};
        constexpr U u2{std::in_place, helper_list_t(), 3, 2, 2};
        static_assert(not(t2 == u2));
        static_assert(t2 != u2);
      }
    }
  }
}

} // namespace expected_suite
