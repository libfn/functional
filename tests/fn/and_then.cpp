// Copyright (c) 2024 Bronek Kozicki, Alex Kremer
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include "util/static_check.hpp"

#include <fn/and_then.hpp>
#include <fn/functor.hpp>

#include <catch2/catch_all.hpp>

#include <string>
#include <tuple>
#include <utility>

#include <fn/detail/macro_begin.hpp>

using namespace util;

namespace {
struct Error final {
  std::string what;
};
struct OtherError final {};

// C++26 to_string formats through std::format (P2587): to_string(0.5) is "0.5", not "0.500000"
#if defined(__cpp_lib_to_string) && __cpp_lib_to_string >= 202306L
constexpr char const got_84_and_half[] = "Got 84 and 0.5";
#else
constexpr char const got_84_and_half[] = "Got 84 and 0.500000";
#endif

// Instantiating this callable for any argument is a dependent hard error: a verb that compiles
// while receiving it provably never instantiates its callback.
struct Poison final {
  template <typename T> constexpr void operator()(T &&) const { static_assert(sizeof(T) == 0); }
};

struct Xint final {
  int value;

  static auto efn(Xint const &self) noexcept -> fn::expected<int, Error> { return {self.value}; }
  auto efn1() & noexcept -> fn::expected<int, Error> { return {value + 1}; }
  auto efn2() const & noexcept -> fn::expected<int, Error> { return {value + 2}; }
  auto efn3() && noexcept -> fn::expected<int, Error> { return {value + 3}; }
  auto efn4() const && noexcept -> fn::expected<int, Error> { return {value + 4}; }

  static auto ofn(Xint const &self) noexcept -> fn::optional<int> { return {self.value}; }
  auto ofn1() & noexcept -> fn::optional<int> { return {value + 1}; }
  auto ofn2() const & noexcept -> fn::optional<int> { return {value + 2}; }
  auto ofn3() && noexcept -> fn::optional<int> { return {value + 3}; }
  auto ofn4() const && noexcept -> fn::optional<int> { return {value + 4}; }
};

template <typename S, typename Fn>
concept member_and_then = requires(S s, Fn fn) { FWD(s).and_then(fn); };

template <typename R> struct Xfn final {
  auto operator()(Xint &v) const noexcept -> R { return {v.value + 1}; }
  auto operator()(Xint const &v) const noexcept -> R { return {v.value + 2}; }
  auto operator()(Xint &&v) const noexcept -> R { return {v.value + 3}; }
  auto operator()(Xint const &&v) const noexcept -> R { return {v.value + 4}; }
};

using ExpectedXint = fn::expected<Xint, Error>;
using OptionalXint = fn::optional<Xint>;

// One battery serves both monads: the member set differs only in the returned monad.
template <typename Operand> struct member_fns;
template <> struct member_fns<ExpectedXint> {
  using result_t = fn::expected<int, Error>;
  static constexpr auto fn0 = Xint::efn;
  static constexpr auto fn1 = &Xint::efn1;
  static constexpr auto fn2 = &Xint::efn2;
  static constexpr auto fn3 = &Xint::efn3;
  static constexpr auto fn4 = &Xint::efn4;
};
template <> struct member_fns<OptionalXint> {
  using result_t = fn::optional<int>;
  static constexpr auto fn0 = Xint::ofn;
  static constexpr auto fn1 = &Xint::ofn1;
  static constexpr auto fn2 = &Xint::ofn2;
  static constexpr auto fn3 = &Xint::ofn3;
  static constexpr auto fn4 = &Xint::ofn4;
};

template <typename Operand> constexpr bool member_viability()
{
  using is = monadic_static_check<fn::and_then_t, Operand>;
  using M = member_fns<Operand>;

  static_assert(is::invocable_with_any(M::fn0));
  static_assert(is::template applicable<lvalue>(M::fn1));
  static_assert(is::template not_invocable<prvalue, cvalue, clvalue, rvalue, crvalue>(M::fn1));
  static_assert(is::invocable_with_any(M::fn2));
  static_assert(is::template applicable<prvalue, rvalue>(M::fn3));
  static_assert(is::template not_invocable<cvalue, lvalue, clvalue, crvalue>(M::fn3));
  static_assert(is::template applicable<prvalue, cvalue, rvalue, crvalue>(M::fn4));
  static_assert(is::template not_invocable<lvalue, clvalue>(M::fn4));
  return true;
}
static_assert(member_viability<ExpectedXint>());
static_assert(member_viability<OptionalXint>());
} // namespace

TEMPLATE_TEST_CASE("and_then member", "[and_then][member_functions]", ExpectedXint, OptionalXint)
{
  using namespace fn;

  using M = member_fns<TestType>;
  constexpr Xfn<typename M::result_t> fn{};

  SECTION("const")
  {
    TestType const v{std::in_place, Xint{2}};

    SECTION("static fn")
    {
      static_assert(monadic_static_check<fn::and_then_t, decltype(v)>::invocable_with_any(M::fn0));

      auto const r = fn::apply(and_then_t::apply{}, v, M::fn0);
      CHECK(r.value() == 2);

      auto const q = v | and_then(M::fn0);
      CHECK(q.value() == 2);
    }

    static_assert(monadic_static_check<fn::and_then_t, decltype(v)>::template not_invocable<lvalue>(M::fn1));

    SECTION("const lvalue-ref")
    {
      static_assert(monadic_static_check<fn::and_then_t, decltype(v)>::invocable_with_any(M::fn2));

      auto const r = fn::apply(and_then_t::apply{}, v, M::fn2);
      CHECK(r.value() == 4);

      auto const q = v | and_then(M::fn2);
      CHECK(q.value() == 4);

      auto const s = v | and_then(fn);
      CHECK(s.value() == 4);
    }

    static_assert(monadic_static_check<fn::and_then_t, decltype(v)>::template not_invocable<rvalue>(M::fn3));

    SECTION("const rvalue-ref")
    {
      static_assert(
          monadic_static_check<fn::and_then_t, decltype(v)>::template applicable<prvalue, crvalue, cvalue>(M::fn4));

      auto const r = fn::apply(and_then_t::apply{}, std::move(v), M::fn4);
      CHECK(r.value() == 6);

      auto const q = std::move(v) | and_then(M::fn4);
      CHECK(q.value() == 6);

      auto const s = std::move(v) | and_then(fn);
      CHECK(s.value() == 6);
    }
  }

  SECTION("mutable")
  {
    TestType v{std::in_place, Xint{2}};

    SECTION("static fn")
    {
      static_assert(monadic_static_check<fn::and_then_t, decltype(v)>::invocable_with_any(M::fn0));

      auto const r = fn::apply(and_then_t::apply{}, v, M::fn0);
      CHECK(r.value() == 2);

      auto const q = v | and_then(M::fn0);
      CHECK(q.value() == 2);
    }

    SECTION("lvalue-ref")
    {
      static_assert(monadic_static_check<fn::and_then_t, decltype(v)>::template applicable<lvalue>(M::fn1));

      auto const r = fn::apply(and_then_t::apply{}, v, M::fn1);
      CHECK(r.value() == 3);

      auto const q = v | and_then(M::fn1);
      CHECK(q.value() == 3);

      auto const s = v | and_then(fn);
      CHECK(s.value() == 3);
    }

    SECTION("const lvalue-ref")
    {
      static_assert(monadic_static_check<fn::and_then_t, decltype(v)>::invocable_with_any(M::fn2));

      auto const r = fn::apply(and_then_t::apply{}, v, M::fn2);
      CHECK(r.value() == 4);

      auto const q = v | and_then(M::fn2);
      CHECK(q.value() == 4);

      auto const s = std::as_const(v) | and_then(fn);
      CHECK(s.value() == 4);
    }

    SECTION("rvalue-ref")
    {
      static_assert(monadic_static_check<fn::and_then_t, decltype(v)>::template applicable<prvalue, rvalue>(M::fn3));

      auto const r = fn::apply(and_then_t::apply{}, std::move(v), M::fn3);
      CHECK(r.value() == 5);

      auto const q = std::move(v) | and_then(M::fn3);
      CHECK(q.value() == 5);

      auto const s = std::move(v) | and_then(fn);
      CHECK(s.value() == 5);
    }

    SECTION("const rvalue-ref")
    {
      static_assert(
          monadic_static_check<fn::and_then_t, decltype(v)>::template applicable<prvalue, crvalue, cvalue>(M::fn4));

      auto const r = fn::apply(and_then_t::apply{}, std::move(v), M::fn4);
      CHECK(r.value() == 6);

      auto const q = std::move(v) | and_then(M::fn4);
      CHECK(q.value() == 6);

      auto const s = std::move(std::as_const(v)) | and_then(fn);
      CHECK(s.value() == 6);
    }
  }
}

TEST_CASE("and_then", "[and_then][expected][expected_value][pack]")
{
  using namespace fn;

  using operand_t = fn::expected<int, Error>;
  using operand_other_t = fn::expected<void, Error>;
  using operand_other_err_t = fn::expected<int, OtherError>;
  using is = monadic_static_check<and_then_t, operand_t>;

  constexpr auto fnValue = [](int i) -> operand_t { return {i + 1}; };
  constexpr auto wrong = [](int) -> operand_t { throw 0; };
  constexpr auto fnFail = [](int i) -> operand_t { return ::fn::unexpected<Error>("Got " + std::to_string(i)); };
  constexpr auto fnXabs = [](int i) -> fn::expected<Xint, Error> { return {{std::abs(8 - i)}}; };

  static_assert(is::invocable_with_any(fnValue));
  static_assert(is::invocable_with_any([](auto...) -> operand_t { throw 0; }));               // allow generic call
  static_assert(is::invocable_with_any([](int) -> operand_t { throw 0; }));                   // allow copy
  static_assert(is::invocable_with_any([](unsigned) -> operand_t { throw 0; }));              // allow conversion
  static_assert(is::invocable_with_any([](int) -> operand_other_t { throw 0; }));             // allow conversion
  static_assert(is::invocable_with_any([](int const &) -> operand_t { throw 0; }));           // binds to const ref
  static_assert(is::applicable<lvalue>([](int &) -> operand_t { throw 0; }));                 // binds to lvalue
  static_assert(is::applicable<rvalue, prvalue>([](int &&) -> operand_t { throw 0; }));       // can move
  static_assert(is::applicable<rvalue, crvalue>([](int const &&) -> operand_t { throw 0; })); // binds to const rvalue
  static_assert(is::not_invocable_with_any([](int) -> operand_other_err_t { throw 0; })); // disallow error conversion
  static_assert(
      is::not_invocable<clvalue, crvalue, cvalue>([](int &) -> operand_t { throw 0; })); // cannot remove const
  static_assert(is::not_invocable<rvalue>([](int &) -> operand_t { throw 0; }));         // disallow bind
  static_assert(
      is::not_invocable<lvalue, clvalue, crvalue, cvalue>([](int &&) -> operand_t { throw 0; })); // cannot move
  static_assert(is::not_invocable_with_any([](std::string) -> operand_t { throw 0; }));           // bad type
  static_assert(is::not_invocable_with_any([]() -> operand_t { throw 0; }));                      // bad arity
  static_assert(is::not_invocable_with_any([](int, int) -> operand_t { throw 0; }));              // bad arity

  SECTION("noexcept")
  {
    constexpr auto fnNothrow = [](int i) noexcept -> operand_t { return {i + 1}; };
    constexpr auto fnThrows = [](int i) noexcept(false) -> operand_t { return {i + 1}; };

    // The member's spec is precise, and weighs BOTH sides: the callback, and the copy of the
    // untouched error. Error carries a std::string, whose copy can throw on its own - so even a
    // noexcept callback leaves the member potentially-throwing here.
    static_assert(not std::is_nothrow_copy_constructible_v<Error>);
    static_assert(not noexcept(std::declval<operand_t &>().and_then(fnNothrow)));
    static_assert(not noexcept(std::declval<operand_t &>().and_then(fnThrows)));

    // Give it an error whose copy cannot throw, and the callback alone decides.
    using nothrow_t = fn::expected<int, int>;
    constexpr auto fnNothrow2 = [](int i) noexcept -> nothrow_t { return {i + 1}; };
    constexpr auto fnThrows2 = [](int i) noexcept(false) -> nothrow_t { return {i + 1}; };
    static_assert(noexcept(std::declval<nothrow_t &>().and_then(fnNothrow2)));
    static_assert(not noexcept(std::declval<nothrow_t &>().and_then(fnThrows2)));

    // and the verb carries that answer through: every step of the pipeline - the nielbloid,
    // operator|, _swap_invoke and apply - weighs what it dispatches to, so the pipe promises exactly
    // what the member does
    static_assert(noexcept(std::declval<nothrow_t &>() | and_then(fnNothrow2)));
    static_assert(not noexcept(std::declval<nothrow_t &>() | and_then(fnThrows2)));
    static_assert(not noexcept(std::declval<operand_t &>() | and_then(fnThrows)));
    static_assert(not noexcept(std::declval<operand_t &&>() | and_then(fnThrows)));

    // Constructing the functor copies the callable into a pack, and that copy can throw too.
    struct ThrowingCopy final {
      ThrowingCopy() = default;
      ThrowingCopy(ThrowingCopy const &) noexcept(false) {}
      ThrowingCopy(ThrowingCopy &&) noexcept(false) {}
      auto operator()(int i) const noexcept -> operand_t { return {i + 1}; }
    };
    static_assert(not std::is_nothrow_copy_constructible_v<ThrowingCopy>);
    static_assert(not noexcept(and_then(std::declval<ThrowingCopy const &>())));

    // fn::apply reaches the very same apply and reports the same answer: the library's two entry
    // points to one operation agree, where they once disagreed in opposite directions
    static_assert(not noexcept(fn::apply(and_then_t::apply{}, std::declval<operand_t &>(), fnThrows)));
    static_assert(noexcept(fn::apply(and_then_t::apply{}, std::declval<nothrow_t &>(), fnNothrow2)));

    SUCCEED();
  }

  SECTION("lvalue")
  {
    SECTION("value")
    {
      operand_t a{std::in_place, 12};
      using T = decltype(a | and_then(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((a | and_then(fnValue)).value() == 13);

      SECTION("fail")
      {
        using T = decltype(a | and_then(fnFail));
        static_assert(std::is_same_v<T, operand_t>);
        REQUIRE((a | and_then(fnFail)).error().what == "Got 12");
      }

      SECTION("change type")
      {
        using T = decltype(a | and_then(fnXabs));
        static_assert(std::is_same_v<T, fn::expected<Xint, Error>>);
        REQUIRE((a | and_then(fnXabs)).value().value == 4);
      }
    }

    SECTION("error")
    {
      operand_t a{::fn::unexpect, "Not good"};
      using T = decltype(a | and_then(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((a //
               | and_then(wrong))
                  .error()
                  .what
              == "Not good");
    }

    SECTION("pack")
    {
      using operand_t = fn::expected<fn::pack<int, double>, Error>;
      operand_t a{std::in_place, fn::pack{84, 0.5}};
      constexpr auto fnPack = [](int i, double d) constexpr -> fn::expected<int, Error> { return {i * d}; };
      using T = decltype(a | and_then(fnPack));
      static_assert(std::is_same_v<T, fn::expected<int, Error>>);

      SECTION("value")
      {
        REQUIRE((a | and_then(fnPack)).value() == 42);
        SECTION("fail")
        {
          constexpr auto fnFail = [](int i, double d) constexpr -> fn::expected<int, Error> {
            return ::fn::unexpected<Error>("Got " + std::to_string(i) + " and " + std::to_string(d));
          };
          using T = decltype(a | and_then(fnFail));
          static_assert(std::is_same_v<T, fn::expected<int, Error>>);
          REQUIRE((a | and_then(fnFail)).error().what == got_84_and_half);
        }
      }

      SECTION("error")
      {
        constexpr auto wrong = [](auto...) -> operand_t { throw 0; };
        REQUIRE((operand_t{::fn::unexpect, "Not good"} | and_then(wrong)).error().what == "Not good");
      }
    }
  }

  SECTION("rvalue")
  {
    SECTION("value")
    {
      using T = decltype(operand_t{std::in_place, 12} | and_then(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((operand_t{std::in_place, 12} | and_then(fnValue)).value() == 13);

      SECTION("fail")
      {
        using T = decltype(operand_t{std::in_place, 12} | and_then(fnFail));
        static_assert(std::is_same_v<T, operand_t>);
        REQUIRE((operand_t{std::in_place, 12} | and_then(fnFail)).error().what == "Got 12");
      }

      SECTION("change type")
      {
        using T = decltype(operand_t{std::in_place, 12} | and_then(fnXabs));
        static_assert(std::is_same_v<T, fn::expected<Xint, Error>>);
        REQUIRE((operand_t{std::in_place, 12} | and_then(fnXabs)).value().value == 4);
      }
    }
    SECTION("error")
    {
      using T = decltype(operand_t{::fn::unexpect, "Not good"} | and_then(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((operand_t{::fn::unexpect, "Not good"} //
               | and_then(wrong))
                  .error()
                  .what
              == "Not good");
    }
  }

  SECTION("constexpr")
  {
    enum class Error { ThresholdExceeded, SomethingElse };
    using T = fn::expected<int, Error>;

    SECTION("same value type")
    {
      constexpr auto fn = [](int i) constexpr noexcept -> T {
        if (i < 3)
          return {i + 1};
        return ::fn::unexpected<Error>{Error::ThresholdExceeded};
      };
      constexpr auto r1 = T{0} | fn::and_then(fn);
      static_assert(r1.value() == 1);
      constexpr auto r2 = r1 | fn::and_then(fn) | fn::and_then(fn) | fn::and_then(fn);
      static_assert(r2.error() == Error::ThresholdExceeded);

      SUCCEED();
    }

    SECTION("different value type")
    {
      using T1 = fn::expected<bool, Error>;
      constexpr auto fn = [](int i) constexpr noexcept -> T1 {
        if (i == 1)
          return {true};
        if (i == 0)
          return {false};
        return ::fn::unexpected<Error>{Error::SomethingElse};
      };
      constexpr auto r1 = T{1} | fn::and_then(fn);
      static_assert(std::is_same_v<decltype(r1), fn::expected<bool, Error> const>);
      static_assert(r1.value() == true);
      constexpr auto r2 = T{0} | fn::and_then(fn);
      static_assert(r2.value() == false);
      constexpr auto r3 = T{2} | fn::and_then(fn);
      static_assert(r3.error() == Error::SomethingElse);

      SUCCEED();
    }

    SECTION("copack")
    {
      enum class Error { ThresholdExceeded, SomethingElse, UnexpectedType };
      using T = fn::expected<fn::copack_for<Xint, int>, Error>;

      SECTION("same value type")
      {
        constexpr auto fn = fn::overload{[](int i) constexpr noexcept -> T {
                                           if (i < 3)
                                             return {i + 1};
                                           return ::fn::unexpected<Error>{Error::ThresholdExceeded};
                                         },
                                         [](Xint v) constexpr noexcept -> T { return v; }};
        constexpr auto r1 = T{0} | fn::and_then(fn);
        static_assert(r1.value() == fn::copack{1});
        constexpr auto r2 = r1 | fn::and_then(fn) | fn::and_then(fn) | fn::and_then(fn);
        static_assert(r2.error() == Error::ThresholdExceeded);

        SUCCEED();
      }

      SECTION("different value type")
      {
        using T1 = fn::expected<bool, Error>;
        constexpr auto fn = fn::overload{
            [](int i) constexpr noexcept -> T1 {
              if (i == 1)
                return {true};
              if (i == 0)
                return {false};
              return ::fn::unexpected<Error>{Error::SomethingElse};
            },
            [](Xint) constexpr noexcept -> T1 { return ::fn::unexpected<Error>{Error::UnexpectedType}; }};
        constexpr auto r1 = T{1} | fn::and_then(fn);
        static_assert(std::is_same_v<decltype(r1), fn::expected<bool, Error> const>);
        static_assert(r1.value() == true);
        constexpr auto r2 = T{0} | fn::and_then(fn);
        static_assert(r2.value() == false);
        constexpr auto r3 = T{2} | fn::and_then(fn);
        static_assert(r3.error() == Error::SomethingElse);

        SUCCEED();
      }
    }

    SECTION("graded")
    {
      enum class Error { InvalidValue };
      using T = fn::expected<int, fn::copack<Error>>;

      SECTION("same error type")
      {
        constexpr auto fn1 = [](int i) -> fn::expected<int, int> {
          if (i < 2)
            return {i + 1};
          return ::fn::unexpected<int>{i};
        };

        constexpr auto r1 = T{0} | fn::and_then(fn1);
        static_assert(std::is_same_v<decltype(r1), fn::expected<int, fn::copack_for<Error, int>> const>);
        static_assert(r1.value() == 1);
        constexpr auto r2 = r1 | fn::and_then(fn1);
        static_assert(r2.value() == 2);
        constexpr auto r3 = r2 | fn::and_then(fn1);
        static_assert(r3.error() == fn::copack{2});
        constexpr auto r4 = r3 | fn::and_then(fn1);
        static_assert(r4.error() == fn::copack{2});

        SUCCEED();
      }

      SECTION("accumulate errors")
      {
        constexpr auto fn2 = [](int i) -> fn::expected<bool, Error> {
          if (i < 0 || i > 1)
            return ::fn::unexpected<Error>{Error::InvalidValue};
          return {i == 1};
        };

        constexpr auto r2 = T{1} | fn::and_then(fn2);
        static_assert(std::is_same_v<decltype(r2), fn::expected<bool, fn::copack<Error>> const>);
        static_assert(r2.value());
        constexpr auto r3 = T{2} | fn::and_then(fn2);
        static_assert(r3.error() == fn::copack{Error::InvalidValue});

        constexpr auto fn3 = [](int i) -> fn::expected<int, int> { return {i + 1}; };
        constexpr auto r4 = r3 | fn::and_then(fn3);
        static_assert(std::is_same_v<decltype(r4), fn::expected<int, fn::copack_for<Error, int>> const>);
        static_assert(r4.error() == fn::copack{Error::InvalidValue});
        constexpr auto r5 = T{2} | fn::and_then(fn3);
        static_assert(r5.value() == 3);

        SUCCEED();
      }
    }
  }
}

TEST_CASE("and_then", "[and_then][expected][expected_void]")
{
  using namespace fn;

  using operand_t = fn::expected<void, Error>;
  using operand_other_t = fn::expected<int, Error>;
  using operand_other_err_t = fn::expected<void, OtherError>;
  using is = monadic_static_check<and_then_t, operand_t>;

  int count = 0;
  auto fnValue = [&count]() -> operand_t {
    count += 1;
    return {};
  };

  constexpr auto wrong = []() -> operand_t { throw 0; };
  auto fnFail = [&count]() -> operand_t { return ::fn::unexpected<Error>("Got " + std::to_string(++count)); };
  auto fnXabs = [&count]() -> fn::expected<Xint, Error> { return {{++count}}; };

  static_assert(is::invocable_with_any(fnValue));
  static_assert(is::invocable_with_any([](auto...) -> operand_t { throw 0; }));        // allow generic call
  static_assert(is::invocable_with_any([]() -> operand_other_t { throw 0; }));         // allow conversion
  static_assert(is::not_invocable_with_any([]() -> operand_other_err_t { throw 0; })); // disallow error conversion
  static_assert(is::not_invocable_with_any([](int) -> operand_t { throw 0; }));        // bad arity
  static_assert(is::not_invocable_with_any([](int, int) -> operand_t { throw 0; }));   // bad arity

  SECTION("noexcept")
  {
    constexpr auto fnNothrow = []() noexcept -> operand_t { return {}; };
    constexpr auto fnThrows = []() noexcept(false) -> operand_t { return {}; };

    // As for a non-void value: the member weighs the untouched error's copy too, and Error's can
    // throw - so give it a nothrow error to see the callback alone decide.
    static_assert(not noexcept(std::declval<operand_t &>().and_then(fnNothrow)));

    using nothrow_t = fn::expected<void, int>;
    constexpr auto fnNothrow2 = []() noexcept -> nothrow_t { return {}; };
    constexpr auto fnThrows2 = []() noexcept(false) -> nothrow_t { return {}; };
    static_assert(noexcept(std::declval<nothrow_t &>().and_then(fnNothrow2)));
    static_assert(not noexcept(std::declval<nothrow_t &>().and_then(fnThrows2)));

    // and the verb carries it through.
    static_assert(not noexcept(std::declval<nothrow_t &>() | and_then(fnThrows2)));
    static_assert(not noexcept(std::declval<operand_t &>() | and_then(fnThrows)));
    static_assert(not noexcept(std::declval<operand_t &&>() | and_then(fnThrows)));
    SUCCEED();
  }

  SECTION("lvalue")
  {
    SECTION("value")
    {
      operand_t a{std::in_place};
      using T = decltype(a | and_then(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      (a | and_then(fnValue)).value();
      CHECK(count == 1);

      SECTION("fail")
      {
        using T = decltype(a | and_then(fnFail));
        static_assert(std::is_same_v<T, operand_t>);
        REQUIRE((a | and_then(fnFail)).error().what == "Got 2");
      }

      SECTION("change type")
      {
        using T = decltype(a | and_then(fnXabs));
        static_assert(std::is_same_v<T, fn::expected<Xint, Error>>);
        REQUIRE((a | and_then(fnXabs)).value().value == 2);
      }
    }
    SECTION("error")
    {
      operand_t a{::fn::unexpect, "Not good"};
      using T = decltype(a | and_then(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((a //
               | and_then(wrong))
                  .error()
                  .what
              == "Not good");
    }
  }

  SECTION("rvalue")
  {
    SECTION("value")
    {
      using T = decltype(operand_t{std::in_place} | and_then(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      (operand_t{std::in_place} | and_then(fnValue)).value();
      CHECK(count == 1);

      SECTION("fail")
      {
        using T = decltype(operand_t{std::in_place} | and_then(fnFail));
        static_assert(std::is_same_v<T, operand_t>);
        REQUIRE((operand_t{std::in_place} | and_then(fnFail)).error().what == "Got 2");
      }

      SECTION("change type")
      {
        using T = decltype(operand_t{std::in_place} | and_then(fnXabs));
        static_assert(std::is_same_v<T, fn::expected<Xint, Error>>);
        REQUIRE((operand_t{std::in_place} | and_then(fnXabs)).value().value == 2);
      }
    }
    SECTION("error")
    {
      using T = decltype(operand_t{::fn::unexpect, "Not good"} | and_then(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((operand_t{::fn::unexpect, "Not good"} //
               | and_then(wrong))
                  .error()
                  .what
              == "Not good");
    }
  }
}

TEST_CASE("and_then", "[and_then][optional][pack]")
{
  using namespace fn;

  using operand_t = fn::optional<int>;
  using operand_other_t = fn::optional<double>;
  using is = monadic_static_check<and_then_t, operand_t>;

  constexpr auto fnValue = [](int i) -> operand_t { return {i + 1}; };
  constexpr auto wrong = [](int) -> operand_t { throw 0; };
  constexpr auto fnFail = [](int) -> operand_t { return {}; };
  constexpr auto fnXabs = [](int i) -> fn::optional<Xint> { return {{std::abs(8 - i)}}; };

  static_assert(is::invocable_with_any(fnValue));
  static_assert(is::invocable_with_any([](auto...) -> operand_t { throw 0; }));               // allow generic call
  static_assert(is::invocable_with_any([](int) -> operand_t { throw 0; }));                   // allow copy
  static_assert(is::invocable_with_any([](unsigned) -> operand_t { throw 0; }));              // allow conversion
  static_assert(is::invocable_with_any([](int) -> operand_other_t { throw 0; }));             // allow conversion
  static_assert(is::invocable_with_any([](int const &) -> operand_t { throw 0; }));           // binds to const ref
  static_assert(is::applicable<lvalue>([](int &) -> operand_t { throw 0; }));                 // binds to lvalue
  static_assert(is::applicable<rvalue, prvalue>([](int &&) -> operand_t { throw 0; }));       // can move
  static_assert(is::applicable<rvalue, crvalue>([](int const &&) -> operand_t { throw 0; })); // binds to const rvalue
  static_assert(
      is::not_invocable<clvalue, crvalue, cvalue>([](int &) -> operand_t { throw 0; })); // cannot remove const
  static_assert(is::not_invocable<rvalue>([](int &) -> operand_t { throw 0; }));         // disallow bind
  static_assert(
      is::not_invocable<lvalue, clvalue, crvalue, cvalue>([](int &&) -> operand_t { throw 0; })); // cannot move
  static_assert(is::not_invocable_with_any([](std::string) -> operand_t { throw 0; }));           // bad type
  static_assert(is::not_invocable_with_any([]() -> operand_t { throw 0; }));                      // bad arity
  static_assert(is::not_invocable_with_any([](int, int) -> operand_t { throw 0; }));              // bad arity

  SECTION("noexcept")
  {
    constexpr auto fnNothrow = [](int i) noexcept -> operand_t { return {i + 1}; };
    constexpr auto fnThrows = [](int i) noexcept(false) -> operand_t { return {i + 1}; };

    // As for expected: the member is precise, and the verb propagates it.
    static_assert(noexcept(std::declval<operand_t &>().and_then(fnNothrow)));
    static_assert(not noexcept(std::declval<operand_t &>().and_then(fnThrows)));
    static_assert(not noexcept(std::declval<operand_t &>() | and_then(fnThrows)));
    static_assert(not noexcept(std::declval<operand_t &&>() | and_then(fnThrows)));
    SUCCEED();
  }

  SECTION("lvalue")
  {
    SECTION("value")
    {
      operand_t a{12};
      using T = decltype(a | and_then(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((a | and_then(fnValue)).value() == 13);

      SECTION("fail")
      {
        using T = decltype(a | and_then(fnFail));
        static_assert(std::is_same_v<T, operand_t>);
        REQUIRE(not(a | and_then(fnFail)).has_value());
      }

      SECTION("change type")
      {
        using T = decltype(a | and_then(fnXabs));
        static_assert(std::is_same_v<T, fn::optional<Xint>>);
        REQUIRE((a | and_then(fnXabs)).value().value == 4);
      }
    }
    SECTION("error")
    {
      operand_t a{std::nullopt};
      using T = decltype(a | and_then(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE(not(a | and_then(wrong)).has_value());
    }
  }

  SECTION("pack")
  {
    using operand_t = fn::optional<fn::pack<int, double>>;
    operand_t a{std::in_place, fn::pack{84, 0.5}};
    constexpr auto fnPack = [](int i, double d) constexpr -> fn::optional<int> { return {i * d}; };
    using T = decltype(a | and_then(fnPack));
    static_assert(std::is_same_v<T, fn::optional<int>>);

    SECTION("value")
    {
      REQUIRE((a | and_then(fnPack)).value() == 42);

      SECTION("fail")
      {
        constexpr auto fnFail = [](int, double) constexpr -> fn::optional<int> { return {std::nullopt}; };
        using T = decltype(a | and_then(fnFail));
        static_assert(std::is_same_v<T, fn::optional<int>>);
        REQUIRE(not(a | and_then(fnFail)).has_value());
      }
    }

    SECTION("error")
    {
      constexpr auto wrong = [](auto...) -> operand_t { throw 0; };
      REQUIRE(not(operand_t{std::nullopt} | and_then(wrong)).has_value());
    }
  }

  SECTION("rvalue")
  {
    SECTION("value")
    {
      using T = decltype(operand_t{12} | and_then(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((operand_t{12} | and_then(fnValue)).value() == 13);

      SECTION("fail")
      {
        using T = decltype(operand_t{12} | and_then(fnFail));
        static_assert(std::is_same_v<T, operand_t>);
        REQUIRE(not(operand_t{12} | and_then(fnFail)).has_value());
      }

      SECTION("change type")
      {
        using T = decltype(operand_t{12} | and_then(fnXabs));
        static_assert(std::is_same_v<T, fn::optional<Xint>>);
        REQUIRE((operand_t{12} | and_then(fnXabs)).value().value == 4);
      }
    }
    SECTION("error")
    {
      using T = decltype(operand_t{std::nullopt} | and_then(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE(not(operand_t{std::nullopt} //
                  | and_then(wrong))
                     .has_value());
    }
  }

  SECTION("constexpr")
  {
    using T = fn::optional<int>;

    SECTION("same value type")
    {
      constexpr auto fn = [](int i) constexpr noexcept -> T {
        if (i < 3)
          return {i + 1};
        return {};
      };
      constexpr auto r1 = T{0} | fn::and_then(fn);
      static_assert(r1.value() == 1);
      constexpr auto r2 = r1 | fn::and_then(fn) | fn::and_then(fn) | fn::and_then(fn);
      static_assert(not r2.has_value());

      SUCCEED();
    }

    SECTION("different value type")
    {
      using T1 = fn::optional<bool>;
      constexpr auto fn = [](int i) constexpr noexcept -> T1 {
        if (i == 1)
          return {true};
        if (i == 0)
          return {false};
        return {};
      };
      constexpr auto r1 = T{1} | fn::and_then(fn);
      static_assert(std::is_same_v<decltype(r1), fn::optional<bool> const>);
      static_assert(r1.value() == true);
      constexpr auto r2 = T{0} | fn::and_then(fn);
      static_assert(r2.value() == false);
      constexpr auto r3 = T{2} | fn::and_then(fn);
      static_assert(not r3.has_value());

      SUCCEED();
    }

    SECTION("copack")
    {
      using T = fn::optional<fn::copack_for<Xint, int>>;

      SECTION("same value type")
      {
        constexpr auto fn = fn::overload{[](int i) constexpr noexcept -> T {
                                           if (i < 3)
                                             return {i + 1};
                                           return {};
                                         },
                                         [](Xint v) constexpr noexcept -> T { return v; }};
        constexpr auto r1 = T{0} | fn::and_then(fn);
        static_assert(r1.value() == fn::copack{1});
        constexpr auto r2 = r1 | fn::and_then(fn) | fn::and_then(fn) | fn::and_then(fn);
        static_assert(not r2.has_value());

        SUCCEED();
      }

      SECTION("different value type")
      {
        using T1 = fn::optional<bool>;
        constexpr auto fn = fn::overload{[](int i) constexpr noexcept -> T1 {
                                           if (i == 1)
                                             return {true};
                                           if (i == 0)
                                             return {false};
                                           return {};
                                         },
                                         [](Xint) constexpr noexcept -> T1 { return {}; }};
        constexpr auto r1 = T{1} | fn::and_then(fn);
        static_assert(std::is_same_v<decltype(r1), fn::optional<bool> const>);
        static_assert(r1.value() == true);
        constexpr auto r2 = T{0} | fn::and_then(fn);
        static_assert(r2.value() == false);
        constexpr auto r3 = T{2} | fn::and_then(fn);
        static_assert(not r3.has_value());

        SUCCEED();
      }
    }
  }
}

TEST_CASE("and_then choice", "[and_then][choice]")
{
  using namespace fn;

  using operand_t = fn::choice<bool, double, int>;
  using operand_other_t = fn::choice<Xint>;
  using is = monadic_static_check<and_then_t, operand_t>;

  constexpr auto fnValue = [](auto i) -> operand_t { return {i + 1}; };
  constexpr auto fnXabs = [](int i) -> operand_other_t { return {Xint{std::abs(8 - i)}}; };

  static_assert(is::invocable_with_any(fnValue));
  static_assert(is::invocable_with_any([](int) -> operand_t { throw 0; }));                    // allow copy
  static_assert(is::invocable_with_any([](unsigned) -> operand_t { throw 0; }));               // allow conversion
  static_assert(is::invocable_with_any([](int) -> operand_other_t { throw 0; }));              // allow conversion
  static_assert(is::invocable_with_any([](int const &) -> operand_t { throw 0; }));            // binds to const ref
  static_assert(is::applicable<lvalue>([](auto &) -> operand_t { throw 0; }));                 // binds to lvalue
  static_assert(is::applicable<rvalue, prvalue>([](auto &&) -> operand_t { throw 0; }));       // can move
  static_assert(is::applicable<rvalue, crvalue>([](auto const &&) -> operand_t { throw 0; })); // binds to const rvalue

  constexpr auto fnLvalue = fn::overload{[](bool &) -> operand_t { throw 0; },   //
                                         [](double &) -> operand_t { throw 0; }, //
                                         [](int &) -> operand_t { throw 0; }};
  static_assert(is::not_invocable<clvalue, crvalue, cvalue>(fnLvalue)); // cannot remove const
  static_assert(is::not_invocable<rvalue>(fnLvalue));                   // disallow bind

  constexpr auto fnRvalue = fn::overload{[](bool &&) -> operand_t { throw 0; },   //
                                         [](double &&) -> operand_t { throw 0; }, //
                                         [](int &&) -> operand_t { throw 0; }};
  static_assert(is::not_invocable<lvalue, clvalue, crvalue, cvalue>(fnRvalue));      // cannot move
  static_assert(is::not_invocable_with_any([](int &) -> operand_t { throw 0; }));    // not enough types
  static_assert(is::not_invocable_with_any([]() -> operand_t { throw 0; }));         // bad arity
  static_assert(is::not_invocable_with_any([](int, int) -> operand_t { throw 0; })); // bad arity

  SECTION("noexcept")
  {
    constexpr auto fnThrows = [](auto i) noexcept(false) -> operand_t { return {i + 1}; };

    // the member propagates, as optional's and expected's do
    static_assert(not noexcept(std::declval<operand_t &>().and_then(fnThrows)));

    // and the verb layer propagates it, for every monad, choice included.
    static_assert(not noexcept(std::declval<operand_t &>() | and_then(fnThrows)));
    static_assert(not noexcept(std::declval<operand_t &&>() | and_then(fnThrows)));
    SUCCEED();
  }

  SECTION("lvalue")
  {
    SECTION("value")
    {
      operand_t a{12};
      using T = decltype(a | and_then(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE(*(a | and_then(fnValue)).get_ptr<int>() == 13);

      SECTION("change type")
      {
        using T = decltype(a | and_then(fnXabs));
        static_assert(std::is_same_v<T, fn::choice<Xint>>);
        REQUIRE((a | and_then(fnXabs)).get_ptr<Xint>()->value == 4);
      }
    }
  }

  SECTION("rvalue")
  {
    SECTION("value")
    {
      using T = decltype(operand_t{12} | and_then(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE(*(operand_t{12} | and_then(fnValue)).get_ptr<int>() == 13);

      SECTION("change type")
      {
        using T = decltype(operand_t{12} | and_then(fnXabs));
        static_assert(std::is_same_v<T, fn::choice<Xint>>);
        REQUIRE((operand_t{12} | and_then(fnXabs)).get_ptr<Xint>()->value == 4);
      }
    }
  }

  SECTION("constexpr")
  {
    using T = fn::choice<double, int>;

    SECTION("same value type")
    {
      constexpr auto fn = [](int i) constexpr noexcept -> T {
        if (i < 3)
          return {i + 1};
        return {0.0};
      };
      constexpr auto r1 = T{0} | fn::and_then(fn);
      static_assert(r1.apply([](int i) -> int { return i; }) == 1);
      constexpr auto r2 = T{0.5} | fn::and_then(fn);
      static_assert(r2.apply([](int i) -> int { return i; }) == 1);
      constexpr auto r3 = r1 | fn::and_then(fn) | fn::and_then(fn) | fn::and_then(fn);
      static_assert(r3.apply([](double i) -> int { return i; }) == 0.0);

      SUCCEED();
    }

    SECTION("different value type")
    {
      using T1 = fn::choice<bool, int>;
      constexpr auto fn = [](int i) constexpr noexcept -> T1 {
        if (i == 1)
          return {true};
        else if (i == 0)
          return {false};
        else
          return {std::move(i)};
      };
      constexpr auto r1 = T{1} | fn::and_then(fn);
      static_assert(std::is_same_v<decltype(r1), fn::choice<bool, int> const>);
      static_assert(r1.apply([](bool i) -> bool { return i; }) == true);
      constexpr auto r2 = T{0} | fn::and_then(fn);
      static_assert(r2.apply([](bool i) -> bool { return i; }) == false);
      constexpr auto r3 = T{2} | fn::and_then(fn);
      static_assert(r3.apply([](int i) -> int { return i; }) == 2);

      SUCCEED();
    }
  }
}

TEST_CASE("and_then across the identity cluster", "[and_then][just][choice][expected][identity]")
{
  struct A final {
    bool operator==(A const &) const = default;
  };
  struct B final {
    bool operator==(B const &) const = default;
  };
  struct U final {
    bool operator==(U const &) const = default;
  };
  struct V final {
    bool operator==(V const &) const = default;
  };
  using E0 = fn::copack<>;

  SECTION("endo binds stay on the members")
  {
    // the piped form of the superset join (the member's), value-returning here to pin the type
    auto r1 = fn::choice_for<A, B>{A{}}
              | fn::and_then(fn::overload{[](A) { return fn::choice<U>{U{}}; }, //
                                          [](B) { return fn::choice_for<U, V>{V{}}; }});
    static_assert(std::is_same_v<decltype(r1), fn::choice_for<U, V>>);
    CHECK(r1 == fn::choice_for<U, V>{U{}});
    auto r2 = fn::just{3} | fn::and_then([](int i) { return fn::just<bool>{i != 0}; });
    static_assert(std::is_same_v<decltype(r2), fn::just<bool>>);
    CHECK(r2.value());
    // an identity expected keeps member semantics for expected results, widening included
    auto r3 = fn::expected<int, E0>{42} | fn::and_then([](int) { return fn::expected<bool, U>{true}; });
    static_assert(std::is_same_v<decltype(r3), fn::expected<bool, fn::copack<U>>>);
    CHECK(r3.value());
  }

  SECTION("choice converges on one just")
  {
    // a choice is a just, so convergent just branches are the member's own bind, no crossing
    constexpr auto fnJust = fn::overload{[](A) { return fn::just<int>{1}; }, //
                                         [](B) { return fn::just<int>{2}; }};
    auto r = fn::choice_for<A, B>{A{}} | fn::and_then(fnJust);
    static_assert(std::is_same_v<decltype(r), fn::just<int>>);
    CHECK(r.value() == 1);
    CHECK((fn::choice_for<A, B>{B{}} | fn::and_then(fnJust)).value() == 2);
    // named source: VS 2022 misreads a mid-expression prvalue's empty-class union member
    // (the workaround's full story is in tests/fn/just_choice.cpp)
    constexpr fn::choice_for<A, B> ca{A{}};
    static_assert((ca | fn::and_then(fnJust)).value() == 1);

    // justs of different payloads join into the choice over them, on the member as well: a bare
    // payload enters as itself, a choice splices in, and just<void> enters as the unit pack<>
    constexpr auto fnMixed = fn::overload{[](A) { return fn::just<int>{1}; }, //
                                          [](B) { return fn::choice_for<U, V>{V{}}; }};
    static_assert(std::is_same_v<decltype(ca | fn::and_then(fnMixed)), fn::choice_for<int, U, V>>);
    static_assert((ca | fn::and_then(fnMixed)) == fn::choice<int>{1});
    CHECK((fn::choice_for<A, B>{B{}} | fn::and_then(fnMixed)) == fn::choice<V>{V{}});
    static_assert(fn::applicable_and_then<decltype(fnMixed) &, fn::choice_for<A, B> const &>);
    static_assert(not fn::applicable_and_then_across<decltype(fnMixed) &, fn::choice_for<A, B> const &>);
    constexpr auto fnUnit = fn::overload{[](A) { return fn::just<void>{}; }, //
                                         [](B) { return fn::just<int>{2}; }};
    static_assert(std::is_same_v<decltype(ca | fn::and_then(fnUnit)), fn::choice_for<fn::pack<>, int>>);
    static_assert((ca | fn::and_then(fnUnit)).has_value(std::in_place_type<fn::pack<>>));
    CHECK((fn::choice_for<A, B>{B{}} | fn::and_then(fnUnit)) == fn::choice<int>{2});
  }

  SECTION("reference payloads")
  {
    int x = 1;
    int y = 2;
    // named sources: a result holding a reference is bound from an lvalue owner only
    fn::choice_for<A, B> srcA{A{}};
    fn::choice_for<A, B> srcB{B{}};
    fn::expected<fn::copack_for<A, B>, E0> expA{fn::copack_for<A, B>{A{}}};
    // Matching reference-just results preserve the referent through member and pipeline calls.
    auto const fnRef = fn::overload{[&x](A) { return fn::just<int &>{x}; }, //
                                    [&y](B) { return fn::just<int &>{y}; }};
    auto r1 = srcB | fn::and_then(fnRef);
    static_assert(std::is_same_v<decltype(r1), fn::just<int &>>);
    CHECK(&r1.value() == &y);
    CHECK(&srcA.and_then(fnRef).value() == &x);
    auto r2 = expA | fn::and_then(fnRef);
    static_assert(std::is_same_v<decltype(r2), fn::just<int &>>);
    CHECK(&r2.value() == &x);
    static_assert([] {
      int v = 1;
      auto const fnView = fn::overload{[&v](A) { return fn::just<int &>{v}; }, //
                                       [&v](B) { return fn::just<int &>{v}; }};
      // named source: the same VS 2022 misread as above
      constexpr fn::choice_for<A, B> cb{B{}};
      return &cb.and_then(fnView).value() == &v;
    }());

    // Divergent results join a reference payload as a reference alternative, as optional joins do.
    auto const fnMixed = fn::overload{[&x](A) { return fn::just<int &>{x}; }, //
                                      [](B) { return fn::just<long>{2}; }};
    auto m1 = srcA.and_then(fnMixed);
    static_assert(std::is_same_v<decltype(m1), fn::choice_for<int &, long>>);
    CHECK(m1.get_ptr<int &>() == &x);
    auto m2 = srcB | fn::and_then(fnMixed);
    static_assert(std::is_same_v<decltype(m2), fn::choice_for<int &, long>>);
    CHECK(*m2.get_ptr<long>() == 2);
    auto m3 = expA | fn::and_then(fnMixed);
    static_assert(std::is_same_v<decltype(m3), fn::choice_for<int &, long>>);
    CHECK(m3.get_ptr<int &>() == &x);
    // ... and a value of the referent's own type stays a separate alternative
    auto const fnSame = fn::overload{[&x](A) { return fn::just<int &>{x}; }, //
                                     [](B) { return fn::just<int>{2}; }};
    auto s1 = srcA.and_then(fnSame);
    static_assert(std::is_same_v<decltype(s1), fn::choice_for<int, int &>>);
    CHECK(s1.get_ptr<int &>() == &x);
    CHECK(*(srcB | fn::and_then(fnSame)).get_ptr<int>() == 2);
    static_assert([] {
      int v = 1;
      auto const fnView = fn::overload{[&v](A) { return fn::just<int &>{v}; }, //
                                       [](B) { return fn::just<int>{2}; }};
      // named sources: the same VS 2022 misread as above
      constexpr fn::choice_for<A, B> ca{A{}};
      constexpr fn::choice_for<A, B> cb{B{}};
      return ca.and_then(fnView).get_ptr<int &>() == &v && *cb.and_then(fnView).get_ptr<int>() == 2;
    }());
    // Owning payloads of different types join too.
    constexpr auto fnOwned = fn::overload{[](A) { return fn::just<long>{1}; }, //
                                          [](B) { return fn::just<int>{2}; }};
    static_assert(member_and_then<fn::choice_for<A, B> &, decltype(fnOwned) const &>);
    static_assert(fn::applicable_and_then_across<decltype(fnOwned) const &, fn::expected<fn::copack_for<A, B>, E0> &>);

    // A pipeline callback can return an optional referring to the same object.
    fn::just<int &> j{x};
    auto r3 = j | fn::and_then([](int &i) { return fn::optional<int &>{i}; });
    static_assert(std::is_same_v<decltype(r3), fn::optional<int &>>);
    CHECK(&r3.value() == &x);
    static_assert([] {
      int v = 1;
      auto o = fn::just<int &>{v} | fn::and_then([](int &i) { return fn::optional<int &>{i}; });
      return &o.value() == &v;
    }());
  }

  SECTION("just binds to a choice, and crosses to the identity expected")
  {
    auto r1 = fn::just{3} | fn::and_then([](int) { return fn::choice<U>{U{}}; });
    static_assert(std::is_same_v<decltype(r1), fn::choice<U>>);
    CHECK(r1 == fn::choice<U>{U{}});
    auto r2 = fn::just{3} | fn::and_then([](int i) { return fn::expected<bool, E0>{i != 0}; });
    static_assert(std::is_same_v<decltype(r2), fn::expected<bool, E0>>);
    CHECK(r2.value());
    static_assert((fn::just{3} | fn::and_then([](int) { return fn::choice<U>{U{}}; })) == fn::choice<U>{U{}});
  }

  SECTION("identity expected evaporates into the superset choice")
  {
    constexpr auto fnJoin = fn::overload{[](A) { return fn::choice<U>{U{}}; }, //
                                         [](B) { return fn::choice_for<U, V>{V{}}; }};
    fn::expected<fn::copack_for<A, B>, E0> e{fn::copack_for<A, B>{B{}}};
    auto r = std::move(e) | fn::and_then(fnJoin);
    static_assert(std::is_same_v<decltype(r), fn::choice_for<U, V>>);
    CHECK(r == fn::choice_for<U, V>{V{}});
    // named source: the same VS 2022 misread as above
    constexpr fn::expected<fn::copack_for<A, B>, E0> ea{fn::copack_for<A, B>{A{}}};
    static_assert((ea | fn::and_then(fnJoin)) == fn::choice_for<U, V>{U{}});

    // the crossing joins by payload, as the member does: a branch's just<int> lands on int beside
    // the alternative just<int>, reached by a branch returning just<just<int>>
    constexpr auto fnBoxed = fn::overload{[](A) { return fn::just<int>{1}; }, //
                                          [](B) { return fn::just<fn::just<int>>{fn::just<int>{2}}; }};
    static_assert(std::is_same_v<decltype(ea | fn::and_then(fnBoxed)), fn::choice_for<int, fn::just<int>>>);
    static_assert((ea | fn::and_then(fnBoxed)) == fn::choice<int>{1});
    CHECK((fn::expected<fn::copack_for<A, B>, E0>{fn::copack_for<A, B>{B{}}} | fn::and_then(fnBoxed))
          == fn::choice<fn::just<int>>{fn::just<int>{2}});
  }

  SECTION("identity expected, single and void payloads; the void just")
  {
    auto r1 = fn::expected<int, E0>{42} | fn::and_then([](int i) { return fn::just<int>{i}; });
    static_assert(std::is_same_v<decltype(r1), fn::just<int>>);
    CHECK(r1.value() == 42);
    auto r2 = fn::expected<void, E0>{} | fn::and_then([] { return fn::choice<U>{U{}}; });
    static_assert(std::is_same_v<decltype(r2), fn::choice<U>>);
    CHECK(r2 == fn::choice<U>{U{}});
    auto r3 = fn::just{} | fn::and_then([] { return fn::just<int>{9}; });
    static_assert(std::is_same_v<decltype(r3), fn::just<int>>);
    CHECK(r3.value() == 9);
  }

  SECTION("noexcept and constraints")
  {
    constexpr auto nothrowChoice = [](int) noexcept { return fn::choice<U>{U{}}; };
    constexpr auto nothrowCross = [](int) noexcept { return fn::expected<int, E0>{1}; };
    fn::just<int> j{3};
    static_assert(noexcept(j | fn::and_then(nothrowChoice)));
    static_assert(noexcept(j | fn::and_then(nothrowCross)));
    static_assert(not noexcept(j | fn::and_then([](int) { return fn::choice<U>{U{}}; })));
    static_assert(not noexcept(j | fn::and_then([](int) { return fn::expected<int, E0>{1}; })));

    // only an identity input crosses kinds - to an identity result, or over the #376 bridge to
    // optional and expected (their sections below)
    static_assert(fn::applicable_and_then_across<decltype(nothrowCross), fn::just<int> &>);
    constexpr auto fnJust = [](int) { return fn::just<int>{1}; };
    static_assert(not fn::applicable_and_then_across<decltype(fnJust), fn::expected<int, U> &>);
    static_assert(not fn::applicable_and_then_across<decltype(fnJust), fn::optional<int> &>);
    constexpr auto fnValue = [](int i) { return i; };
    static_assert(not fn::applicable_and_then_across<decltype(fnValue), fn::just<int> &>);
    // A just result, including a choice, uses the member bind rather than cross-carrier dispatch.
    static_assert(not fn::applicable_and_then_across<decltype(fnJust), fn::just<int> &>);
    static_assert(not fn::applicable_and_then_across<decltype(nothrowChoice), fn::just<int> &>);
    // an uninhabited copack payload has no branches to join - the probe answers, not asserts
    static_assert(not fn::applicable_and_then_across<decltype(fnJust), fn::expected<fn::copack<>, E0> &>);

    // the across arm serves every operand category, as the curated verbs do
    using is_across = monadic_static_check<fn::and_then_t, fn::just<int>>;
    static_assert(is_across::invocable_with_any([](int) { return fn::choice<U>{U{}}; }));
    static_assert(is_across::not_invocable_with_any([](int) { return 42; }));
    SUCCEED();
  }

  SECTION("the bridge: identity inputs cross to optional and expected")
  {
    // the value channel is inhabited, so the callback genuinely runs and its kind is the result's
    auto r1 = fn::just{1} | fn::and_then([](int i) { return fn::optional<int>{i}; });
    static_assert(std::is_same_v<decltype(r1), fn::optional<int>>);
    CHECK(r1.value() == 1);
    auto r2 = fn::expected<int, E0>{1} | fn::and_then([](int i) { return fn::optional<int>{i + 1}; });
    static_assert(std::is_same_v<decltype(r2), fn::optional<int>>);
    CHECK(r2.value() == 2);
    // fallibility introduced by the callback - just carries no grade, the result is as declared
    auto r3 = fn::just{3} | fn::and_then([](int i) { return fn::expected<int, U>{i}; });
    static_assert(std::is_same_v<decltype(r3), fn::expected<int, U>>);
    CHECK(r3.value() == 3);
    // choice dispatch with convergent optional branches ...
    constexpr auto fnC = fn::overload{[](A) { return fn::optional<int>{1}; }, //
                                      [](B) { return fn::optional<int>{2}; }};
    auto r4 = fn::choice_for<A, B>{B{}} | fn::and_then(fnC);
    static_assert(std::is_same_v<decltype(r4), fn::optional<int>>);
    CHECK(r4.value() == 2);
    CHECK((fn::choice_for<A, B>{A{}} | fn::and_then(fnC)).value() == 1);
    // ... and heterogeneous ones joining under the #98 rules
    constexpr auto fnH = fn::overload{[](A) { return fn::optional<U>{U{}}; }, //
                                      [](B) { return fn::optional<V>{V{}}; }};
    auto r5 = fn::choice_for<A, B>{A{}} | fn::and_then(fnH);
    static_assert(std::is_same_v<decltype(r5), fn::optional<fn::copack_for<U, V>>>);
    CHECK(r5.value() == fn::copack_for<U, V>{U{}});
    CHECK((fn::choice_for<A, B>{B{}} | fn::and_then(fnH)).value() == fn::copack_for<U, V>{V{}});
    // named sources: VS 2022 misreads a mid-expression prvalue's empty-class union member
    constexpr fn::choice_for<A, B> cb{B{}};
    static_assert((cb | fn::and_then(fnH)).value() == fn::copack_for<U, V>{V{}});
    static_assert((fn::just{1} | fn::and_then([](int i) { return fn::optional<int>{i}; })).value() == 1);
    constexpr fn::expected<int, E0> ce{8};
    static_assert((ce | fn::and_then([](int i) { return fn::optional<int>{i + 1}; })).value() == 9);

    // the void just bridges too - nullary callback, result exactly as declared (no grade to
    // join); its iso-sibling keeps the member's graded world, a copack<> grade acquiring the
    // callback's error - each carrier keeps its own vocabulary under one expression
    auto r6 = fn::just{} | fn::and_then([] { return fn::expected<int, U>{6}; });
    static_assert(std::is_same_v<decltype(r6), fn::expected<int, U>>);
    CHECK(r6.value() == 6);
    auto r7 = fn::just{} | fn::and_then([] { return fn::optional<int>{7}; });
    static_assert(std::is_same_v<decltype(r7), fn::optional<int>>);
    CHECK(r7.value() == 7);
    auto r8 = fn::expected<void, E0>{} | fn::and_then([] { return fn::expected<int, U>{8}; });
    static_assert(std::is_same_v<decltype(r8), fn::expected<int, fn::copack<U>>>);
    CHECK(r8.value() == 8);
    static_assert((fn::just{} | fn::and_then([] { return fn::expected<int, U>{6}; })).value() == 6);
  }

  SECTION("the bridge refusals answer, and their converses hold")
  {
    constexpr auto can = [](auto &&v, auto &&fn) { return requires { FWD(v) | fn::and_then(FWD(fn)); }; };
    constexpr auto fnMixed = fn::overload{[](A) { return fn::optional<int>{}; }, //
                                          [](B) { return fn::expected<int, U>{1}; }};
    constexpr auto fnConv = fn::overload{[](A) { return fn::optional<int>{}; }, //
                                         [](B) { return fn::optional<int>{1}; }};
    // a branch set mixing the target kinds answers false - and asking no longer trips the select
    // convergence assert, which naming the member used to do for every divergent non-choice set
    static_assert(not can(fn::choice_for<A, B>{A{}}, fnMixed));
    static_assert(can(fn::choice_for<A, B>{A{}}, fnConv)); // the converse
    static_assert(not fn::applicable_and_then<decltype(fnMixed) &, fn::choice_for<A, B> &&>);
    static_assert(not fn::applicable_and_then_across<decltype(fnMixed) &, fn::choice_for<A, B> &&>);
    // a live-error expected still cannot switch kinds - its error would be dropped
    static_assert(not can(fn::expected<int, U>{1}, [](int) { return fn::optional<int>{}; }));
    static_assert(can(fn::expected<int, E0>{1}, [](int) { return fn::optional<int>{}; })); // converse
    SUCCEED();
  }
}

TEST_CASE("and_then joins heterogeneous expected branches", "[and_then][expected][copack]")
{
  struct A final {
    bool operator==(A const &) const = default;
  };
  struct B final {
    bool operator==(B const &) const = default;
  };
  struct X final {
    bool operator==(X const &) const = default;
  };
  struct Y final {
    bool operator==(Y const &) const = default;
  };
  struct E0 final {
    bool operator==(E0 const &) const = default;
  };
  struct E1 final {
    bool operator==(E1 const &) const = default;
  };
  struct E2 final {
    bool operator==(E2 const &) const = default;
  };
  using In = fn::expected<fn::copack_for<A, B>, fn::copack<E0>>;
  using InB = fn::expected<fn::copack_for<A, B>, fn::copack<>>;
  constexpr auto fnJoin = fn::overload{[](A) { return fn::expected<X, fn::copack<E1>>{X{}}; },
                                       [](B) { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
  constexpr auto canM = [](auto &&v, auto &&fn) { return requires { FWD(v).and_then(FWD(fn)); }; };
  constexpr auto canP = [](auto &&v, auto &&fn) { return requires { FWD(v) | fn::and_then(FWD(fn)); }; };

  SECTION("values join, errors union with self's grade")
  {
    auto r = In{fn::copack_for<A, B>{B{}}}.and_then(fnJoin);
    static_assert(std::is_same_v<decltype(r), fn::expected<fn::copack_for<X, Y>, fn::copack_for<E0, E1, E2>>>);
    CHECK(r.value() == fn::copack_for<X, Y>{Y{}});
    auto e = In{fn::unexpect, fn::copack<E0>{E0{}}}.and_then(fnJoin);
    CHECK(e.error() == fn::copack_for<E0, E1, E2>{E0{}});
    // the error path in every remaining value category
    In el{fn::unexpect, fn::copack<E0>{E0{}}};
    CHECK(el.and_then(fnJoin).error() == fn::copack_for<E0, E1, E2>{E0{}});
    CHECK(std::as_const(el).and_then(fnJoin).error() == fn::copack_for<E0, E1, E2>{E0{}});
    CHECK(std::move(std::as_const(el)).and_then(fnJoin).error() == fn::copack_for<E0, E1, E2>{E0{}});
    // named source: VS 2022 misreads a mid-expression prvalue's empty-class union member
    constexpr In ca{fn::copack_for<A, B>{A{}}};
    static_assert(ca.and_then(fnJoin).value() == fn::copack_for<X, Y>{X{}});

    // the piped spelling agrees
    auto p = In{fn::copack_for<A, B>{A{}}} | fn::and_then(fnJoin);
    static_assert(std::is_same_v<decltype(p), fn::expected<fn::copack_for<X, Y>, fn::copack_for<E0, E1, E2>>>);
    CHECK(p.value() == fn::copack_for<X, Y>{X{}});
  }

  SECTION("a plain error is retained exactly while the values still join")
  {
    using InP = fn::expected<fn::copack_for<A, B>, E0>;
    constexpr auto fn2 = fn::overload{[](A) { return fn::expected<X, E0>{X{}}; }, //
                                      [](B) { return fn::expected<Y, E0>{Y{}}; }};
    auto r = InP{fn::copack_for<A, B>{A{}}}.and_then(fn2);
    static_assert(std::is_same_v<decltype(r), fn::expected<fn::copack_for<X, Y>, E0>>);
    CHECK(r.value() == fn::copack_for<X, Y>{X{}});
    // ... and a branch changing the plain error answers, not errors
    constexpr auto fnBad = fn::overload{[](A) { return fn::expected<X, E0>{X{}}; }, //
                                        [](B) { return fn::expected<Y, E1>{Y{}}; }};
    static_assert(not canM(InP{fn::copack_for<A, B>{A{}}}, fnBad));
  }

  SECTION("copack-valued results flatten and overlapping alternatives dedup")
  {
    constexpr auto fn3 = fn::overload{
        [](A) { return fn::expected<fn::copack_for<X, Y>, fn::copack_for<E0, E1>>{fn::copack_for<X, Y>{X{}}}; },
        [](B) { return fn::expected<Y, fn::copack<E1>>{Y{}}; }};
    auto r = In{fn::copack_for<A, B>{B{}}}.and_then(fn3);
    static_assert(std::is_same_v<decltype(r), fn::expected<fn::copack_for<X, Y>, fn::copack_for<E0, E1>>>);
    CHECK(r.value() == fn::copack_for<X, Y>{Y{}});
  }

  SECTION("a copack<> grade acquires the branch errors")
  {
    auto r = InB{fn::copack_for<A, B>{A{}}}.and_then(fnJoin);
    static_assert(std::is_same_v<decltype(r), fn::expected<fn::copack_for<X, Y>, fn::copack_for<E1, E2>>>);
    CHECK(r.value() == fn::copack_for<X, Y>{X{}});

    // the piped spelling agrees - an identity input must not divert the join into the cluster
    auto p = InB{fn::copack_for<A, B>{B{}}} | fn::and_then(fnJoin);
    static_assert(std::is_same_v<decltype(p), fn::expected<fn::copack_for<X, Y>, fn::copack_for<E1, E2>>>);
    CHECK(p.value() == fn::copack_for<X, Y>{Y{}});
    // named source: VS 2022 misreads a mid-expression prvalue's empty-class union member
    constexpr InB cb{fn::copack_for<A, B>{A{}}};
    static_assert((cb | fn::and_then(fnJoin)).value() == fn::copack_for<X, Y>{X{}});
  }

  SECTION("convergent branches keep their exact type and the widening behaviour")
  {
    constexpr auto fnConv = fn::overload{[](A) { return fn::expected<X, fn::copack<E1>>{X{}}; },
                                         [](B) { return fn::expected<X, fn::copack<E1>>{X{}}; }};
    auto r = In{fn::copack_for<A, B>{A{}}}.and_then(fnConv);
    static_assert(std::is_same_v<decltype(r), fn::expected<X, fn::copack_for<E0, E1>>>);
    CHECK(r.value() == X{});

    // branches convergent only after stripping cv/ref engage the join instead: the hetero tier
    // already owns reference-returning branches, so a more-alike set must not assert
    // (no constexpr twin - the reference-returning branch needs static storage, barred in
    // constant evaluation until C++23)
    constexpr auto fnRefConv = fn::overload{[](A) -> fn::expected<X, fn::copack<E1>> & {
                                              static fn::expected<X, fn::copack<E1>> e{X{}};
                                              return e;
                                            },
                                            [](B) { return fn::expected<X, fn::copack<E1>>{X{}}; }};
    auto rr = In{fn::copack_for<A, B>{A{}}}.and_then(fnRefConv);
    static_assert(std::is_same_v<decltype(rr), fn::expected<X, fn::copack_for<E0, E1>>>);
    CHECK(rr.value() == X{});
    CHECK((In{fn::copack_for<A, B>{B{}}} | fn::and_then(fnRefConv)).value() == X{}); // the pipe agrees

    // the convergent-exact path returns the callback's expected directly, so an immovable value
    // works - the widening tier, which must relocate, could not carry it
    struct Imm final {
      int v;
      constexpr explicit Imm(int i) noexcept : v(i) {}
      Imm(Imm &&) = delete;
    };
    using InE = fn::expected<fn::copack_for<A, B>, fn::copack<E1>>;
    constexpr auto fnImm = fn::overload{[](A) { return fn::expected<Imm, fn::copack<E1>>{std::in_place, 1}; },
                                        [](B) { return fn::expected<Imm, fn::copack<E1>>{std::in_place, 2}; }};
    CHECK(InE{fn::copack_for<A, B>{B{}}}.and_then(fnImm).value().v == 2);
    // named source: VS 2022 misreads a mid-expression prvalue's empty-class union member
    constexpr InE ci{fn::copack_for<A, B>{A{}}};
    static_assert(ci.and_then(fnImm).value().v == 1);
  }

  SECTION("all-void branches join to void")
  {
    constexpr auto fnVoid = fn::overload{[](A) { return fn::expected<void, fn::copack<E1>>{}; },
                                         [](B) { return fn::expected<void, fn::copack<E2>>{}; }};
    auto r = In{fn::copack_for<A, B>{A{}}}.and_then(fnVoid);
    static_assert(std::is_same_v<decltype(r), fn::expected<void, fn::copack_for<E0, E1, E2>>>);
    CHECK(r.has_value());
  }

  SECTION("mixed void and non-void branches join the payload-free success as pack<>")
  {
    // No default constructor: the void branch must construct pack<>.
    struct Value final {
      int n;
      constexpr explicit Value(int i) noexcept : n(i) {}
      bool operator==(Value const &) const = default;
    };
    constexpr auto which
        = fn::overload{[](Value const &v) { return v.n; }, [] { return -1; }, [](fn::pack<>) { return -2; }};
    using Out = fn::expected<fn::copack_for<fn::pack<>, Value>, fn::copack_for<E0, E1, E2>>;
    constexpr auto fnMixed = fn::overload{[](A) { return fn::expected<void, fn::copack<E1>>{}; },
                                          [](B) { return fn::expected<Value, fn::copack<E2>>{std::in_place, 5}; }};
    constexpr auto fnFail = fn::overload{[](A) { return fn::expected<void, fn::copack<E1>>{fn::unexpect, E1{}}; },
                                         [](B) { return fn::expected<Value, fn::copack<E2>>{std::in_place, 5}; }};

    In a{fn::copack_for<A, B>{A{}}};
    static_assert(std::is_same_v<decltype(a.and_then(fnMixed)), Out>);
    static_assert(std::is_same_v<decltype(a | fn::and_then(fnMixed)), Out>);
    static_assert(fn::applicable_and_then<decltype(fnMixed), In>);
    CHECK(a.and_then(fnMixed).value().apply(which) == -1);
    CHECK(std::as_const(a).and_then(fnMixed).value().apply(which) == -1);
    CHECK(std::move(std::as_const(a)).and_then(fnMixed).value().apply(which) == -1);
    CHECK((a | fn::and_then(fnMixed)).value().apply(which) == -1);
    CHECK(std::move(a).and_then(fnMixed).value().apply(which) == -1);
    In b{fn::copack_for<A, B>{B{}}};
    CHECK(b.and_then(fnMixed).value().apply(which) == 5);
    In f{fn::copack_for<A, B>{A{}}};
    CHECK(f.and_then(fnFail).error() == fn::copack_for<E0, E1, E2>{E1{}});
    In e{fn::unexpect, fn::copack<E0>{E0{}}};
    CHECK(e.and_then(fnMixed).error() == fn::copack_for<E0, E1, E2>{E0{}});
    // named sources: the same VS 2022 misread as above
    constexpr In ca{fn::copack_for<A, B>{A{}}};
    constexpr In cb{fn::copack_for<A, B>{B{}}};
    static_assert(ca.and_then(fnMixed).value().apply(which) == -1);
    static_assert((ca | fn::and_then(fnMixed)).value().apply(which) == -1);
    static_assert(cb.and_then(fnMixed).value().apply(which) == 5);
    static_assert(ca.and_then(fnFail).error() == fn::copack_for<E0, E1, E2>{E1{}});

    using InP = fn::expected<fn::copack_for<A, B>, E0>;
    constexpr auto fnPlain = fn::overload{[](A) { return fn::expected<void, E0>{}; },
                                          [](B) { return fn::expected<Value, E0>{std::in_place, 5}; }};
    InP p{fn::copack_for<A, B>{A{}}};
    static_assert(std::is_same_v<decltype(p.and_then(fnPlain)), fn::expected<fn::copack_for<fn::pack<>, Value>, E0>>);
    CHECK(p.and_then(fnPlain).value().apply(which) == -1);
    constexpr InP cp{fn::copack_for<A, B>{A{}}};
    static_assert(cp.and_then(fnPlain).value().apply(which) == -1);

    constexpr auto fnInf = fn::overload{[](A) { return fn::expected<void, fn::copack<>>{}; },
                                        [](B) { return fn::expected<Value, fn::copack<E2>>{std::in_place, 5}; }};
    In i{fn::copack_for<A, B>{A{}}};
    static_assert(std::is_same_v<decltype(i.and_then(fnInf)),
                                 fn::expected<fn::copack_for<fn::pack<>, Value>, fn::copack_for<E0, E2>>>);
    CHECK(i.and_then(fnInf).value().apply(which) == -1);
    static_assert(ca.and_then(fnInf).value().apply(which) == -1);

    constexpr auto fnUnit = fn::overload{[](A) { return fn::expected<void, fn::copack<E1>>{}; },
                                         [](B) { return fn::expected<fn::pack<>, fn::copack<E2>>{fn::pack<>{}}; }};
    constexpr auto fnLift
        = fn::overload{[](A) { return fn::expected<void, fn::copack<E1>>{}; },
                       [](B) { return fn::expected<fn::copack<fn::pack<>>, fn::copack<E2>>{fn::pack<>{}}; }};
    using OutU = fn::expected<fn::copack<fn::pack<>>, fn::copack_for<E0, E1, E2>>;
    static_assert(std::is_same_v<decltype(b.and_then(fnUnit)), OutU>);
    static_assert(std::is_same_v<decltype(b.and_then(fnLift)), OutU>);
    CHECK(b.and_then(fnUnit).value().apply(which) == -1);
    CHECK(b.and_then(fnLift).value().apply(which) == -1);
    static_assert(cb.and_then(fnUnit).value().apply(which) == -1);
    static_assert(cb.and_then(fnLift).value().apply(which) == -1);
  }

  SECTION("a payload-free branch: dispatch, const prvalue and move-only error")
  {
    struct Value final {
      int n;
      constexpr explicit Value(int i) noexcept : n(i) {}
    };
    constexpr auto which = fn::overload{[](Value const &v) { return v.n; }, [] { return -1; }};

    using T1 = std::tuple<int>;
    using InT = fn::expected<fn::copack_for<T1, B>, fn::copack<E0>>;
    constexpr auto fnT = fn::overload{[](T1) { return 91; },
                                      [](int i) {
                                        if (i == 3)
                                          return fn::expected<void, fn::copack<E1>>{};
                                        return fn::expected<void, fn::copack<E1>>{fn::unexpect, E1{}};
                                      },
                                      [](B) { return fn::expected<Value, fn::copack<E2>>{std::in_place, 5}; }};
    InT t3{fn::copack_for<T1, B>{T1{3}}};
    InT t4{fn::copack_for<T1, B>{T1{4}}};
    static_assert(std::is_same_v<decltype(t3.and_then(fnT)),
                                 fn::expected<fn::copack_for<fn::pack<>, Value>, fn::copack_for<E0, E1, E2>>>);
    CHECK(t3.and_then(fnT).value().apply(which) == -1);
    CHECK((t3 | fn::and_then(fnT)).value().apply(which) == -1);
    CHECK(t4.and_then(fnT).error() == fn::copack_for<E0, E1, E2>{E1{}});
    constexpr InT c3{fn::copack_for<T1, B>{T1{3}}};
    constexpr InT c4{fn::copack_for<T1, B>{T1{4}}};
    static_assert(c3.and_then(fnT).value().apply(which) == -1);
    static_assert(c4.and_then(fnT).error() == fn::copack_for<E0, E1, E2>{E1{}});

    struct MoveOnly final {
      int n;
      constexpr explicit MoveOnly(int i) noexcept : n(i) {}
      constexpr MoveOnly(MoveOnly &&) noexcept = default;
      MoveOnly(MoveOnly const &) = delete;
    };
    constexpr auto fnK = fn::overload{
        [](A) noexcept -> fn::expected<void, MoveOnly> const { return fn::unexpected<MoveOnly>{MoveOnly{4}}; },
        [](B) noexcept -> fn::expected<int, MoveOnly> { return 3; }};
    constexpr auto err = fn::overload{[](E0 const &) { return -1; }, [](MoveOnly const &m) { return m.n; }};
    In k{fn::copack_for<A, B>{A{}}};
    static_assert(std::is_same_v<decltype(k.and_then(fnK)),
                                 fn::expected<fn::copack_for<fn::pack<>, int>, fn::copack_for<E0, MoveOnly>>>);
    static_assert(noexcept(k.and_then(fnK)));
    CHECK(k.and_then(fnK).error().apply(err) == 4);
    CHECK((k | fn::and_then(fnK)).error().apply(err) == 4);
    constexpr In ck{fn::copack_for<A, B>{A{}}};
    static_assert(ck.and_then(fnK).error().apply(err) == 4);
  }

  SECTION("noexcept from the reachable constructions")
  {
    In v{fn::copack_for<A, B>{A{}}};
    constexpr auto fnNothrow = fn::overload{[](A) noexcept { return fn::expected<X, fn::copack<E1>>{X{}}; },
                                            [](B) noexcept { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    static_assert(noexcept(v.and_then(fnNothrow)));
    constexpr auto fnThrows = fn::overload{[](A) { return fn::expected<X, fn::copack<E1>>{X{}}; },
                                           [](B) noexcept { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    static_assert(not noexcept(v.and_then(fnThrows)));

    // the widening arms weigh in: nothrow branches whose result relocates a throwing-move
    // alternative into the joined value still make the join throwing
    struct ThrowingMove final {
      ThrowingMove() = default;
      ThrowingMove(ThrowingMove &&) noexcept(false) {}
      bool operator==(ThrowingMove const &) const = default;
    };
    constexpr auto fnThrowingArm
        = fn::overload{[](A) noexcept { return fn::expected<ThrowingMove, fn::copack<E1>>{std::in_place}; },
                       [](B) noexcept { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    static_assert(not noexcept(v.and_then(fnThrowingArm)));
    // lifting self's error into the union weighs on the path that relocates it
    using InT = fn::expected<fn::copack_for<A, B>, fn::copack<ThrowingMove>>;
    static_assert(not noexcept(std::declval<InT &&>().and_then(fnNothrow)));
    // ... while a copack<> grade has no error to lift, and the dead arm cannot weigh
    InB b{fn::copack_for<A, B>{A{}}};
    static_assert(noexcept(b.and_then(fnNothrow)));

    constexpr auto fnVoid = fn::overload{[](A) noexcept { return fn::expected<void, fn::copack<E1>>{}; },
                                         [](B) noexcept { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    static_assert(noexcept(v.and_then(fnVoid)));
    static_assert(noexcept(v | fn::and_then(fnVoid)));
    constexpr auto fnVoidThrows = fn::overload{[](A) { return fn::expected<void, fn::copack<E1>>{}; },
                                               [](B) noexcept { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    static_assert(not noexcept(v.and_then(fnVoidThrows)));
    static_assert(not noexcept(v | fn::and_then(fnVoidThrows)));
    constexpr auto fnVoidArm = fn::overload{[](A) noexcept { return fn::expected<void, fn::copack<ThrowingMove>>{}; },
                                            [](B) noexcept { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    static_assert(not noexcept(v.and_then(fnVoidArm)));
    constexpr auto fnVoidInf = fn::overload{[](A) noexcept { return fn::expected<void, fn::copack<>>{}; },
                                            [](B) noexcept { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    static_assert(noexcept(v.and_then(fnVoidInf)));
    SUCCEED();
  }

  SECTION("exceptions")
  {
    // the widening relocation may throw at runtime: the exception propagates, and self - whose
    // alternative the callback consumed by reference only - is left unchanged; S records being
    // moved from, so unchanged is observable
    struct Boom final {
      int fuse; // the fuse-th relocation throws
      constexpr explicit Boom(int f) noexcept : fuse(f) {}
      constexpr Boom(Boom &&o) noexcept(false) : fuse(o.fuse - 1)
      {
        if (fuse == 0)
          throw 0;
      }
    };
    struct S final {
      int v;
      constexpr explicit S(int x) noexcept : v(x) {}
      constexpr S(S const &) noexcept = default;
      constexpr S(S &&o) noexcept : v(std::exchange(o.v, -1)) {}
      constexpr bool operator==(S const &) const = default;
    };
    constexpr auto fnBoom = fn::overload{[](S const &) { return fn::expected<Boom, fn::copack<E1>>{Boom{2}}; },
                                         [](B) { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    fn::expected<fn::copack_for<S, B>, fn::copack<E0>> self{fn::copack_for<S, B>{S{7}}};
    CHECK_THROWS_AS(self.and_then(fnBoom), int);
    CHECK(self.value() == fn::copack_for<S, B>{S{7}}); // not moved from, not modified

    // the same relocation completing
    constexpr auto fnSafe = fn::overload{[](A) { return fn::expected<Boom, fn::copack<E1>>{Boom{99}}; },
                                         [](B) { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    auto r = In{fn::copack_for<A, B>{A{}}}.and_then(fnSafe);
    CHECK(r.value().has_value(std::in_place_type<Boom>));
    // named source: VS 2022 misreads a mid-expression prvalue's empty-class union member
    constexpr In cs{fn::copack_for<A, B>{A{}}};
    static_assert(cs.and_then(fnSafe).value().has_value(std::in_place_type<Boom>));

    // Fuse 2 throws when the branch error enters the joined result.
    constexpr auto fnVoidBoom = fn::overload{[](S const &) { return fn::expected<void, Boom>{fn::unexpect, Boom{2}}; },
                                             [](B) { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    CHECK_THROWS_AS(self.and_then(fnVoidBoom), int);
    CHECK(self.value() == fn::copack_for<S, B>{S{7}});
    constexpr auto fnVoidSafe = fn::overload{[](A) { return fn::expected<void, Boom>{fn::unexpect, Boom{99}}; },
                                             [](B) { return fn::expected<Y, fn::copack<E2>>{Y{}}; }};
    CHECK(In{fn::copack_for<A, B>{A{}}}.and_then(fnVoidSafe).error().has_value(std::in_place_type<Boom>));
    static_assert(cs.and_then(fnVoidSafe).error().has_value(std::in_place_type<Boom>));
  }

  SECTION("the overload the join is typed from is the one invoked")
  {
    struct Pinned final {
      int n;
      constexpr explicit Pinned(int i) noexcept : n(i) {}
      constexpr explicit Pinned(Pinned const &o) noexcept : n(o.n) {}
      constexpr Pinned(Pinned &&) noexcept = default;
    };
    using T1 = std::tuple<int>;
    using InT = fn::expected<fn::copack_for<T1, B>, fn::copack<E0>>;
    constexpr auto run = [] {
      fn::expected<Pinned, fn::copack<E0>> result{std::in_place, 3};
      int elements = 0;
      int whole = 0;
      auto const fnR = fn::overload{[&](int) noexcept -> fn::expected<Pinned, fn::copack<E0>> & {
                                      ++elements;
                                      return result;
                                    },
                                    [&](T1) noexcept -> fn::expected<long, fn::copack<E0>> {
                                      ++whole;
                                      return 91L;
                                    },
                                    [](B) noexcept -> fn::expected<long, fn::copack<E0>> { return 2L; }};
      auto const which = fn::overload{[](Pinned const &p) { return p.n; }, [](long) { return -2; }};
      InT v{fn::copack_for<T1, B>{T1{3}}};
      static_assert(noexcept(v.and_then(fnR)));
      static_assert(noexcept(v | fn::and_then(fnR)));
      return v.and_then(fnR).value().apply(which) == 3 && (v | fn::and_then(fnR)).value().apply(which) == 3
             && elements == 2 && whole == 0;
    };
    CHECK(run());
    static_assert(run());
  }

  SECTION("a plain grade lifts into its singular copack")
  {
    // the convergent path: the callback's error side spells copack<E> over a plain-E self
    using InL = fn::expected<fn::copack_for<A, B>, E0>;
    constexpr auto fnLift = fn::overload{[](A) { return fn::expected<X, fn::copack<E0>>{X{}}; },
                                         [](B) { return fn::expected<X, fn::copack<E0>>{X{}}; }};
    auto r = InL{fn::copack_for<A, B>{A{}}}.and_then(fnLift);
    static_assert(std::is_same_v<decltype(r), fn::expected<X, fn::copack<E0>>>);
    CHECK(r.value() == X{});
    // ... and the heterogeneous path: one branch grades, the plain branches lift with it - the
    // copack spelling wins, so grading never silently drops
    constexpr auto fnMix = fn::overload{[](A) { return fn::expected<X, E0>{X{}}; },
                                        [](B) { return fn::expected<Y, fn::copack<E0>>{Y{}}; }};
    auto m = InL{fn::copack_for<A, B>{B{}}}.and_then(fnMix);
    static_assert(std::is_same_v<decltype(m), fn::expected<fn::copack_for<X, Y>, fn::copack<E0>>>);
    CHECK(m.value() == fn::copack_for<X, Y>{Y{}});
    auto e = InL{fn::unexpect, E0{}}.and_then(fnMix);
    CHECK(e.error() == fn::copack<E0>{E0{}});
    // a DIFFERENT plain error still refuses - the lift is the singular copack of self's own grade
    constexpr auto fnBad = fn::overload{[](A) { return fn::expected<X, E0>{X{}}; },
                                        [](B) { return fn::expected<Y, fn::copack<E1>>{Y{}}; }};
    static_assert(not canM(InL{fn::copack_for<A, B>{A{}}}, fnBad));

    // the piped spelling and the concept agree with the member
    auto p = InL{fn::copack_for<A, B>{B{}}} | fn::and_then(fnMix);
    static_assert(std::is_same_v<decltype(p), fn::expected<fn::copack_for<X, Y>, fn::copack<E0>>>);
    CHECK(p.value() == fn::copack_for<X, Y>{Y{}});
    static_assert(fn::applicable_and_then<decltype(fnMix), InL>);
    static_assert(fn::applicable_and_then<decltype(fnLift), InL>);
    static_assert(not fn::applicable_and_then<decltype(fnBad), InL>);
  }

  SECTION("an rvalue owner gives and does not lend")
  {
    struct Err final {};
    using J = fn::just<int>;
    using JR = fn::just<int &>;
    constexpr auto fnJust = [](int const &i) { return fn::just<int const &>{i}; };
    constexpr auto fnChoice = [](int const &i) { return fn::choice<int const &>{i}; };
    constexpr auto fnOpt = [](int const &i) { return fn::optional<int const &>{i}; };
    constexpr auto fnExp
        = [](int const &i) { return fn::expected<fn::copack<int const &>, Err>{fn::copack<int const &>{i}}; };
    constexpr auto fnOwned = [](int const &i) { return fn::just<int>{i}; };

    // a result holding a reference: bound from an lvalue ...
    static_assert(fn::applicable_and_then<decltype(fnJust), J &>);
    static_assert(fn::applicable_and_then<decltype(fnJust), J const &>);
    static_assert(fn::applicable_and_then<decltype(fnChoice), J &>);
    static_assert(fn::applicable_and_then_across<decltype(fnOpt), J &>);
    static_assert(fn::applicable_and_then_across<decltype(fnExp), J const &>);
    // ... and refused from an rvalue, whose payload expires with the call
    static_assert(not fn::applicable_and_then<decltype(fnJust), J>);
    static_assert(not fn::applicable_and_then<decltype(fnJust), J const>);
    static_assert(not fn::applicable_and_then<decltype(fnChoice), J>);
    static_assert(not fn::applicable_and_then_across<decltype(fnJust), J>);
    static_assert(not fn::applicable_and_then_across<decltype(fnOpt), J>);
    static_assert(not fn::applicable_and_then_across<decltype(fnOpt), J const>);
    static_assert(not fn::applicable_and_then_across<decltype(fnExp), J>);
    // a carrier of a reference owns nothing, so it lends in every category
    static_assert(fn::applicable_and_then<decltype(fnJust), JR>);
    static_assert(fn::applicable_and_then<decltype(fnJust), JR const>);
    static_assert(fn::applicable_and_then_across<decltype(fnOpt), JR>);
    // an owned result is given
    static_assert(fn::applicable_and_then<decltype(fnOwned), J>);
    // the elements of a pack are seen through, as the alternatives of a copack are ...
    constexpr auto fnElem = [](int const &i) { return fn::just<fn::pack<int const &>>{fn::as_pack<int const &>(i)}; };
    static_assert(fn::applicable_and_then<decltype(fnElem), J &>);
    static_assert(not fn::applicable_and_then<decltype(fnElem), J>);
    // ... and a carrier held as a payload is an opaque value: what it lends is not seen
    constexpr auto fnNested
        = [](int const &i) { return fn::just<fn::optional<int const &>>{fn::optional<int const &>{i}}; };
    static_assert(fn::applicable_and_then<decltype(fnNested), J>);

    // a choice asks each alternative: an owned one of an rvalue choice expires, a reference one
    // does not
    using C = fn::choice<int>;
    using CM = fn::choice_for<int &, long>;
    constexpr auto fnLent = fn::overload{[](int &i) { return fn::just<int &>{i}; }, //
                                         [](long const &l) { return fn::just<long>{l}; }};
    constexpr auto fnBoth = fn::overload{[](int &i) { return fn::just<int const &>{i}; }, //
                                         [](long const &l) { return fn::just<long const &>{l}; }};
    static_assert(fn::applicable_and_then<decltype(fnJust), C &>);
    static_assert(fn::applicable_and_then<decltype(fnJust), C const &>);
    static_assert(not fn::applicable_and_then<decltype(fnJust), C>);
    static_assert(not fn::applicable_and_then<decltype(fnJust), C const>);
    static_assert(fn::applicable_and_then_across<decltype(fnOpt), C &>);
    static_assert(not fn::applicable_and_then_across<decltype(fnOpt), C>);
    static_assert(fn::applicable_and_then<decltype(fnOwned), C>);
    static_assert(std::is_same_v<decltype(std::declval<CM>() | fn::and_then(fnLent)), fn::choice_for<int &, long>>);
    static_assert(std::is_same_v<decltype(std::declval<CM>().and_then(fnLent)), fn::choice_for<int &, long>>);
    static_assert(fn::applicable_and_then<decltype(fnBoth), CM &>);
    static_assert(not fn::applicable_and_then<decltype(fnBoth), CM>);

    C c{1};
    CHECK(&c.and_then(fnJust).value() == c.get_ptr<int>());
    CHECK(&std::as_const(c).and_then(fnJust).value() == c.get_ptr<int>());
    static_assert([] {
      C c{1};
      return &c.and_then([](int const &i) { return fn::just<int const &>{i}; }).value() == c.get_ptr<int>();
    }());

    J j{1};
    auto r1 = j | fn::and_then(fnOpt);
    static_assert(std::is_same_v<decltype(r1), fn::optional<int const &>>);
    CHECK(&r1.value() == &j.value());
    static_assert([] {
      J j{1};
      return &(j | fn::and_then([](int const &i) { return fn::optional<int const &>{i}; })).value() == &j.value();
    }());
  }

  SECTION("the functor answers over an identity input")
  {
    // the cluster arm's probe must not claim the member's join, nor assert on what neither owns
    static_assert(not fn::applicable_and_then_across<decltype(fnJoin), InB>);
    constexpr auto fnRaw = fn::overload{[](A) { return 1; }, [](B) { return 2L; }};
    static_assert(not fn::applicable_and_then_across<decltype(fnRaw), InB>);
    static_assert(not canM(InB{fn::copack_for<A, B>{A{}}}, fnRaw));
    static_assert(not canP(InB{fn::copack_for<A, B>{A{}}}, fnRaw));
    static_assert(canP(InB{fn::copack_for<A, B>{A{}}}, fnJoin)); // converse
    // ... nor on branches convergent only after stripping cv/ref - select compares exact types
    constexpr auto fnRef = fn::overload{[](A) -> X & {
                                          static X x{};
                                          return x;
                                        },
                                        [](B) { return X{}; }};
    static_assert(not fn::applicable_and_then_across<decltype(fnRef), InB>);
    static_assert(not canP(InB{fn::copack_for<A, B>{A{}}}, fnRef));
    SUCCEED();
  }
  SECTION("an rvalue owner gives and does not lend")
  {
    struct Err final {};
    using P = fn::expected<int, Err>;
    using C = fn::expected<fn::copack<int>, Err>;
    using CR = fn::expected<fn::copack<int &>, Err>;
    using G = fn::expected<int, fn::copack<Err>>;
    using I = fn::expected<int, fn::copack<>>;
    using R = fn::expected<fn::copack<int const &>, Err>;
    using RG = fn::expected<int, fn::copack_for<Err, int const &>>;
    constexpr auto fnAlt = [](int const &i) { return R{fn::copack<int const &>{i}}; };
    constexpr auto fnErr = [](int const &i) { return RG{fn::unexpect, fn::copack_for<Err, int const &>{i}}; };
    constexpr auto fnOpt = [](int const &i) { return fn::optional<int const &>{i}; };
    constexpr auto fnJust = [](int const &i) { return fn::just<int const &>{i}; };
    constexpr auto fnOwned = [](int const &i) { return fn::expected<long, Err>{i}; };

    // a result holding a reference, on either side: bound from an lvalue ...
    static_assert(fn::applicable_and_then<decltype(fnAlt), P &>);
    static_assert(fn::applicable_and_then<decltype(fnAlt), P const &>);
    static_assert(fn::applicable_and_then<decltype(fnAlt), C &>);
    static_assert(fn::applicable_and_then<decltype(fnErr), G &>);
    static_assert(fn::applicable_and_then_across<decltype(fnOpt), I &>);
    static_assert(fn::applicable_and_then_across<decltype(fnJust), I const &>);
    // ... and refused from an rvalue, whose value expires with the call
    static_assert(not fn::applicable_and_then<decltype(fnAlt), P>);
    static_assert(not fn::applicable_and_then<decltype(fnAlt), P const>);
    static_assert(not fn::applicable_and_then<decltype(fnAlt), C>);
    static_assert(not fn::applicable_and_then<decltype(fnErr), G>);
    static_assert(not fn::applicable_and_then_across<decltype(fnOpt), I>);
    static_assert(not fn::applicable_and_then_across<decltype(fnJust), I>);
    // a reference alternative does not expire with the carrier; an owned result is given
    static_assert(fn::applicable_and_then<decltype(fnAlt), CR>);
    static_assert(fn::applicable_and_then<decltype(fnOwned), P>);

    P p{1};
    auto r = p | fn::and_then(fnAlt);
    static_assert(std::is_same_v<decltype(r), R>);
    CHECK(r.value().get_ptr<int const &>() == &p.value());
    CHECK(p.and_then(fnAlt).value().get_ptr<int const &>() == &p.value());
    G g{1};
    CHECK(g.and_then(fnErr).error().get_ptr<int const &>() == &g.value());
    static_assert([] {
      P p{1};
      return p.and_then([](int const &i) { return R{fn::copack<int const &>{i}}; }).value().get_ptr<int const &>()
             == &p.value();
    }());
  }
}

TEST_CASE("and_then joins heterogeneous optional branches", "[and_then][optional][copack]")
{
  struct A final {
    bool operator==(A const &) const = default;
  };
  struct B final {
    bool operator==(B const &) const = default;
  };
  struct X final {
    bool operator==(X const &) const = default;
  };
  struct Y final {
    bool operator==(Y const &) const = default;
  };
  using In = fn::optional<fn::copack_for<A, B>>;
  constexpr auto fnJoin = fn::overload{[](A) { return fn::optional<X>{X{}}; }, //
                                       [](B) { return fn::optional<Y>{Y{}}; }};
  constexpr auto canM = [](auto &&v, auto &&fn) { return requires { FWD(v).and_then(FWD(fn)); }; };

  SECTION("the values join; nullopt passes through as the joined type")
  {
    auto r = In{fn::copack_for<A, B>{B{}}}.and_then(fnJoin);
    static_assert(std::is_same_v<decltype(r), fn::optional<fn::copack_for<X, Y>>>);
    CHECK(r.value() == fn::copack_for<X, Y>{Y{}});
    auto n = In{std::nullopt}.and_then(fnJoin);
    static_assert(std::is_same_v<decltype(n), fn::optional<fn::copack_for<X, Y>>>);
    CHECK(not n.has_value());
    // named source: VS 2022 misreads a mid-expression prvalue's empty-class union member
    constexpr In ca{fn::copack_for<A, B>{A{}}};
    static_assert(ca.and_then(fnJoin).value() == fn::copack_for<X, Y>{X{}});

    // the piped spelling agrees
    auto p = In{fn::copack_for<A, B>{A{}}} | fn::and_then(fnJoin);
    static_assert(std::is_same_v<decltype(p), fn::optional<fn::copack_for<X, Y>>>);
    CHECK(p.value() == fn::copack_for<X, Y>{X{}});
  }

  SECTION("convergent branches keep their exact type")
  {
    constexpr auto fnConv = fn::overload{[](A) { return fn::optional<X>{X{}}; }, //
                                         [](B) { return fn::optional<X>{X{}}; }};
    auto r = In{fn::copack_for<A, B>{A{}}}.and_then(fnConv);
    static_assert(std::is_same_v<decltype(r), fn::optional<X>>);
    CHECK(r.value() == X{});

    // branches convergent only after stripping cv/ref engage the join to the common type
    // (no constexpr twin - the reference-returning branch needs static storage, barred in
    // constant evaluation until C++23)
    constexpr auto fnRefConv = fn::overload{[](A) -> fn::optional<X> & {
                                              static fn::optional<X> o{X{}};
                                              return o;
                                            },
                                            [](B) { return fn::optional<X>{X{}}; }};
    auto rr = In{fn::copack_for<A, B>{A{}}}.and_then(fnRefConv);
    static_assert(std::is_same_v<decltype(rr), fn::optional<X>>);
    CHECK(rr.value() == X{});
  }

  SECTION("a reference branch joins as a reference alternative")
  {
    constexpr auto fnRef = [](X &x) {
      return fn::overload{[&x](A) { return fn::optional<X &>{x}; }, [](B) { return fn::optional<Y>{Y{}}; }};
    };
    X x{};
    // a named source: a result holding a reference is bound from an lvalue owner only
    In in{fn::copack_for<A, B>{A{}}};
    auto r = in.and_then(fnRef(x));
    static_assert(std::is_same_v<decltype(r), fn::optional<fn::copack_for<X &, Y>>>);
    CHECK(r.value().get_ptr<X &>() == &x);
    auto p = in | fn::and_then(fnRef(x));
    static_assert(std::is_same_v<decltype(p), fn::optional<fn::copack_for<X &, Y>>>);
    CHECK(p.value().get_ptr<X &>() == &x);
    static_assert([fnRef] {
      X x{};
      In const in{fn::copack_for<A, B>{A{}}};
      return in.and_then(fnRef(x)).value().get_ptr<X &>() == &x;
    }());
  }

  SECTION("constraints and noexcept")
  {
    // a mixed optional-and-expected set answers, not errors
    constexpr auto fnMixed
        = fn::overload{[](A) { return fn::optional<X>{X{}}; }, [](B) { return fn::expected<Y, fn::copack<>>{Y{}}; }};
    static_assert(not canM(In{fn::copack_for<A, B>{A{}}}, fnMixed));
    static_assert(canM(In{fn::copack_for<A, B>{A{}}}, fnJoin)); // converse
    static_assert(fn::applicable_and_then<decltype(fnJoin), In>);
    static_assert(not fn::applicable_and_then<decltype(fnMixed), In>);
    In v{fn::copack_for<A, B>{A{}}};
    constexpr auto fnNothrow = fn::overload{[](A) noexcept { return fn::optional<X>{X{}}; },
                                            [](B) noexcept { return fn::optional<Y>{Y{}}; }};
    static_assert(noexcept(v.and_then(fnNothrow)));
    constexpr auto fnThrows
        = fn::overload{[](A) { return fn::optional<X>{X{}}; }, [](B) noexcept { return fn::optional<Y>{Y{}}; }};
    static_assert(not noexcept(v.and_then(fnThrows)));
    // the widening arms weigh in here too
    struct ThrowingMove final {
      ThrowingMove() = default;
      ThrowingMove(ThrowingMove &&) noexcept(false) {}
      bool operator==(ThrowingMove const &) const = default;
    };
    constexpr auto fnThrowingArm = fn::overload{[](A) noexcept { return fn::optional<ThrowingMove>{std::in_place}; },
                                                [](B) noexcept { return fn::optional<Y>{Y{}}; }};
    static_assert(not noexcept(v.and_then(fnThrowingArm)));
    SUCCEED();
  }

  SECTION("exceptions")
  {
    struct Boom final {
      int fuse; // the fuse-th relocation throws
      constexpr explicit Boom(int f) noexcept : fuse(f) {}
      constexpr Boom(Boom &&o) noexcept(false) : fuse(o.fuse - 1)
      {
        if (fuse == 0)
          throw 0;
      }
    };
    struct S final {
      int v;
      constexpr explicit S(int x) noexcept : v(x) {}
      constexpr S(S const &) noexcept = default;
      constexpr S(S &&o) noexcept : v(std::exchange(o.v, -1)) {}
      constexpr bool operator==(S const &) const = default;
    };
    constexpr auto fnBoom = fn::overload{[](S const &) { return fn::optional<Boom>{Boom{2}}; }, //
                                         [](B) { return fn::optional<Y>{Y{}}; }};
    fn::optional<fn::copack_for<S, B>> self{fn::copack_for<S, B>{S{7}}};
    CHECK_THROWS_AS(self.and_then(fnBoom), int);
    CHECK(self.value() == fn::copack_for<S, B>{S{7}}); // not moved from, not modified

    constexpr auto fnSafe = fn::overload{[](A) { return fn::optional<Boom>{Boom{99}}; }, //
                                         [](B) { return fn::optional<Y>{Y{}}; }};
    auto r = In{fn::copack_for<A, B>{A{}}}.and_then(fnSafe);
    CHECK(r.value().has_value(std::in_place_type<Boom>));
    // named source: VS 2022 misreads a mid-expression prvalue's empty-class union member
    constexpr In cs{fn::copack_for<A, B>{A{}}};
    static_assert(cs.and_then(fnSafe).value().has_value(std::in_place_type<Boom>));
  }
  SECTION("an rvalue owner gives and does not lend")
  {
    using O = fn::optional<fn::copack<int>>;
    using OR = fn::optional<fn::copack<int &>>;
    constexpr auto fnRef = [](int const &i) { return fn::optional<int const &>{i}; };
    constexpr auto fnAlt
        = [](int const &i) { return fn::optional<fn::copack<int const &>>{fn::copack<int const &>{i}}; };
    constexpr auto fnOwned = [](int const &i) { return fn::optional<int>{i}; };

    // over a copack, a result holding a reference is bound from an lvalue ...
    static_assert(fn::applicable_and_then<decltype(fnRef), O &>);
    static_assert(fn::applicable_and_then<decltype(fnRef), O const &>);
    static_assert(fn::applicable_and_then<decltype(fnAlt), O &>);
    // ... and refused from an rvalue, whose alternative expires with the call
    static_assert(not fn::applicable_and_then<decltype(fnRef), O>);
    static_assert(not fn::applicable_and_then<decltype(fnRef), O const>);
    static_assert(not fn::applicable_and_then<decltype(fnAlt), O>);
    // a reference alternative does not expire with the carrier; an owned result is given
    static_assert(fn::applicable_and_then<decltype(fnRef), OR>);
    static_assert(fn::applicable_and_then<decltype(fnOwned), O>);
    // a plain value follows std::optional, which keeps the reference
    static_assert(fn::applicable_and_then<decltype(fnRef), fn::optional<int>>);

    O o{fn::copack<int>{1}};
    auto r = o | fn::and_then(fnRef);
    static_assert(std::is_same_v<decltype(r), fn::optional<int const &>>);
    CHECK(&r.value() == o.value().get_ptr<int>());
    CHECK(&o.and_then(fnRef).value() == o.value().get_ptr<int>());
    static_assert([] {
      O o{fn::copack<int>{1}};
      return &o.and_then([](int const &i) { return fn::optional<int const &>{i}; }).value() == o.value().get_ptr<int>();
    }());
  }
}

TEST_CASE("and_then tuple-like payload", "[and_then][expected][optional][tuple]")
{
  // a lone tuple-like payload exposes its elements to the callback, member and functor alike
  struct Error final {
    bool operator==(Error const &) const = default;
  };
  using T = std::tuple<int, int>;
  constexpr auto fnAdd = [](int a, int b) noexcept { return fn::expected<int, Error>{a + b}; };

  fn::expected<T, Error> e{std::in_place, 20, 22};
  CHECK(e.and_then(fnAdd).value() == 42);
  CHECK((e | fn::and_then(fnAdd)).value() == 42);
  constexpr auto fnOpt = [](int a, int b) noexcept { return fn::optional<int>{a + b}; };
  fn::optional<T> o{std::in_place, 20, 22};
  CHECK(o.and_then(fnOpt).value() == 42);
  CHECK((o | fn::and_then(fnOpt)).value() == 42);

  SECTION("constexpr")
  {
    static_assert(fn::expected<T, Error>{std::in_place, 20, 22}.and_then(fnAdd).value() == 42);
    static_assert((fn::optional<T>{std::in_place, 20, 22} | fn::and_then(fnOpt)).value() == 42);
    SUCCEED();
  }
}

TEST_CASE("and_then over an uninhabited value side", "[and_then][expected][optional][copack]")
{
  // The mirror of transform's case: a copack<> value can never be constructed, so there is nothing
  // to bind - the callback is neither invoked nor instantiated, and the verb delegates to the
  // member, which is the identity there. applicable_and_then keeps answering false.
  using E = fn::expected<fn::copack<>, int>;
  using O = fn::optional<fn::copack<>>;
  constexpr Poison poison{};

  SECTION("expected: always the error, carried through unchanged")
  {
    E e{fn::unexpect, 7};
    auto r = e | fn::and_then(poison);
    static_assert(std::is_same_v<decltype(r), E>);
    CHECK(r.error() == 7);
    CHECK((std::as_const(e) | fn::and_then(poison)).error() == 7);
    CHECK((std::move(e) | fn::and_then(poison)).error() == 7);
  }

  SECTION("optional: never engaged")
  {
    O o{};
    auto r = o | fn::and_then(poison);
    static_assert(std::is_same_v<decltype(r), O>);
    CHECK(not r.has_value());
    CHECK(not(std::as_const(o) | fn::and_then(poison)).has_value());
    CHECK(not(std::move(o) | fn::and_then(poison)).has_value());
  }

  SECTION("noexcept weighs the pass-through, the only relocation left")
  {
    struct Throwing final {
      Throwing() = default;
      Throwing(Throwing const &) {} // and hence no move constructor either
    };
    static_assert(noexcept(std::declval<E &&>() | fn::and_then(poison)));
    static_assert(noexcept(std::declval<O &&>() | fn::and_then(poison)));
    static_assert(not noexcept(std::declval<fn::expected<fn::copack<>, Throwing> &&>() | fn::and_then(poison)));
    SUCCEED();
  }

  SECTION("constexpr")
  {
    // named source: VS 2022 misreads a mid-expression prvalue's empty-class union member
    constexpr E ce{fn::unexpect, 7};
    constexpr O co{};
    static_assert((ce | fn::and_then(Poison{})).error() == 7);
    static_assert(not(co | fn::and_then(Poison{})).has_value());
    SUCCEED();
  }
}

namespace fn {
namespace {
struct Error {};
struct Xerror final : Error {};
struct Value final {};

template <typename T> constexpr auto fn_int = [](int) -> T { throw 0; };
template <typename T> constexpr auto fn_generic = [](auto &&...) -> T { throw 0; };
template <typename T> constexpr auto fn_int_lvalue = [](int &) -> T { throw 0; };
template <typename T> [[maybe_unused]] constexpr auto fn_int_const_lvalue = [](int const &) -> T { throw 0; };
template <typename T> constexpr auto fn_int_rvalue = [](int &&) -> T { throw 0; };
template <typename T> [[maybe_unused]] constexpr auto fn_int_const_rvalue = [](int const &&) -> T { throw 0; };

} // namespace

// clang-format off
static_assert(applicable_and_then<decltype(fn_int<expected<Value, Error>>), expected<int, Error>>);
static_assert(applicable_and_then<decltype(fn_int<expected<void, Error>>), expected<int, Error>>);
static_assert(not applicable_and_then<decltype(fn_int<expected<int, Xerror>>), expected<int, Error>>);           // different error_type
static_assert(not applicable_and_then<decltype(fn_int<expected<int, Error>>), expected<Value, Error>>);          // wrong parameter type
static_assert(applicable_and_then<decltype(fn_generic<expected<int, Error>>), expected<Value, Error>>);
static_assert(not applicable_and_then<decltype(fn_generic<expected<int, Xerror>>), expected<Value, Error>>);     // different error_type
static_assert(applicable_and_then<decltype(fn_generic<expected<int, Error>>), expected<void, Error>>);
static_assert(applicable_and_then<decltype(fn_generic<expected<void, Error>>), expected<void, Error>>);
static_assert(applicable_and_then<decltype(fn_generic<expected<Value, Error>>), expected<void, Error>>);
static_assert(not applicable_and_then<decltype(fn_generic<expected<int, Xerror>>), expected<void, Error>>);      // different error_type
static_assert(not applicable_and_then<decltype(fn_generic<expected<void, Xerror>>), expected<void, Error>>);     // different error_type
static_assert(not applicable_and_then<decltype(fn_generic<expected<int, Error>>), optional<Value>>);             // mixed optional and expected
static_assert(not applicable_and_then<decltype(fn_generic<expected<int, Xerror>>), optional<int>>);              // mixed optional and expected
static_assert(not applicable_and_then<decltype(fn_generic<optional<int>>), expected<Value, Error>>);             // mixed optional and expected
static_assert(applicable_and_then<decltype(fn_generic<optional<int>>), optional<Value>>);
static_assert(applicable_and_then<decltype(fn_generic<optional<Value>>), optional<int>>);
static_assert(not applicable_and_then<decltype(fn_int_lvalue<expected<Value, Error>>), expected<int, Error>>);   // cannot bind temporary to lvalue
static_assert(applicable_and_then<decltype(fn_int_lvalue<expected<Value, Error>>), expected<int, Error> &>);
static_assert(applicable_and_then<decltype(fn_int_rvalue<expected<Value, Error>>), expected<int, Error>>);
static_assert(not applicable_and_then<decltype(fn_int_rvalue<expected<Value, Error>>), expected<int, Error> &>); // cannot bind lvalue to rvalue-ref

// A copack error type grades the monad: the callback may then return an expected with a DIFFERENT error,
// which the operation widens into the copack. Without one, the error types must match exactly - the two
// disjuncts above and below are what tell those cases apart.
static_assert(applicable_and_then<decltype(fn_int<expected<Value, copack<Error>>>), expected<int, copack<Error>>>);
static_assert(applicable_and_then<decltype(fn_int<expected<Value, Xerror>>), expected<int, copack<Error>>>);         // widens the error
static_assert(applicable_and_then<decltype(fn_int<expected<Value, Error>>), expected<int, copack<Error, Xerror>>>);  // already covered by the copack
static_assert(not applicable_and_then<decltype(fn_int<expected<Value, Xerror>>), expected<int, Error>>);          // no copack: error must match
static_assert(applicable_and_then<decltype(fn_generic<expected<Value, Xerror>>), expected<void, copack<Error>>>);    // ... and the same for void
static_assert(not applicable_and_then<decltype(fn_generic<expected<Value, Xerror>>), expected<void, Error>>);

// choice - the concept's remaining disjunct
static_assert(applicable_and_then<decltype(fn_generic<choice<int>>), choice<int>>);
static_assert(applicable_and_then<decltype(fn_generic<choice<Value>>), choice<int>>);                            // may change the type
static_assert(not applicable_and_then<decltype(fn_generic<optional<int>>), choice<int>>);                        // must stay a choice
static_assert(not applicable_and_then<decltype(fn_generic<expected<int, Error>>), choice<int>>);
static_assert(not applicable_and_then<decltype(fn_generic<choice<int>>), optional<int>>);                        // mixed choice and optional
static_assert(not applicable_and_then<decltype(fn_int_lvalue<choice<int>>), choice<int>>);                       // cannot bind temporary to lvalue
static_assert(applicable_and_then<decltype(fn_int_lvalue<choice<int>>), choice<int> &>);

// An uninhabited value side has nothing to bind, so the concept answers false where the inhabited rows
// above answer true: applicability is a property of the callback, and a vacuous bind consults none.
// The verb still applies - its own arm admits the operand - which is what monadic_invocable answers.
static_assert(not applicable_and_then<decltype(fn_generic<expected<int, Error>>), expected<copack<>, Error>>);
static_assert(not applicable_and_then<decltype(fn_generic<optional<int>>), optional<copack<>>>);
static_assert(monadic_invocable<and_then_t, expected<copack<>, Error>, decltype(fn_generic<expected<int, Error>>)>);
static_assert(monadic_invocable<and_then_t, optional<copack<>>, decltype(fn_generic<optional<int>>)>);
// clang-format on
} // namespace fn
