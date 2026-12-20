// Copyright (c) 2026 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#include "catch2/catch_test_macros.hpp"

#ifndef PFN_TEST_NESTED

#include <pfn/type_traits.hpp>

namespace subject = pfn;

#endif
// When nested via PFN_TEST_NESTED (type_traits_validation.cpp), the wrapper TU includes the
// standard header and aliases `subject` to `std`, so the expectations below are checked against
// the standard library's own traits.

#include <type_traits>

// Whether the answer comes from the compiler's builtin. Where it comes from the emulation, a direct
// binding which the library cannot see is reported as a temporary, and those expectations differ.
#if defined(PFN_TEST_VALIDATION)
constexpr bool exact = true;
#elif defined(_MSC_VER) && not defined(__clang__)
constexpr bool exact = _MSC_FULL_VER >= 195136246;
#elif __has_builtin(__reference_constructs_from_temporary) && __has_builtin(__reference_converts_from_temporary)
constexpr bool exact = true;
#else
constexpr bool exact = false;
#endif

namespace {
struct Base {};
struct Derived : Base {};
struct Text {
  Text(char const *); // NOLINT(google-explicit-constructor)
};
struct ByValue {
  operator int() const; // NOLINT(google-explicit-constructor)
};
struct ByRef {
  operator int const &() const; // NOLINT(google-explicit-constructor)
};
// Ambiguous only for a target reference to volatile, which the emulation asks
struct Ambiguous {
  operator int const &() const;    // NOLINT(google-explicit-constructor)
  operator int volatile &() const; // NOLINT(google-explicit-constructor)
};
struct RvalueOnly {
  operator int const &() &&; // NOLINT(google-explicit-constructor)
};
// Binds directly, to the xvalue its conversion returns; no reference to const volatile binds that
struct XvalueOnly {
  operator int &&(); // NOLINT(google-explicit-constructor)
};
struct Explicit {
  explicit operator int() const;
};
} // namespace

TEST_CASE("reference_constructs_from_temporary", "[type_traits][polyfill][reference_constructs_from_temporary]")
{
  using subject::reference_constructs_from_temporary;
  using subject::reference_constructs_from_temporary_v;

  SECTION("prvalue")
  {
    SECTION("reference-compatible scalar")
    {
      static_assert(reference_constructs_from_temporary_v<int const &, int>);
      static_assert(reference_constructs_from_temporary_v<int &&, int>);
      static_assert(reference_constructs_from_temporary_v<int &&, int const>); // a prvalue's cv is dropped
      static_assert(reference_constructs_from_temporary_v<int const &, int volatile>);
      SUCCEED();
    }

    SECTION("converted scalar")
    {
      static_assert(reference_constructs_from_temporary_v<int const &, long>);
      static_assert(reference_constructs_from_temporary_v<Text const &, char const *>);
      SUCCEED();
    }

    SECTION("reference-related class")
    {
      static_assert(reference_constructs_from_temporary_v<Base const &, Base>);
      static_assert(reference_constructs_from_temporary_v<Base const &, Derived>);
      static_assert(reference_constructs_from_temporary_v<Base &&, Derived>);
      SUCCEED();
    }

    SECTION("conversion function")
    {
      static_assert(reference_constructs_from_temporary_v<int const &, ByValue>);
      SUCCEED();
    }
  }

  SECTION("xvalue")
  {
    SECTION("reference-compatible scalar")
    {
      static_assert(not reference_constructs_from_temporary_v<int const &, int &&>);
      static_assert(not reference_constructs_from_temporary_v<int &&, int &&>);
      SUCCEED();
    }

    SECTION("converted scalar")
    {
      static_assert(reference_constructs_from_temporary_v<int const &, long &&>);
      static_assert(reference_constructs_from_temporary_v<int &&, long &&>);
      SUCCEED();
    }

    SECTION("reference-related class")
    {
      static_assert(not reference_constructs_from_temporary_v<Base const &, Derived &&>);
      static_assert(not reference_constructs_from_temporary_v<Base &&, Derived &&>);
      SUCCEED();
    }

    SECTION("conversion function")
    {
      static_assert(not reference_constructs_from_temporary_v<int const &, RvalueOnly &&>);
      SUCCEED();
    }
  }

  SECTION("lvalue")
  {
    SECTION("reference-compatible scalar")
    {
      static_assert(not reference_constructs_from_temporary_v<int const &, int &>);
      static_assert(not reference_constructs_from_temporary_v<int const &, int const &>);
      SUCCEED();
    }

    SECTION("converted scalar")
    {
      static_assert(reference_constructs_from_temporary_v<int const &, long &>);
      static_assert(reference_constructs_from_temporary_v<int const &, double const &>);
      SUCCEED();
    }

    SECTION("reference-related class")
    {
      static_assert(not reference_constructs_from_temporary_v<Base const &, Derived &>);
      SUCCEED();
    }

    SECTION("conversion function")
    {
      static_assert(not reference_constructs_from_temporary_v<int const &, ByRef &>);
      static_assert(reference_constructs_from_temporary_v<int const &, Ambiguous &> == not exact);
      static_assert(reference_constructs_from_temporary_v<int const &, ByValue &>);
      static_assert(reference_constructs_from_temporary_v<int const &, XvalueOnly &> == not exact);
      SUCCEED();
    }

    SECTION("explicit conversion function")
    {
      // Compilers disagree whether direct-initialization of a reference considers an explicit
      // conversion function; wherever it does, the binding is to a temporary.
      static_assert(reference_constructs_from_temporary_v<int const &, Explicit &>
                    == std::is_constructible_v<int const &, Explicit &>);
      SUCCEED();
    }
  }

  SECTION("not bindable")
  {
    static_assert(not reference_constructs_from_temporary_v<int &, int>);
    static_assert(not reference_constructs_from_temporary_v<int &, long &>);
    // gcc direct-initializes a Derived from a Base, as an aggregate; its builtin does not report
    // the temporary which the reference then binds to, and the emulation does
    static_assert(reference_constructs_from_temporary_v<Derived const &, Base>
                  == (not exact && std::is_constructible_v<Derived const &, Base>));
    SUCCEED();
  }

  SECTION("non-reference")
  {
    static_assert(not reference_constructs_from_temporary_v<int, int>);
    static_assert(not reference_constructs_from_temporary_v<int, long &>);
    static_assert(not reference_constructs_from_temporary_v<Base, Derived>);
    SUCCEED();
  }

  SECTION("class form")
  {
    static_assert(std::is_base_of_v<std::true_type, reference_constructs_from_temporary<int const &, int>>);
    static_assert(std::is_base_of_v<std::false_type, reference_constructs_from_temporary<int const &, int &>>);
    SUCCEED();
  }
}

TEST_CASE("reference_converts_from_temporary", "[type_traits][polyfill][reference_converts_from_temporary]")
{
  using subject::reference_converts_from_temporary;
  using subject::reference_converts_from_temporary_v;

  SECTION("prvalue")
  {
    SECTION("reference-compatible scalar")
    {
      static_assert(reference_converts_from_temporary_v<int const &, int>);
      static_assert(reference_converts_from_temporary_v<int &&, int>);
      static_assert(reference_converts_from_temporary_v<int &&, int const>); // a prvalue's cv is dropped
      static_assert(reference_converts_from_temporary_v<int const &, int volatile>);
      SUCCEED();
    }

    SECTION("converted scalar")
    {
      static_assert(reference_converts_from_temporary_v<int const &, long>);
      static_assert(reference_converts_from_temporary_v<Text const &, char const *>);
      SUCCEED();
    }

    SECTION("reference-related class")
    {
      static_assert(reference_converts_from_temporary_v<Base const &, Base>);
      static_assert(reference_converts_from_temporary_v<Base const &, Derived>);
      static_assert(reference_converts_from_temporary_v<Base &&, Derived>);
      SUCCEED();
    }

    SECTION("conversion function")
    {
      static_assert(reference_converts_from_temporary_v<int const &, ByValue>);
      SUCCEED();
    }
  }

  SECTION("xvalue")
  {
    SECTION("reference-compatible scalar")
    {
      static_assert(not reference_converts_from_temporary_v<int const &, int &&>);
      static_assert(not reference_converts_from_temporary_v<int &&, int &&>);
      SUCCEED();
    }

    SECTION("converted scalar")
    {
      static_assert(reference_converts_from_temporary_v<int const &, long &&>);
      static_assert(reference_converts_from_temporary_v<int &&, long &&>);
      SUCCEED();
    }

    SECTION("reference-related class")
    {
      static_assert(not reference_converts_from_temporary_v<Base const &, Derived &&>);
      static_assert(not reference_converts_from_temporary_v<Base &&, Derived &&>);
      SUCCEED();
    }

    SECTION("conversion function")
    {
      static_assert(not reference_converts_from_temporary_v<int const &, RvalueOnly &&>);
      SUCCEED();
    }
  }

  SECTION("lvalue")
  {
    SECTION("reference-compatible scalar")
    {
      static_assert(not reference_converts_from_temporary_v<int const &, int &>);
      static_assert(not reference_converts_from_temporary_v<int const &, int const &>);
      SUCCEED();
    }

    SECTION("converted scalar")
    {
      static_assert(reference_converts_from_temporary_v<int const &, long &>);
      static_assert(reference_converts_from_temporary_v<int const &, double const &>);
      SUCCEED();
    }

    SECTION("reference-related class")
    {
      static_assert(not reference_converts_from_temporary_v<Base const &, Derived &>);
      SUCCEED();
    }

    SECTION("conversion function")
    {
      static_assert(not reference_converts_from_temporary_v<int const &, ByRef &>);
      static_assert(reference_converts_from_temporary_v<int const &, Ambiguous &> == not exact);
      static_assert(reference_converts_from_temporary_v<int const &, ByValue &>);
      static_assert(reference_converts_from_temporary_v<int const &, XvalueOnly &> == not exact);
      SUCCEED();
    }

    SECTION("explicit conversion function")
    {
      // Copy-initialization never considers an explicit conversion function
      static_assert(not std::is_convertible_v<Explicit &, int const &>);
      static_assert(not reference_converts_from_temporary_v<int const &, Explicit &>);
      SUCCEED();
    }
  }

  SECTION("not bindable")
  {
    static_assert(not reference_converts_from_temporary_v<int &, int>);
    static_assert(not reference_converts_from_temporary_v<int &, long &>);
    static_assert(not reference_converts_from_temporary_v<Derived const &, Base>);
    SUCCEED();
  }

  SECTION("non-reference")
  {
    static_assert(not reference_converts_from_temporary_v<int, int>);
    static_assert(not reference_converts_from_temporary_v<int, long &>);
    static_assert(not reference_converts_from_temporary_v<Base, Derived>);
    SUCCEED();
  }

  SECTION("class form")
  {
    static_assert(std::is_base_of_v<std::true_type, reference_converts_from_temporary<int const &, int>>);
    static_assert(std::is_base_of_v<std::false_type, reference_converts_from_temporary<int const &, int &>>);
    SUCCEED();
  }
}

namespace {
using value_of = auto (*)() -> int;
using lvalue_of = auto (*)() -> int &;
using xvalue_of = auto (*)() -> int &&;
using long_of = auto (*)() -> long &;
using quiet_lvalue_of = auto (*)() noexcept -> int &;
} // namespace

// libc++ predates [func.require]/2 in std::is_invocable_r, so validating against it skips the rows
// whose answer that rule decides
#if defined(PFN_TEST_VALIDATION) && defined(_LIBCPP_VERSION)
constexpr bool rule_checked = false;
#else
constexpr bool rule_checked = true;
#endif

TEST_CASE("is_invocable_r", "[type_traits][polyfill][is_invocable_r]")
{
  using subject::is_invocable_r;
  using subject::is_invocable_r_v;

  SECTION("reference result")
  {
    // [func.require]/2: a result which would bind the reference to a temporary is not viable
    static_assert(is_invocable_r_v<int const &, lvalue_of>);
    static_assert(is_invocable_r_v<int const &, xvalue_of>);
    static_assert(is_invocable_r_v<int &&, xvalue_of>);
    if constexpr (rule_checked) {
      static_assert(not is_invocable_r_v<int const &, value_of>);
      static_assert(not is_invocable_r_v<int const &, long_of>);
      static_assert(not is_invocable_r_v<int &&, value_of>);
    }
    SUCCEED();
  }

  SECTION("value result")
  {
    static_assert(is_invocable_r_v<int, value_of>);
    static_assert(is_invocable_r_v<long, lvalue_of>);
    static_assert(is_invocable_r_v<void, value_of>);
    static_assert(not is_invocable_r_v<int *, value_of>);
    static_assert(not is_invocable_r_v<int, value_of, int>);
    SUCCEED();
  }

  SECTION("class form")
  {
    static_assert(std::is_base_of_v<std::true_type, is_invocable_r<int, value_of>>);
    static_assert(std::is_base_of_v<std::false_type, is_invocable_r<int *, value_of>>);
    SUCCEED();
  }
}

TEST_CASE("is_nothrow_invocable_r", "[type_traits][polyfill][is_nothrow_invocable_r]")
{
  using subject::is_nothrow_invocable_r;
  using subject::is_nothrow_invocable_r_v;

  static_assert(is_nothrow_invocable_r_v<int const &, quiet_lvalue_of>);
  static_assert(not is_nothrow_invocable_r_v<int const &, lvalue_of>);
  if constexpr (rule_checked)
    static_assert(not is_nothrow_invocable_r_v<long const &, quiet_lvalue_of>); // would bind a temporary
  static_assert(is_nothrow_invocable_r_v<long, quiet_lvalue_of>);
  static_assert(std::is_base_of_v<std::true_type, is_nothrow_invocable_r<int, quiet_lvalue_of>>);
  SUCCEED();
}

#ifndef PFN_TEST_VALIDATION

namespace {
// The emulation answers for the public traits only where the compiler lacks the builtin; naming it
// directly runs it on every compiler. It errs towards reporting a temporary: its deliberate
// divergences from the standard are the reports marked below, and never a temporary missed where
// the library could have seen the binding was not direct.
template <typename T, typename U> constexpr bool constructs = pfn::detail::_emulated_from_temporary<T, U, false>::value;
template <typename T, typename U> constexpr bool converts = pfn::detail::_emulated_from_temporary<T, U, true>::value;
template <typename T, typename U>
constexpr bool emulated = [] {
  static_assert(constructs<T, U> == converts<T, U>);
  return constructs<T, U>;
}();
} // namespace

TEST_CASE("reference_from_temporary emulation", "[type_traits][polyfill][emulation]")
{
  SECTION("prvalue")
  {
    static_assert(emulated<int const &, int>);
    static_assert(emulated<int &&, int>);
    static_assert(emulated<int &&, int const>);
    static_assert(emulated<int const &, int volatile>);
    static_assert(emulated<int const &, long>);
    static_assert(emulated<Text const &, char const *>);
    static_assert(emulated<Base const &, Base>);
    static_assert(emulated<Base const &, Derived>);
    static_assert(emulated<Base &&, Derived>);
    static_assert(emulated<int const &, ByValue>);
    SUCCEED();
  }

  SECTION("xvalue")
  {
    static_assert(not emulated<int const &, int &&>);
    static_assert(not emulated<int &&, int &&>);
    static_assert(emulated<int const &, long &&>);
    static_assert(emulated<int &&, long &&>);
    static_assert(not emulated<Base const &, Derived &&>);
    static_assert(not emulated<Base &&, Derived &&>);
    static_assert(not emulated<int const &, RvalueOnly &&>);
    SUCCEED();
  }

  SECTION("lvalue")
  {
    static_assert(not emulated<int const &, int &>);
    static_assert(not emulated<int const &, int const &>);
    static_assert(emulated<int const &, long &>);
    static_assert(emulated<int const &, double const &>);
    static_assert(not emulated<Base const &, Derived &>);
    static_assert(not emulated<int const &, ByRef &>);
    static_assert(emulated<int const &, ByValue &>);
    static_assert(emulated<int const &, Ambiguous &>);  // the standard's answer is false
    static_assert(emulated<int const &, XvalueOnly &>); // the standard's answer is false
    SUCCEED();
  }

  SECTION("not bindable")
  {
    static_assert(not emulated<int &, int>);
    static_assert(not emulated<int &, long &>);
    static_assert(not converts<Derived const &, Base>);
    // ... unless the compiler direct-initializes a Derived from a Base, as an aggregate: the
    // reference then binds to that temporary
    static_assert(constructs<Derived const &, Base> == std::is_constructible_v<Derived const &, Base>);
    SUCCEED();
  }

  SECTION("reference to array")
  {
    // an array glvalue binds directly
    static_assert(not emulated<int const(&)[2], int (&)[2]>);
    static_assert(not emulated<int const(&)[2], int (&&)[2]>);
    // anything else goes through a temporary array, wherever it binds at all: compilers disagree
    // on which of these bindings are possible, and on whether direct-initialization makes more
    static_assert(converts<int const(&)[2], int[2]> == std::is_convertible_v<int[2], int const(&)[2]>);
    static_assert(constructs<int const(&)[2], int[2]> == std::is_constructible_v<int const(&)[2], int[2]>);
    static_assert(converts<int (&&)[2], int[2]> == std::is_convertible_v<int[2], int (&&)[2]>);
    static_assert(constructs<int (&&)[2], int[2]> == std::is_constructible_v<int (&&)[2], int[2]>);
    static_assert(converts<int const(&)[2], long> == std::is_convertible_v<long, int const(&)[2]>);
    static_assert(constructs<int const(&)[2], long> == std::is_constructible_v<int const(&)[2], long>);
    static_assert(constructs<int const(&)[2], short &> == std::is_constructible_v<int const(&)[2], short &>);
    SUCCEED();
  }

  SECTION("non-reference")
  {
    static_assert(not emulated<int, int>);
    static_assert(not emulated<int, long &>);
    static_assert(not emulated<Base, Derived>);
    SUCCEED();
  }
}

#endif // PFN_TEST_VALIDATION
