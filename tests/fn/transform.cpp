// Copyright (c) 2024 Bronek Kozicki, Alex Kremer
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include "util/refusing.hpp"
#include "util/static_check.hpp"

#include <fn/functor.hpp>
#include <fn/transform.hpp>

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

struct Xint final {
  int value;

  auto fn() const & -> int { return value + 1; }
};

// Instantiating this callable for any argument is a dependent hard error: a verb that compiles
// while receiving it provably never instantiates its callback.
struct Poison final {
  template <typename T> constexpr void operator()(T &&) const { static_assert(sizeof(T) == 0); }
};
} // namespace

TEST_CASE("transform", "[transform][expected][expected_value][pack]")
{
  using namespace fn;

  using operand_t = fn::expected<int, Error>;
  using is = monadic_static_check<transform_t, operand_t>;

  constexpr auto fnValue = [](int i) -> int { return i + 1; };
  constexpr auto wrong = [](int) -> int { throw 0; };
  constexpr auto fnXabs = [](int i) -> Xint { return {std::abs(8 - i)}; };

  static_assert(is::invocable_with_any(fnValue));
  static_assert(is::invocable_with_any([](auto...) -> int { throw 0; }));                    // allow generic call
  static_assert(is::invocable_with_any([](int) -> int { throw 0; }));                        // allow copy
  static_assert(is::invocable_with_any([](unsigned) -> int { throw 0; }));                   // allow conversion
  static_assert(is::invocable_with_any([](int const &) -> int { throw 0; }));                // binds to const ref
  static_assert(is::applicable<lvalue>([](int &) -> int { throw 0; }));                      // binds to lvalue
  static_assert(is::applicable<rvalue, prvalue>([](int &&) -> int { throw 0; }));            // can move
  static_assert(is::applicable<rvalue, crvalue>([](int const &&) -> int { throw 0; }));      // binds to const rvalue
  static_assert(is::not_invocable<clvalue, crvalue, cvalue>([](int &) -> int { throw 0; })); // cannot remove const
  static_assert(is::not_invocable<rvalue>([](int &) -> int { throw 0; }));                   // disallow bind
  static_assert(is::not_invocable<lvalue, clvalue, crvalue, cvalue>([](int &&) -> int { throw 0; })); // cannot move
  static_assert(is::not_invocable_with_any([](std::string) -> int { throw 0; }));                     // bad type
  static_assert(is::not_invocable_with_any([]() -> int { throw 0; }));                                // bad arity
  static_assert(is::not_invocable_with_any([](int, int) -> int { throw 0; }));                        // bad arity

  SECTION("lvalue")
  {
    SECTION("value")
    {
      operand_t a{std::in_place, 12};
      using T = decltype(a | transform(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((a | transform(fnValue)).value() == 13);

      SECTION("change type")
      {
        using T = decltype(a | transform(fnXabs));
        static_assert(std::is_same_v<T, fn::expected<Xint, Error>>);
        REQUIRE((a | transform(fnXabs)).value().value == 4);
      }
    }
    SECTION("error")
    {
      operand_t a{::fn::unexpect, "Not good"};
      using T = decltype(a | transform(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((a //
               | transform(wrong))
                  .error()
                  .what
              == "Not good");
    }
    SECTION("member function")
    {
      using operand_t = fn::expected<Xint, Error>;
      operand_t a{std::in_place, Xint{12}};
      using T = decltype(a | transform(&Xint::fn));
      static_assert(std::is_same_v<T, fn::expected<int, Error>>);
      REQUIRE((a | transform(&Xint::fn)).value() == 13);
    }
  }

  SECTION("pack")
  {
    using operand_t = fn::expected<fn::pack<int, double>, Error>;
    operand_t a{std::in_place, fn::pack{84, 0.5}};
    constexpr auto fnPack = [](int i, double d) constexpr -> int { return i * d; };
    using T = decltype(a | transform(fnPack));
    static_assert(std::is_same_v<T, fn::expected<int, Error>>);
    SECTION("value") { REQUIRE((a | transform(fnPack)).value() == 42); }

    SECTION("error")
    {
      constexpr auto wrong = [](auto...) -> int { throw 0; };
      REQUIRE((operand_t{::fn::unexpect, "Not good"} | transform(wrong)).error().what == "Not good");
    }
  }

  SECTION("rvalue")
  {
    SECTION("value")
    {
      using T = decltype(operand_t{std::in_place, 12} | transform(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((operand_t{std::in_place, 12} | transform(fnValue)).value() == 13);

      SECTION("change type")
      {
        using T = decltype(operand_t{std::in_place, 12} | transform(fnXabs));
        static_assert(std::is_same_v<T, fn::expected<Xint, Error>>);
        REQUIRE((operand_t{std::in_place, 12} | transform(fnXabs)).value().value == 4);
      }
    }
    SECTION("error")
    {
      using T = decltype(operand_t{::fn::unexpect, "Not good"} | transform(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((operand_t{::fn::unexpect, "Not good"} //
               | transform(wrong))
                  .error()
                  .what
              == "Not good");
    }
    SECTION("member function")
    {
      using operand_t = fn::expected<Xint, Error>;
      using T = decltype(operand_t{std::in_place, Xint{12}} | transform(&Xint::fn));
      static_assert(std::is_same_v<T, fn::expected<int, Error>>);
      REQUIRE((operand_t{std::in_place, Xint{12}} | transform(&Xint::fn)).value() == 13);
    }
  }

  SECTION("constexpr")
  {
    enum class Error { ThresholdExceeded, SomethingElse };
    using T = fn::expected<int, Error>;

    SECTION("same value type")
    {
      constexpr auto fn = [](int i) constexpr noexcept -> int {
        if (i < 2)
          return i + 1;
        return i;
      };
      constexpr auto r1 = T{0} | fn::transform(fn);
      static_assert(r1.value() == 1);
      constexpr auto r2 = r1 | fn::transform(fn) | fn::transform(fn) | fn::transform(fn);
      static_assert(r2.value() == 2);
      constexpr auto r3 = T{::fn::unexpect, Error::SomethingElse} | fn::transform(fn);
      static_assert(r3.error() == Error::SomethingElse);

      SUCCEED();
    }

    SECTION("different value type")
    {
      constexpr auto fn = [](int i) constexpr noexcept -> bool { return (i == 1); };
      constexpr auto r1 = T{1} | fn::transform(fn);
      static_assert(std::is_same_v<decltype(r1), fn::expected<bool, Error> const>);
      static_assert(r1.value() == true);
      constexpr auto r2 = T{0} | fn::transform(fn);
      static_assert(r2.value() == false);
      constexpr auto r3 = T{2} | fn::transform(fn);
      static_assert(r3.value() == false);
      constexpr auto r4 = T{::fn::unexpect, Error::SomethingElse} | fn::transform(fn);
      static_assert(r4.error() == Error::SomethingElse);

      SUCCEED();
    }

    SECTION("copack")
    {
      using T = fn::expected<fn::copack_for<Xint, int>, Error>;

      SECTION("same value type")
      {
        constexpr auto fn
            = fn::overload{[](int i) constexpr noexcept -> fn::copack_for<Xint, int> {
                             if (i < 3)
                               return {i + 1};
                             return i;
                           },
                           [](Xint v) constexpr noexcept -> fn::copack_for<Xint, int> { return v.value; }};
        constexpr auto r1 = T{0} | fn::transform(fn);
        static_assert(std::is_same_v<decltype(r1), fn::expected<fn::copack_for<Xint, int>, Error> const>);
        static_assert(r1.value() == fn::copack{1});
        constexpr auto r2 = r1 | fn::transform(fn) | fn::transform(fn) | fn::transform(fn);
        static_assert(r2.value() == fn::copack{3});
        constexpr auto r3 = T{Xint{4}} | fn::transform(fn);
        static_assert(r3.value() == fn::copack{4});
        constexpr auto r4 = T{::fn::unexpect, Error::SomethingElse} | fn::transform(fn);
        static_assert(r4.error() == Error::SomethingElse);

        SUCCEED();
      }

      SECTION("different value type")
      {
        constexpr auto fn = fn::overload{[](int i) constexpr noexcept -> bool { return i == 1; },
                                         [](Xint v) constexpr noexcept -> int { return v.value; }};
        constexpr auto r1 = T{1} | fn::transform(fn);
        static_assert(std::is_same_v<decltype(r1), fn::expected<fn::copack<bool, int>, Error> const>);
        static_assert(r1.value() == fn::copack{true});
        constexpr auto r2 = T{0} | fn::transform(fn);
        static_assert(r2.value() == fn::copack{false});
        constexpr auto r3 = T{Xint{3}} | fn::transform(fn);
        static_assert(r3.value() == fn::copack{3});
        constexpr auto r4 = T{::fn::unexpect, Error::SomethingElse} | fn::transform(fn);
        static_assert(r4.error() == Error::SomethingElse);

        SUCCEED();
      }
    }
  }
}

TEST_CASE("transform noexcept", "[transform][expected][expected_value][noexcept]")
{
  using namespace fn;

  using operand_t = fn::expected<int, Error>;

  constexpr auto fnNothrow = [](int i) noexcept -> int { return i + 1; };
  constexpr auto fnThrows = [](int i) noexcept(false) -> int { return i + 1; };

  // The member weighs the callback AND the copy of the untouched error. Error carries a std::string,
  // whose copy can throw, so even a noexcept callback leaves the member potentially-throwing.
  static_assert(not std::is_nothrow_copy_constructible_v<Error>);
  static_assert(not noexcept(std::declval<operand_t &>().transform(fnNothrow)));

  // Give it an error whose copy cannot throw, and the callback alone decides.
  using nothrow_t = fn::expected<int, int>;
  static_assert(noexcept(std::declval<nothrow_t &>().transform(fnNothrow)));
  static_assert(not noexcept(std::declval<nothrow_t &>().transform(fnThrows)));

  // and transform_t::apply carries it through, as does the rest of the pipeline it is reached
  // through (pinned in tests/fn/functor.cpp).
  static_assert(not noexcept(transform_t::apply{}(std::declval<nothrow_t &>(), fnThrows)));

  SUCCEED();
}

TEST_CASE("transform", "[transform][expected][expected_void]")
{
  using namespace fn;

  using operand_t = fn::expected<void, Error>;
  using is = monadic_static_check<transform_t, operand_t>;

  int count = 0;
  auto fnValue = [&count]() -> void { count += 1; };
  constexpr auto wrong = []() -> void { throw 0; };
  constexpr auto fnXabs = []() -> Xint { return {42}; };

  static_assert(is::invocable_with_any(fnValue));
  static_assert(is::invocable_with_any([](auto...) -> int { throw 0; }));        // allow generic call
  static_assert(is::invocable_with_any([]() -> Xint { throw 0; }));              // allow conversion
  static_assert(is::not_invocable_with_any([](auto) -> int { throw 0; }));       // bad arity
  static_assert(is::not_invocable_with_any([](auto, auto) -> int { throw 0; })); // bad arity

  SECTION("lvalue")
  {
    SECTION("value")
    {
      operand_t a{std::in_place};
      using T = decltype(a | transform(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      (a | transform(fnValue)).value();
      REQUIRE(count == 1);

      SECTION("change type")
      {
        using T = decltype(a | transform(fnXabs));
        static_assert(std::is_same_v<T, fn::expected<Xint, Error>>);
        REQUIRE((a | transform(fnXabs)).value().value == 42);
      }
    }
    SECTION("error")
    {
      operand_t a{::fn::unexpect, "Not good"};
      using T = decltype(a | transform(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((a //
               | transform(wrong))
                  .error()
                  .what
              == "Not good");
    }
  }

  SECTION("rvalue")
  {
    SECTION("value")
    {
      using T = decltype(operand_t{std::in_place} | transform(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      (operand_t{std::in_place} | transform(fnValue)).value();
      REQUIRE(count == 1);

      SECTION("change type")
      {
        using T = decltype(operand_t{std::in_place} | transform(fnXabs));
        static_assert(std::is_same_v<T, fn::expected<Xint, Error>>);
        REQUIRE((operand_t{std::in_place} | transform(fnXabs)).value().value == 42);
      }
    }
    SECTION("error")
    {
      using T = decltype(operand_t{::fn::unexpect, "Not good"} | transform(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((operand_t{::fn::unexpect, "Not good"} //
               | transform(wrong))
                  .error()
                  .what
              == "Not good");
    }
  }
}

TEST_CASE("transform noexcept", "[transform][expected][expected_void][noexcept]")
{
  using namespace fn;

  using operand_t = fn::expected<void, Error>;

  constexpr auto fnNothrow = []() noexcept -> int { return 1; };
  constexpr auto fnThrows = []() noexcept(false) -> int { return 1; };

  // As for a non-void value: the untouched Error's copy can throw, so isolate the callback with an
  // error whose copy cannot.
  static_assert(not noexcept(std::declval<operand_t &>().transform(fnNothrow)));

  using nothrow_t = fn::expected<void, int>;
  static_assert(noexcept(std::declval<nothrow_t &>().transform(fnNothrow)));
  static_assert(not noexcept(std::declval<nothrow_t &>().transform(fnThrows)));

  static_assert(not noexcept(transform_t::apply{}(std::declval<nothrow_t &>(), fnThrows)));

  SUCCEED();
}

TEST_CASE("transform", "[transform][optional][pack]")
{
  using namespace fn;

  using operand_t = fn::optional<int>;
  using is = monadic_static_check<transform_t, operand_t>;

  constexpr auto fnValue = [](int i) -> int { return i + 1; };
  constexpr auto wrong = [](int) -> int { throw 0; };
  constexpr auto fnXabs = [](int i) -> Xint { return {std::abs(8 - i)}; };
  constexpr auto fnVoid = [](int) {};

  static_assert(is::invocable_with_any(fnValue));
  static_assert(is::invocable_with_any([](auto...) -> int { throw 0; }));                    // allow generic call
  static_assert(is::invocable_with_any([](int) -> int { throw 0; }));                        // allow copy
  static_assert(is::invocable_with_any([](unsigned) -> int { throw 0; }));                   // allow conversion
  static_assert(is::invocable_with_any([](int const &) -> int { throw 0; }));                // binds to const ref
  static_assert(is::applicable<lvalue>([](int &) -> int { throw 0; }));                      // binds to lvalue
  static_assert(is::applicable<rvalue, prvalue>([](int &&) -> int { throw 0; }));            // can move
  static_assert(is::applicable<rvalue, crvalue>([](int const &&) -> int { throw 0; }));      // binds to const rvalue
  static_assert(is::not_invocable<clvalue, crvalue, cvalue>([](int &) -> int { throw 0; })); // cannot remove const
  static_assert(is::not_invocable<rvalue>([](int &) -> int { throw 0; }));                   // disallow bind
  static_assert(is::not_invocable<lvalue, clvalue, crvalue, cvalue>([](int &&) -> int { throw 0; })); // cannot move
  static_assert(is::not_invocable_with_any([](std::string) -> int { throw 0; }));                     // bad type
  static_assert(is::not_invocable_with_any([]() -> int { throw 0; }));                                // bad arity
  static_assert(is::not_invocable_with_any([](int, int) -> int { throw 0; }));                        // bad arity
  static_assert(is::not_invocable_with_any(fnVoid)); // void return: no optional<void> to convert to

  SECTION("lvalue")
  {
    SECTION("value")
    {
      operand_t a{12};
      using T = decltype(a | transform(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((a | transform(fnValue)).value() == 13);

      SECTION("change type")
      {
        using T = decltype(a | transform(fnXabs));
        static_assert(std::is_same_v<T, fn::optional<Xint>>);
        REQUIRE((a | transform(fnXabs)).value().value == 4);
      }
    }
    SECTION("error")
    {
      operand_t a{std::nullopt};
      using T = decltype(a | transform(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE(not(a | transform(wrong)).has_value());
    }
    SECTION("member function")
    {
      using operand_t = fn::optional<Xint>;
      operand_t a{std::in_place, Xint{12}};
      using T = decltype(a | transform(&Xint::fn));
      static_assert(std::is_same_v<T, fn::optional<int>>);
      REQUIRE((a | transform(&Xint::fn)).value() == 13);
    }
  }

  SECTION("pack")
  {
    using operand_t = fn::optional<fn::pack<int, double>>;
    operand_t a{std::in_place, fn::pack{84, 0.5}};
    constexpr auto fnPack = [](int i, double d) constexpr -> int { return i * d; };
    using T = decltype(a | transform(fnPack));
    static_assert(std::is_same_v<T, fn::optional<int>>);

    SECTION("value") { REQUIRE((a | transform(fnPack)).value() == 42); }

    SECTION("error")
    {
      constexpr auto wrong = [](auto...) -> int { throw 0; };
      REQUIRE(not(operand_t{std::nullopt} | transform(wrong)).has_value());
    }
  }

  SECTION("rvalue")
  {
    SECTION("value")
    {
      using T = decltype(operand_t{12} | transform(fnValue));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE((operand_t{12} | transform(fnValue)).value() == 13);

      SECTION("change type")
      {
        using T = decltype(operand_t{12} | transform(fnXabs));
        static_assert(std::is_same_v<T, fn::optional<Xint>>);
        REQUIRE((operand_t{12} | transform(fnXabs)).value().value == 4);
      }
    }
    SECTION("error")
    {
      using T = decltype(operand_t{std::nullopt} | transform(wrong));
      static_assert(std::is_same_v<T, operand_t>);
      REQUIRE(not(operand_t{std::nullopt} //
                  | transform(wrong))
                     .has_value());
    }
    SECTION("member function")
    {
      using operand_t = fn::optional<Xint>;
      using T = decltype(operand_t{std::in_place, Xint{12}} | transform(&Xint::fn));
      static_assert(std::is_same_v<T, fn::optional<int>>);
      REQUIRE((operand_t{std::in_place, Xint{12}} | transform(&Xint::fn)).value() == 13);
    }
  }

  SECTION("constexpr")
  {
    using T = fn::optional<int>;

    SECTION("same value type")
    {
      constexpr auto fn = [](int i) constexpr noexcept -> int {
        if (i < 2)
          return i + 1;
        return i;
      };
      constexpr auto r1 = T{0} | fn::transform(fn);
      static_assert(r1.value() == 1);
      constexpr auto r2 = r1 | fn::transform(fn) | fn::transform(fn) | fn::transform(fn);
      static_assert(r2.value() == 2);
      constexpr auto r4 = T{} | fn::transform(fn);
      static_assert(not r4.has_value());

      SUCCEED();
    }

    SECTION("different value type")
    {
      constexpr auto fn1 = [](int i) constexpr noexcept -> bool {
        if (i == 1)
          return true;
        return false;
      };
      constexpr auto r1 = T{1} | fn::transform(fn1);
      static_assert(std::is_same_v<decltype(r1), fn::optional<bool> const>);
      static_assert(r1.value() == true);
      constexpr auto r2 = T{0} | fn::transform(fn1);
      static_assert(r2.value() == false);
      constexpr auto r3 = T{2} | fn::transform(fn1);
      static_assert(r3.value() == false);
      constexpr auto r4 = T{} | fn::transform(fn1);
      static_assert(not r4.has_value());

      SUCCEED();
    }

    SECTION("copack")
    {
      using T = fn::optional<fn::copack_for<Xint, int>>;

      SECTION("same value type")
      {
        constexpr auto fn
            = fn::overload{[](int i) constexpr noexcept -> fn::copack_for<Xint, int> {
                             if (i < 3)
                               return {i + 1};
                             return i;
                           },
                           [](Xint v) constexpr noexcept -> fn::copack_for<Xint, int> { return v.value; }};
        constexpr auto r1 = T{0} | fn::transform(fn);
        static_assert(std::is_same_v<decltype(r1), fn::optional<fn::copack_for<Xint, int>> const>);
        static_assert(r1.value() == fn::copack{1});
        constexpr auto r2 = r1 | fn::transform(fn) | fn::transform(fn) | fn::transform(fn);
        static_assert(r2.value() == fn::copack{3});
        constexpr auto r3 = T{Xint{5}} | fn::transform(fn) | fn::transform(fn) | fn::transform(fn);
        static_assert(r3.value() == fn::copack{5});
        constexpr auto r4 = T{} | fn::transform(fn);
        static_assert(not r4.has_value());

        SUCCEED();
      }

      SECTION("different value type")
      {
        constexpr auto fn1 = fn::overload{[](int i) constexpr noexcept -> bool { return i == 1; },
                                          [](Xint v) constexpr noexcept -> int { return v.value; }};
        constexpr auto r1 = T{1} | fn::transform(fn1);
        static_assert(std::is_same_v<decltype(r1), fn::optional<fn::copack<bool, int>> const>);
        static_assert(r1.value() == fn::copack{true});
        constexpr auto r2 = T{0} | fn::transform(fn1);
        static_assert(r2.value() == fn::copack{false});
        constexpr auto r3 = T{2} | fn::transform(fn1);
        static_assert(r3.value() == fn::copack{false});
        constexpr auto r4 = T{Xint{5}} | fn::transform(fn1);
        static_assert(r4.value() == fn::copack{5});
        constexpr auto r5 = T{} | fn::transform(fn1);
        static_assert(not r5.has_value());

        SUCCEED();
      }
    }
  }
}

TEST_CASE("transform noexcept", "[transform][optional][noexcept]")
{
  using namespace fn;

  using operand_t = fn::optional<int>;

  constexpr auto fnNothrow = [](int i) noexcept -> int { return i + 1; };
  constexpr auto fnThrows = [](int i) noexcept(false) -> int { return i + 1; };

  // An optional has no error side to copy, so the callback alone decides.
  static_assert(noexcept(std::declval<operand_t &>().transform(fnNothrow)));
  static_assert(not noexcept(std::declval<operand_t &>().transform(fnThrows)));

  static_assert(not noexcept(transform_t::apply{}(std::declval<operand_t &>(), fnThrows)));

  SUCCEED();
}

TEST_CASE("transform choice", "[transform][choice]")
{
  using namespace fn;

  using operand_t = fn::choice<bool, double, int>;
  using operand_other_t = fn::choice<Xint>;
  using is = monadic_static_check<transform_t, operand_t>;

  constexpr auto fnValue = [](auto i) -> int { return i + 1; };
  constexpr auto fnXabs = [](int i) -> Xint { return Xint{std::abs(8 - i)}; };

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

  SECTION("lvalue")
  {
    SECTION("value")
    {
      operand_t a{12};
      using T = decltype(a | transform(fnValue));
      static_assert(std::is_same_v<T, fn::choice<int>>);
      REQUIRE(*(a | transform(fnValue)).get_ptr<int>() == 13);

      SECTION("change type")
      {
        using T = decltype(a | transform(fnXabs));
        static_assert(std::is_same_v<T, fn::choice<Xint>>);
        REQUIRE((a | transform(fnXabs)).get_ptr<Xint>()->value == 4);
      }
    }
  }

  SECTION("rvalue")
  {
    SECTION("value")
    {
      using T = decltype(operand_t{12} | transform(fnValue));
      static_assert(std::is_same_v<T, fn::choice<int>>);
      REQUIRE(*(operand_t{12} | transform(fnValue)).get_ptr<int>() == 13);

      SECTION("change type")
      {
        using T = decltype(operand_t{12} | transform(fnXabs));
        static_assert(std::is_same_v<T, fn::choice<Xint>>);
        REQUIRE((operand_t{12} | transform(fnXabs)).get_ptr<Xint>()->value == 4);
      }
    }
  }

  SECTION("constexpr")
  {
    using T = fn::choice<double, int>;

    SECTION("same value type")
    {
      constexpr auto fn = [](int i) constexpr noexcept -> int {
        if (i < 1)
          return i + 1;
        return i;
      };
      constexpr auto r1 = T{0} | fn::transform(fn);
      static_assert(r1.transform([](int i) -> int { return i; }) == fn::choice{1});
      constexpr auto r2 = T{0.5} | fn::transform(fn);
      static_assert(r2.transform([](int i) -> int { return i; }) == fn::choice{1});
      constexpr auto r3 = r1 | fn::transform(fn) | fn::transform(fn) | fn::transform(fn);
      static_assert(r3.transform([](int i) -> int { return i; }) == fn::choice{1});

      SUCCEED();
    }

    SECTION("different value type")
    {
      constexpr auto fn1 = [](int i) constexpr noexcept -> bool { return (i == 1); };
      constexpr auto r1 = T{1} | fn::transform(fn1);
      static_assert(std::is_same_v<decltype(r1), fn::choice<bool> const>);
      static_assert(r1.transform([](bool i) -> bool { return i; }) == fn::choice{true});
      constexpr auto r2 = T{0} | fn::transform(fn1);
      static_assert(r2.transform([](bool i) -> bool { return i; }) == fn::choice{false});
      constexpr auto r3 = T{2} | fn::transform(fn1);
      static_assert(r3.transform([](bool i) -> bool { return i; }) == fn::choice{false});

      SUCCEED();
    }
  }
}

TEST_CASE("transform noexcept", "[transform][choice][noexcept]")
{
  using namespace fn;

  using operand_t = fn::choice<bool, double, int>;

  constexpr auto fnThrows = [](auto i) noexcept(false) -> int { return static_cast<int>(i) + 1; };

  // the member propagates, as optional's and expected's do
  static_assert(not noexcept(std::declval<operand_t &>().transform(fnThrows)));

  static_assert(not noexcept(transform_t::apply{}(std::declval<operand_t &>(), fnThrows)));

  SUCCEED();
}

TEST_CASE("transform just", "[transform][just][choice][identity]")
{
  struct U final {
    bool operator==(U const &) const = default;
  };
  struct V final {
    bool operator==(V const &) const = default;
  };

  SECTION("endo, on the member")
  {
    auto r1 = fn::just{3} | fn::transform([](int i) { return i + 1; });
    static_assert(std::is_same_v<decltype(r1), fn::just<int>>);
    CHECK(r1.value() == 4);
    auto r2 = fn::just{3} | fn::transform([](int) {});
    static_assert(std::is_same_v<decltype(r2), fn::just<void>>);
    auto r3 = fn::just{} | fn::transform([] { return 5; });
    static_assert(std::is_same_v<decltype(r3), fn::just<int>>);
    CHECK(r3.value() == 5);
    // a choice result nests as a payload atom - fmap semantics
    auto r4 = fn::just{3} | fn::transform([](int) { return fn::choice<U>{U{}}; });
    static_assert(std::is_same_v<decltype(r4), fn::just<fn::choice<U>>>);
    static_assert((fn::just{3} | fn::transform([](int i) { return i + 1; })).value() == 4);
  }

  SECTION("a copack result produces a choice over the same alternatives")
  {
    constexpr auto fnCopack = [](int i) { return i > 0 ? fn::copack_for<U, V>{U{}} : fn::copack_for<U, V>{V{}}; };
    auto r1 = fn::just{3} | fn::transform(fnCopack);
    static_assert(std::is_same_v<decltype(r1), fn::choice_for<U, V>>);
    CHECK(r1 == fn::choice_for<U, V>{U{}});
    CHECK((fn::just{-1} | fn::transform(fnCopack)) == fn::choice_for<U, V>{V{}});
    auto r2 = fn::just{} | fn::transform([] { return fn::copack<U>{U{}}; });
    static_assert(std::is_same_v<decltype(r2), fn::choice<U>>);
    CHECK(r2 == fn::choice<U>{U{}});
    static_assert((fn::just{3} | fn::transform(fnCopack)) == fn::choice_for<U, V>{U{}});
  }

  SECTION("noexcept and constraints")
  {
    fn::just<int> j{3};
    static_assert(noexcept(j | fn::transform([](int) noexcept { return 1; })));
    static_assert(not noexcept(j | fn::transform([](int) { return 1; })));
    static_assert(noexcept(j | fn::transform([](int) noexcept { return fn::copack<U>{U{}}; })));

    // an inadmissible payload answers: the member's gated result leaves no viable overload
    constexpr auto probe = [](auto &&v, auto &&fn) { return requires { FWD(v) | fn::transform(FWD(fn)); }; };
    static_assert(not probe(fn::just<int>{3}, [](int) -> int && { throw 0; }));
    static_assert(probe(fn::just<int>{3}, [](int i) { return i; }));
    // An lvalue-reference result produces a non-owning carrier.
    static constexpr fn::just<int> cj{3};
    constexpr auto fnView = [](int const &i) -> int const & { return i; };
    static_assert(probe(cj, fnView));
    // An rvalue carrier rejects it: the result may refer into the expiring payload. A reference
    // carrier passes its referent, which outlives the carrier.
    static_assert(not probe(fn::just<int>{3}, fnView));
    static_assert(not probe(std::move(cj), fnView));
    static constexpr int ci = 3;
    static_assert(probe(fn::just<int const &>{ci}, fnView));
    // The pipeline rejects a copack reference result but accepts the corresponding value result.
    static constexpr fn::copack<U> cu{U{}};
    static_assert(not probe(fn::just<int>{3}, [](int) -> fn::copack<U> const & { return cu; }));
    static_assert(not probe(fn::just<int>{3}, [](int) -> fn::copack<> const & { throw 0; }));
    // Likewise for a pack reference result.
    static constexpr fn::pack<int> cp{3};
    static_assert(not probe(cj, [](int) -> fn::pack<int> const & { return cp; }));
    static_assert(probe(cj, [](int) -> fn::pack<int> { return cp; }));
    static_assert(probe(fn::just<int>{3}, [](int) { return cu; }));
    SUCCEED();
  }
}

TEST_CASE("transform result holding a reference", "[transform][expected][optional][just][choice][copack]")
{
  struct Err final {};
  // a pack or a copack returned by value hands the references it holds to the result
  constexpr auto fnAlt = [](int const &i) { return fn::copack<int const &>{i}; };
  constexpr auto fnElem = [](int const &i) { return fn::as_pack<int const &>(i); };
  constexpr auto fnOwned = [](int const &i) { return fn::copack<int>{i}; };
  // a carrier returned by value is an opaque mapped value: what it lends is not seen
  constexpr auto fnNested = [](int const &i) { return fn::optional<int const &>{i}; };

  SECTION("made from an lvalue")
  {
    static_assert(fn::applicable_transform<decltype(fnAlt), fn::just<int> &>);
    static_assert(fn::applicable_transform<decltype(fnElem), fn::just<int> const &>);
    static_assert(fn::applicable_transform<decltype(fnAlt), fn::choice<int> &>);
    static_assert(fn::applicable_transform<decltype(fnAlt), fn::expected<int, Err> &>);
    static_assert(fn::applicable_transform<decltype(fnElem), fn::expected<int, Err> const &>);
    static_assert(fn::applicable_transform<decltype(fnAlt), fn::optional<int> &>);

    fn::expected<int, Err> e{1};
    auto r = e | fn::transform(fnAlt);
    static_assert(std::is_same_v<decltype(r), fn::expected<fn::copack<int const &>, Err>>);
    CHECK(r.value().get_ptr<int const &>() == &e.value());
    static_assert([] {
      fn::expected<int, Err> e{1};
      return e.transform([](int const &i) { return fn::copack<int const &>{i}; }).value().get_ptr<int const &>()
             == &e.value();
    }());
  }

  SECTION("refused from an rvalue")
  {
    static_assert(not fn::applicable_transform<decltype(fnAlt), fn::just<int>>);
    static_assert(not fn::applicable_transform<decltype(fnElem), fn::just<int> const>);
    static_assert(not fn::applicable_transform<decltype(fnAlt), fn::choice<int>>);
    static_assert(not fn::applicable_transform<decltype(fnAlt), fn::expected<int, Err>>);
    static_assert(not fn::applicable_transform<decltype(fnElem), fn::expected<int, Err> const>);
    static_assert(not fn::applicable_transform<decltype(fnAlt), fn::optional<int>>);
    SUCCEED();
  }

  SECTION("an owned or an opaque result is given")
  {
    static_assert(fn::applicable_transform<decltype(fnOwned), fn::just<int>>);
    static_assert(fn::applicable_transform<decltype(fnOwned), fn::expected<int, Err>>);
    static_assert(fn::applicable_transform<decltype(fnNested), fn::just<int>>);
    static_assert(fn::applicable_transform<decltype(fnNested), fn::expected<int, Err>>);
    SUCCEED();
  }
}

TEST_CASE("transform tuple-like payload", "[transform][expected][optional][tuple]")
{
  // a lone tuple-like payload exposes its elements to the callback, through the member and the
  // functor alike - fn::apply's contextual std::apply boundary, one level into the monad
  constexpr auto add2 = [](int a, int b) noexcept { return a + b; };
  using T = std::tuple<int, int>;

  fn::expected<T, Error> e{std::in_place, 20, 22};
  CHECK(e.transform(add2).value() == 42);
  CHECK((e | fn::transform(add2)).value() == 42);
  fn::optional<T> o{std::in_place, 20, 22};
  CHECK(o.transform(add2).value() == 42);
  CHECK((o | fn::transform(add2)).value() == 42);

  // pass-whole still serves a whole-tuple callable
  constexpr auto whole = [](T const &t) noexcept { return std::get<0>(t); };
  CHECK(e.transform(whole).value() == 20);
  CHECK((o | fn::transform(whole)).value() == 20);

  SECTION("constexpr")
  {
    static_assert(fn::expected<T, Error>{std::in_place, 20, 22}.transform(add2).value() == 42);
    static_assert((fn::optional<T>{std::in_place, 20, 22} | fn::transform(add2)).value() == 42);
    SUCCEED();
  }
}

TEST_CASE("transform maps a void result into pack<>", "[transform][expected][optional][choice][copack]")
{
  struct A final {};
  struct B final {};
  struct E final {
    bool operator==(E const &) const = default;
  };
  constexpr auto which = fn::overload{[](int i) { return i; }, [] { return -1; }, [](fn::pack<>) { return -2; }};
  constexpr auto fnMixed = fn::overload{[](A) {}, [](B) { return 5; }};
  using Unit = fn::copack_for<fn::pack<>, int>;

  using InE = fn::expected<fn::copack_for<A, B>, E>;
  InE e{fn::copack_for<A, B>{A{}}};
  static_assert(std::is_same_v<decltype(e | fn::transform(fnMixed)), fn::expected<Unit, E>>);
  CHECK((e | fn::transform(fnMixed)).value().apply(which) == -1);
  CHECK((InE{fn::copack_for<A, B>{B{}}} | fn::transform(fnMixed)).value().apply(which) == 5);
  CHECK((InE{fn::unexpect, E{}} | fn::transform(fnMixed)).error() == E{});

  using InO = fn::optional<fn::copack_for<A, B>>;
  InO o{fn::copack_for<A, B>{A{}}};
  static_assert(std::is_same_v<decltype(o | fn::transform(fnMixed)), fn::optional<Unit>>);
  CHECK((o | fn::transform(fnMixed)).value().apply(which) == -1);
  CHECK(not(InO{} | fn::transform(fnMixed)).has_value());

  using InC = fn::choice_for<A, B>;
  InC c{A{}};
  static_assert(std::is_same_v<decltype(c | fn::transform(fnMixed)), fn::just<Unit>>);
  CHECK((c | fn::transform(fnMixed)).value().apply(which) == -1);

  // named sources: VS 2022 misreads a mid-expression prvalue's empty-class union member
  constexpr InE ce{fn::copack_for<A, B>{A{}}};
  constexpr InO co{fn::copack_for<A, B>{A{}}};
  constexpr InC cc{A{}};
  static_assert((ce | fn::transform(fnMixed)).value().apply(which) == -1);
  static_assert((co | fn::transform(fnMixed)).value().apply(which) == -1);
  static_assert((cc | fn::transform(fnMixed)).value().apply(which) == -1);

  static_assert(not fn::applicable_transform<decltype([](int) {}), fn::optional<int>>);
  static_assert(std::is_same_v<decltype(fn::expected<int, E>{1} | fn::transform([](int) {})), fn::expected<void, E>>);
}

TEST_CASE("transform over an uninhabited value side", "[transform][expected][optional][copack]")
{
  // A copack<> value can never be constructed, so the callback can never be presented one: the
  // mapping is the identity and the callback is neither invoked nor instantiated. The verb reaches
  // as far as the member does - its own arm admits the operand, while applicable_transform keeps
  // answering false (the static_asserts at the end of the file).
  using E = fn::expected<fn::copack<>, int>;
  using O = fn::optional<fn::copack<>>;
  constexpr Poison poison{};

  SECTION("expected: always the error, carried through unchanged")
  {
    E e{fn::unexpect, 7};
    auto r = e | fn::transform(poison);
    static_assert(std::is_same_v<decltype(r), E>);
    CHECK(r.error() == 7);
    CHECK((std::as_const(e) | fn::transform(poison)).error() == 7);
    CHECK((std::move(e) | fn::transform(poison)).error() == 7);
  }

  SECTION("optional: never engaged")
  {
    O o{};
    auto r = o | fn::transform(poison);
    static_assert(std::is_same_v<decltype(r), O>);
    CHECK(not r.has_value());
    CHECK(not(std::as_const(o) | fn::transform(poison)).has_value());
    CHECK(not(std::move(o) | fn::transform(poison)).has_value());
  }

  SECTION("noexcept weighs the pass-through, the only relocation left")
  {
    struct Throwing final {
      Throwing() = default;
      Throwing(Throwing const &) {} // and hence no move constructor either
    };
    static_assert(noexcept(std::declval<E &&>() | fn::transform(poison)));
    static_assert(noexcept(std::declval<O &&>() | fn::transform(poison)));
    static_assert(not noexcept(std::declval<fn::expected<fn::copack<>, Throwing> &&>() | fn::transform(poison)));
    SUCCEED();
  }

  SECTION("constexpr")
  {
    // named source: VS 2022 misreads a mid-expression prvalue's empty-class union member
    constexpr E ce{fn::unexpect, 7};
    constexpr O co{};
    static_assert((ce | fn::transform(Poison{})).error() == 7);
    static_assert(not(co | fn::transform(Poison{})).has_value());
    SUCCEED();
  }
}

namespace fn {
namespace {
struct Error {};
struct Value final {};

template <typename T> constexpr auto fn_int = [](int) -> T { throw 0; };
template <typename T> constexpr auto fn_generic = [](auto &&...) -> T { throw 0; };
constexpr auto fn_int_lvalue = [](int &) -> int { throw 0; };
constexpr auto fn_int_rvalue = [](int &&) -> int { throw 0; };
constexpr auto fn_int_cref = [](int const &i) -> int const & { return i; };
} // namespace

// clang-format off
// The callback returns a plain value, which must convert into the operand's own monad.
static_assert(applicable_transform<decltype(fn_int<int>), expected<int, Error>>);
static_assert(applicable_transform<decltype(fn_int<Value>), expected<int, Error>>);              // may change the type
static_assert(not applicable_transform<decltype(fn_int<int>), expected<Value, Error>>);          // wrong parameter type
static_assert(applicable_transform<decltype(fn_generic<int>), expected<Value, Error>>);
static_assert(applicable_transform<decltype(fn_generic<int>), expected<void, Error>>);           // void: nullary callback
static_assert(not applicable_transform<decltype(fn_int<int>), expected<void, Error>>);           // void: unary is bad arity
static_assert(applicable_transform<decltype(fn_int<void>), expected<int, Error>>); // a void return transforms the value
                                                                                  // side to expected<void, Error>
static_assert(applicable_transform<decltype(fn_int<int>), optional<int>>);
static_assert(not applicable_transform<decltype(fn_int<int>), optional<Value>>);                 // wrong parameter type
static_assert(applicable_transform<decltype(fn_generic<int>), optional<Value>>);
static_assert(not applicable_transform<decltype(fn_int<void>), optional<int>>);                 // void return: no optional<void>
static_assert(applicable_transform<decltype(fn_generic<int>), choice<int>>);
static_assert(not applicable_transform<decltype(fn_int<int>), choice<Value>>);            // must serve every alternative
static_assert(applicable_transform<decltype(fn_int<void>), choice<int>>);
static_assert(not applicable_transform<decltype(fn_int_lvalue), expected<int, Error>>);   // cannot bind temporary to lvalue
static_assert(applicable_transform<decltype(fn_int_lvalue), expected<int, Error> &>);
static_assert(applicable_transform<decltype(fn_int_rvalue), expected<int, Error>>);
static_assert(not applicable_transform<decltype(fn_int_rvalue), expected<int, Error> &>); // cannot bind lvalue to rvalue-ref

// A copack value dispatches through copack::transform, which requires the callback to cover ALL alternatives.
static_assert(applicable_transform<decltype(fn_generic<int>), expected<copack_for<Value, int>, Error>>);
static_assert(not applicable_transform<decltype(fn_int<int>), expected<copack_for<Value, int>, Error>>); // int alone is not exhaustive
static_assert(applicable_transform<decltype(fn_generic<int>), optional<copack_for<Value, int>>>);
static_assert(not applicable_transform<decltype(fn_int<int>), optional<copack_for<Value, int>>>);
static_assert(applicable_transform<decltype(fn_generic<void>), expected<copack_for<Value, int>, Error>>);
static_assert(applicable_transform<decltype(fn_generic<void>), optional<copack_for<Value, int>>>);
static_assert(not applicable_transform<decltype(fn_generic<std::in_place_type_t<int>>), expected<copack_for<Value, int>, Error>>);
static_assert(not applicable_transform<decltype(fn_generic<std::in_place_type_t<int>>), optional<copack_for<Value, int>>>);

// The callback receives each alternative in the operand's own category: one refusing an rvalue is not
// applicable to a temporary operand, and is never handed an lvalue into it instead. A reference result
// must not refer into a temporary operand.
static_assert(not applicable_transform<refusing<int, int &&, int const &&>, optional<copack<int>>>);
static_assert(applicable_transform<refusing<int, int &&, int const &&>, optional<copack<int>> &>);
static_assert(applicable_transform<refusing<int>, optional<copack<int>>>);
static_assert(not applicable_transform<refusing<int, int &&, int const &&>, expected<copack<int>, Error>>);
static_assert(applicable_transform<refusing<int, int &&, int const &&>, expected<copack<int>, Error> &>);
static_assert(applicable_transform<refusing<int>, expected<copack<int>, Error>>);
static_assert(not applicable_transform<refusing<int, int &&, int const &&>, choice<int>>);
static_assert(applicable_transform<refusing<int, int &&, int const &&>, choice<int> &>);
static_assert(applicable_transform<refusing<int>, choice<int>>);
static_assert(not applicable_transform<refusing<int, int &&, int const &&>, just<int>>);
static_assert(applicable_transform<refusing<int, int &&, int const &&>, just<int> &>);
static_assert(applicable_transform<refusing<int, int &&, int const &&>, just<int> const &>);
static_assert(not applicable_transform<refusing<int, int const &&>, just<int> const>);
static_assert(applicable_transform<refusing<int>, just<int>>);
static_assert(not applicable_transform<decltype(fn_int_cref), just<int>>);
static_assert(applicable_transform<decltype(fn_int_cref), just<int> &>);
static_assert(not applicable_transform<decltype(fn_int_cref), optional<copack<int>>>);
static_assert(applicable_transform<decltype(fn_int_cref), optional<copack<int>> &>);
static_assert(not applicable_transform<decltype(fn_int_cref), expected<copack<int>, Error>>);
static_assert(applicable_transform<decltype(fn_int_cref), expected<copack<int>, Error> &>);
static_assert(not applicable_transform<decltype(fn_int_cref), choice<int>>);
static_assert(applicable_transform<decltype(fn_int_cref), choice<int> &>);

// An uninhabited value side has no alternative to dispatch, so the concept answers false where the rows
// above answer true: applicability is a property of the callback, and a vacuous mapping consults none.
// The verb still applies - its own arm admits the operand - which is what monadic_invocable answers.
static_assert(not applicable_transform<decltype(fn_generic<int>), expected<copack<>, Error>>);
static_assert(not applicable_transform<decltype(fn_generic<int>), optional<copack<>>>);
static_assert(monadic_invocable<transform_t, expected<copack<>, Error>, decltype(fn_generic<int>)>);
static_assert(monadic_invocable<transform_t, optional<copack<>>, decltype(fn_generic<int>)>);
// clang-format on
} // namespace fn
