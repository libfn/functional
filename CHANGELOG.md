# Changelog

Design history of libfn, newest first. The living documents — [README.md](README.md), [CONTRIBUTING.md](CONTRIBUTING.md), [docs/](docs/) — describe only the present state of the design; when a decision makes an earlier idea obsolete, this file is where the transition is recorded and explained.

## MSVC refuses a temporary for a `pack` reference element — 30 December 2026

`pack<int const&>{42}` no longer compiles with MSVC, as it does not with GCC and Clang. The entry of 19 December excepted MSVC, whose `pack` braces went on binding a reference element to a temporary, and left the element dangling in a returned pack (#463).

The exception was there because MSVC can read a named arithmetic or enumeration constant as a prvalue where brace elision reaches a base which has a constructor. That is still so, and MSVC can now refuse `pack<T const&>{c}` for a `constexpr T c` of such a type, although it is valid; whether it does depends on the form of the initialization and on the compiler version. `as_pack<T const&>(c)` binds the constant with every compiler. GCC and Clang are unaffected.

Refusing valid code is the lesser fault. What MSVC accepts is meant to be a subset of what a conforming compiler accepts, so that code written with MSVC keeps compiling elsewhere, and with an MSVC which reads the constant correctly. The exception broke that, by accepting `pack<int const&>{42}` with MSVC only.

The reject tests in `tests/fn/reject/pack_reference.cpp` are built with MSVC too.

## `just` monadic members never fall back to another cv/ref overload — 26 December 2026

`just<T>::transform` and `and_then` take the shape `choice`'s took on 24 October: unconstrained cv/ref overloads with body-deduced returns, asserting what they require. A callback which does not accept the payload in the operand's own cv/ref category makes the call ill-formed, including in a `requires`-expression. Before, the rvalue overloads dropped out of overload resolution and the `const &` overload took the call, handing the callback an lvalue into a temporary operand, so a lifetime-careful callback refusing rvalues could return a reference which dangled. Pipeline `transform` asks `fn::applicable_transform`, which now answers for a `just` from the payload rather than by probing the member.

Reject tests in `tests/fn/reject/just_monadic.cpp` cover each fallback the members used to take, and the reference-result and result-type rejections which a `requires`-expression could not observe while the members answered as viable.

## `optional<T&>` refuses pack and copack referents — 26 December 2026

`fn::optional<T&>` no longer accepts a `pack` or `copack` referent, matching `just<T&>`. `fn::optional<copack<Ts...>&>` dispatched on its referent's active alternative, and `fn::optional<pack<Ts...>&>` expanded its referent's fields. How a reference to a product or a sum takes part in conjunction, disjunction and grading is unknown, so both are refused; issue #434 discusses the copack case. `pfn::optional<T&>` does not reject them, but `fn` and `pfn` types are not meant to be used together.

## `just` holds lvalue references — 26 December 2026

`just<T&>` now supports lvalue-reference payloads (issue #417), providing an always-engaged counterpart to `optional<T&>`. Referents must be object types other than arrays, in-place type tags, packs, or copacks. Rvalue-reference payloads remain unsupported, as in `optional` and `pack`.

`just<T&>` follows `optional<T&>`: copy assignment and `emplace` rebind, comparisons compare the referents, and `value_type` is `T`. `value()` returns `T&` regardless of the carrier's value category or constness. Callable operations use that same reference, expanding tuple-like referents as `fn::apply` does. `apply_type` tags the payload with `std::in_place_type<T&>`.

There is no default constructor. For an `int x`, `just{x}` still deduces `just<int>`; the explicit type tag in `just(std::in_place_type<int&>, x)` instead deduces `just<int&>`. As for `optional<T&>`, construction and `emplace` refuse a binding to a temporary, an xvalue of the referent type included: `just<int const&>{42}` does not compile.

Composition follows these rules:

- A `transform` callback returning a supported lvalue reference `U&` produces `just<U&>`, referring to the returned object. An rvalue owning `just` rejects such a result: it may refer into the payload, which expires with the carrier. `optional<T>` accepts it, as the standard specifies; `just` deliberately diverges.
- Member and pipeline `and_then` accept callbacks returning `just<U&>`. When every branch of a choice returns the same `just<U&>` type, the result retains that type. Otherwise a `just<U&>` branch joins as the reference alternative `U&`, as an `optional<U&>` branch joins an optional: `{just<int&>, just<long>}` joins to `choice_for<int&, long>`, and `{just<int&>, just<int>}` to `choice_for<int, int&>`.
- The products and sums that `&` and `|` build keep the reference, as they do for `optional<T&>`: `just<int&> & just<double>` is `just<pack<int&, double>>`, `just<int&> | just<int>` is `choice_for<int, int&>`, and `just<void>{} & just<int&>{x}` is `just<pack<int&>>`.
- Copack references remain unsupported. `just<copack<Ts...>&>` would dispatch on the referent's active alternative, introducing control flow based on state the carrier does not own. Issue #434 discusses the tradeoffs and open questions. `transform` also rejects copack-reference results.

## The temporary-detection emulation errs towards refusal — 20 December 2026

Where the compiler lacks the builtins behind `pfn::reference_constructs_from_temporary` and `pfn::reference_converts_from_temporary` (GCC 12, MSVC before Visual Studio 2026 18.6), the library emulates them. The emulation reported a temporary only where one was certain, and so missed two: one created by a class's conversion function returning by value, and one bound by a reference to an array. Everything which asks the traits accepted such a binding there and left the reference dangling: `optional<T&>`, `just<T&>`, the reference alternatives of `copack` and `choice`, the reference elements of `pack`, and `pfn::invoke_r`. Compilers with the builtins refused the same code, so an upgrade broke the build over a bug which had been live all along.

The rule is turned round. A binding is direct only where the library can see that it is, by a reference to `const volatile` making it, and every other possible binding is reported as going through a temporary. Both misses are gone. In exchange the emulation reports a temporary which is not created in two cases, and refuses valid code there: a class whose conversion function returns an xvalue, as `operator int&&()` does, and a class with conversion functions which a reference to volatile finds ambiguous. Both compile once the compiler has the builtins, so what an old compiler accepts is now a subset of what a new one does, and nothing comes to depend on a binding which only the old one allowed.

## A volatile `pack` or `copack` is refused wherever one would be stored — 20 December 2026

A `volatile` or `const volatile` `pack` or `copack` is no longer admitted as a referent of `just<T&>` or `optional<T&>`, as a reference alternative of a `copack`, as an element of a `pack`, by value or by reference, or as the payload of an `optional` or an `expected`. The gates which refuse a reference to a `pack` or a `copack` tested only the unqualified and the `const` type, so a volatile one passed them.

The library operates on neither when it is volatile: `some_pack` and `some_copack` answer `false` for it, it is never expanded into arguments, and it cannot be read. It was therefore stored as an opaque value, and took part in `&` and `|` as one. Nothing useful could be done with it; it is refused so that no code comes to depend on that behaviour. A volatile scalar, or any other volatile type, is unaffected.

Reject tests are in `tests/fn/reject/volatile_shape.cpp`.

## `pack` reference elements never bind to a temporary — 19 December 2026

`pack<int const&>{42}` no longer compiles. The braces of a `pack` are aggregate initialization, which bound a reference element to a temporary without asking the library, and the result dangled once the full-expression ended. The entry of 25 October left that case outside the rule (#463); it is inside now, so every way of making a reference element refuses a temporary, an xvalue of the referent type included, as `optional<T&>` does.

`pack` is still an aggregate. Only the holder of a reference element gained a constructor, with a deleted overload for a temporary; value elements are initialized in place as before, immovable ones included, and a `pack` remains a structural type. A reference to a function binds no temporary and keeps the aggregate holder, so its type still resolves an overload set.

Three consequences:

- A named `pack<int const&> p{42};` was valid, because the language extends the temporary's lifetime to that of `p`. It is refused with the rest: the refusal is decided on types, which cannot tell it from the dangling case.
- A `pack` alternative constructed in place, as in `copack<pack<int const&>>{std::in_place_type<pack<int const&>>, 42}`, is initialized by the same braces and is refused too.
- The binding is judged by `pfn::reference_converts_from_temporary`, as for `optional<T&>` and `copack`. A named `pack<int const&> p{c};`, where `c` converts to `int` by value, used to be kept alive by lifetime extension, and is refused: through the holder's constructor it would dangle.

MSVC is excepted, and behaves as before: its `pack` braces still bind a reference element to a temporary. Where brace elision reaches a base which has a constructor, MSVC reads a named arithmetic or enumeration constant as a prvalue, so `pack<int const&>{c}` for a `constexpr int c` would select the deleted overload, and nothing tells that reading from a real temporary. With MSVC the holder of a reference element therefore stays an aggregate, and `as_pack` with spelled element types remains the spelling which refuses a temporary.

Elsewhere `as_pack` with spelled element types is no longer the only safe spelling of a reference element, as the entry of 25 October on `as_copack` had it.

Reject tests are in `tests/fn/reject/pack_reference.cpp`.

## An rvalue owner gives and does not lend — 19 December 2026

An operation whose callback is handed a piece of a carrier, and whose result is stored in the new carrier, no longer accepts a result which lends when that piece expires with the call: the reference dangled at its first use. `transform` on `just`, on `choice` and over a `copack` side already refused a reference result for this reason, and every other operation was a way around it. The rule is the one Steve Downey's draft for `std::expected<T&, E>` (D4280) states for a reference-holding sum: an owner that is an rvalue can give and cannot lend.

It is one question with two halves, each defined once:

- **A result lends** when it holds a reference: as its payload, as an element of a `pack`, or as an alternative of a `copack`, on either side and whatever the cv qualification. A `pack` or a `copack` returned by value hands over the references it holds.
- **A piece expires** when the carrier is an rvalue and the piece owns something. A piece made of references only — the referent of a `just<T&>`, a reference alternative, a `pack` of references — is a handle, which owns nothing and lends in every value category. A `copack` is asked of each alternative, which the callback is handed alone.

The operations are `transform`, `transform_error`, `and_then`, `or_else`, `recover`, `fail` and `filter`, on every carrier and on a bare `copack`, as members and through the pipeline. `tests/fn/rvalue_owner.cpp` holds each of them against the shapes of a piece, and the reject tests in `tests/fn/reject/` hold the members.

Three limits:

- The rule cannot tell a reference into the piece from one to something which outlives it, and refuses both: call the operation on a named carrier, or return by value.
- It sees through `pack` and `copack`, the algebra's own shapes, and no further. A carrier held as a payload is an opaque value like any other type, so a result such as `expected<just<U&>, E>` is not refused: what it lends is not the library's to see, any more than what a `std::string_view` lends.
- `optional` over a plain value stays a superset of `std::optional`: it keeps a reference returned to `transform` and an `optional<U&>` returned to `and_then`, from an rvalue too. Every other result answers to the rule, and so does an `optional` over a `pack` or a `copack`.

## libfn no longer defines `_HAS_CXX23` on MSVC — 19 December 2026

The CMake targets and Conan recipe used to define `_HAS_CXX23` to suppress the global `unexpected` function in MSVC's `<eh.h>`. That let callers write `unexpected` after `using namespace pfn;` in C++20 mode.

The macro also enabled C++23 code throughout the standard library while the compiler still targeted C++20. With MSVC 19.52, including `pfn/optional.hpp` pulled in `<charconv>` through `<format>` and failed to compile. C++20 callers can now resolve the ambiguity by [qualifying `unexpected` or importing it locally](README.md#msvc-compatibility-note).

CMake now accepts `VALIDATE_CXX23=ON` with MSVC 19.52 or later.

## `as_copack` and `as_choice` are deprecated — 25 October 2026

`as_copack` and `as_choice` are deprecated in favour of naming the type: `copack<int&>{x}` and `choice<int&>{x}` refer to `x`, `copack{x}` and `choice{x}` copy it, and `just{c}` deduces the choice over the alternatives of a copack `c`. The lifts choose between a reference and a copy by the argument's value category, which the call site does not show; the named type shows it, and its constructors refuse a temporary for a reference alternative, as the lifts do. `as_pack` is not deprecated: a `pack`'s braces still bind a reference element to a temporary, which `as_pack` with a spelled reference element refuses, so naming the type would be the less safe spelling until `pack` refuses it too (#463).

## `copack` and `choice` reference alternatives never bind to a temporary — 25 October 2026

A reference alternative refuses a binding to a temporary, which would dangle at once, as `optional<T&>` does (#454, the C++26 rule). The converting constructors of `copack` and `choice` are deleted where the alternative the value selects would bind to a temporary; the `in_place_type` constructors, assignment from a value, `emplace` and the `as_copack`/`as_choice` lifts are constrained. `copack<int const&>{42}`, `copack<int const&>{std::move(x)}` and `choice<int const&>{42}` no longer compile; neither do `optional` or `expected` constructions which would build such a copack. The binding is judged by `pfn::reference_converts_from_temporary`, which inherits its emulation where the compiler lacks the builtin (GCC 12, MSVC before Visual Studio 2026 18.6).

## `copack` and `choice` monadic members never fall back to another cv/ref overload — 24 October 2026

`copack::transform` and `choice`'s `transform` and `and_then` take the shape `pfn`'s monadic members took on 17 October, as `optional` and `expected` `transform` do: unconstrained cv/ref overloads with body-deduced returns, asserting what they require. A callback which does not accept an alternative in the operand's own cv/ref category makes the call ill-formed, including in a `requires`-expression. Before, the rvalue overloads dropped out of overload resolution and the `const &` overload took the call, handing the callback an lvalue into a temporary operand, so a lifetime-careful callback refusing rvalues could return a reference which dangled. Applicability is asked of `fn::applicable_transform` and `fn::applicable_and_then`, which answer from the payload.

Reject tests in `tests/fn/reject/` cover each fallback the members used to take, and the reference-result and result-type rejections which a `requires`-expression could not observe while the members answered as viable.

## `optional` and `expected` `transform` never fall back to another cv/ref overload — 24 October 2026

`fn::optional::transform` and `fn::expected`'s `transform` and `transform_error` drop their trailing `decltype` returns, which removed an overload whose callback did not accept the payload in the operand's own cv/ref category, so that the `const &` overload took a temporary operand. Over a copack value, `copack::transform` then received an lvalue into the temporary. `expected`'s overloads carry the draft's constraints on constructing the unchanged side as `requires`-clauses, so a copy-only error still falls through to `const &&`, as in `pfn`. `optional<T&>::transform`, with a single overload, and the void `expected`'s `transform`, whose callback takes no argument, are unchanged; so are `and_then` and `or_else`.

Reject tests cover each fallback, the copack case, the copy-only fall-through, and the hard error in a `requires`-expression.

## Pipeline `transform` and `transform_error` ask the payload, not the member — 24 October 2026

`fn::applicable_transform` and `fn::applicable_transform_error` decide a `choice`, a copack-valued `optional` or `expected`, and a copack error side from the payload in the operand's own cv/ref category, rather than by probing the member `transform`. The probe let the member's `const &` overload take a temporary operand: a callback refusing an rvalue answered `true` and then received an lvalue into the temporary. A reference result into a temporary operand also answered `true`, and failed only on instantiation. Both now answer `false`. A callback arm taking `auto &` no longer accepts a temporary operand's alternatives; `auto const &` does.

## Void expected monadic noexcept includes callback-result construction — 17 October 2026

The void specialization of `pfn::expected` includes callback-result construction in the conditional `noexcept` of `and_then` and `or_else`. `and_then` also retains its error-construction check. `or_else` has no unchanged value to construct. Throwing copies and moves of reference-returned results propagate, and immovable prvalues retain guaranteed copy elision.

Tests exercise all source cv/ref categories, reference-result copies and moves, and prvalues for both operations. No `fn` wrapper is changed.

## Object expected monadic noexcept includes callback-result construction — 17 October 2026

For non-void `pfn::expected<T, E>`, `and_then` and `or_else` include copying or moving a callback result returned by reference in their conditional `noexcept`. They retain the check for constructing the unchanged error or value. Throwing result construction propagates; immovable prvalue results remain supported through guaranteed copy elision. Constraints and invalid-callback diagnostics are unchanged.

Tests cover result-reference and source cv/ref categories, throwing copies and moves, non-throwing controls, and immovable prvalues.

## Optional monadic noexcept includes callback-result construction — 17 October 2026

`pfn::optional` accounts for constructing the returned optional in the conditional `noexcept` of `and_then` and `or_else`, for owning and reference specializations. A non-throwing callback can return a reference to an optional whose copy or move throws; that exception propagates instead of terminating. The specified constraints and invalid-callback diagnostics are unchanged. Prvalue results retain guaranteed copy elision, including immovable payloads.

Tests cover throwing copies and moves, non-throwing reference results, and immovable prvalues. The `fn` monadic wrappers remain separate work.

## Void expected monadic overloads follow the draft — 17 October 2026

The void specialization of `pfn::expected` uses body-deduced `auto` returns for all four monadic operations. `and_then` and `transform` retain their error-construction constraints; `or_else` and `transform_error` have no constructibility constraint. Invalid callbacks cause hard errors instead of disappearing through the helper's trailing return type.

Compile-failure tests cover nullary callback detection and error callback cv/ref fallback. Preservation tests cover valid copying and error transformations with an immovable original error, including all four source cv/ref categories. Conditional `noexcept` is unchanged.

## Object expected monadic overloads follow the draft — 17 October 2026

The non-void `pfn::expected<T, E>` monadic members use body-deduced `auto` returns and expose the draft's constructibility constraints. Previously helper-based trailing returns also removed overloads for invalid callbacks, allowing a different cv/ref callback to run or a dependent `requires`-expression to return false. Invalid callbacks now cause hard errors after overload selection. Overloads whose unchanged side cannot be constructed still drop out, preserving valid copy fallback.

Compile-failure tests cover all four operations and cv/ref fallback directions, with positive controls and independently checked rejection fixtures. Runtime and constant-evaluation tests preserve constructibility-based fallback. Conditional `noexcept` is unchanged.

## Reference optional monadic declarations match the draft — 17 October 2026

`pfn::optional<T&>::and_then` uses body-deduced `auto`, so a non-invocable callback causes a hard error even in a dependent `requires`-expression. Previously its helper-based trailing return type treated that error as substitution failure. Reference `transform` retains substitution failure through the draft's explicit `optional<remove_cv_t<invoke_result_t<F, T&>>>` return type. Both specializations spell `or_else` with its fixed `optional` return type and keep its specified constraints. Valid calls retain conditional `noexcept`.

Paired compile-failure tests cover reference `and_then` and owning `and_then`/`transform` cv/ref fallback. Each rejection has a normal-build positive control using the same callback fixture.

## `pfn::optional` preserves the selected monadic overload — 17 October 2026

Owning `pfn::optional<T>::transform` and `and_then` reject callbacks that cannot accept the selected payload cv/ref category, as the standard requires. Previously, substitution failure could remove the selected member and allow a different cv/ref overload to run. A callback that explicitly deleted its rvalue overload could consequently borrow from a temporary optional through its lvalue overload and leave a dangling reference.

The members use unconstrained `auto` return types, so invalid invocations produce hard errors rather than falling back. Valid calls retain their conditional `noexcept`, and reference optionals still pass their referents as lvalues.

## Conan selects the C++26 mode with an option — 13 October 2026

The Conan recipe replaces its `fn_cxx26` component with a `cxx26` option, following the review of the Conan Center recipe. CMakeDeps links every component into the `libfn::libfn` aggregate, so linking that target selected `LIBFN_CXX26` and C++26 without the consumer asking. The option makes mode selection explicit; consumers that exchange `fn` types must agree on it because the modes use different ABI namespaces. The profile's `compiler.cppstd` setting now selects C++26 or newer, replacing the CMake build module that supplied that requirement. When `cxx26=True`, `libfn::fn_cxx26` is an alias of `libfn::fn`.

The recipe now uses CMake's install rules to package the headers and provides the same `libfn::version` target as the CMake package.

## Reference holders refuse to bind a temporary — 11 October 2026

`pfn::optional<T&>` and `fn::optional<T&>` reject a construction or `emplace` that would bind the reference to a temporary, as C++26 specifies through `reference_constructs_from_temporary_v`. Previously the polyfill left this guard out, so such constructions compiled and dangled. As in the standard, an xvalue of the referenced type is refused too: `optional<int const &>{std::move(x)}` no longer compiles.

The same rule applies to a `pack` reference element constructed by `as_pack` with spelled element types, or by `append(std::in_place_type<T &>, ...)`. Brace initialization of a `pack` is aggregate initialization and stays outside the rule.

`pfn::invoke_r` is no longer viable where its result would bind a reference `R` to a temporary; libc++ previously accepted such a call. The new `pfn::is_invocable_r` and `pfn::is_nothrow_invocable_r` give this C++23 answer on every standard library.

`fn::apply_r` and the `is_applicable_r` traits ask those traits, so a reference result that would bind a temporary is not applicable, rather than a hard error.

The new `<pfn/type_traits.hpp>` provides `pfn::reference_constructs_from_temporary` and `pfn::reference_converts_from_temporary`. Where the compiler lacks the builtin (GCC 12, MSVC before Visual Studio 2026 18.6), they are emulated without false positives, but miss a temporary created by converting a class source not reference-related to the referenced type, or one bound by a reference to an array.

## A single `conjoin` argument is normalized, a single `disjoin` argument returned by value — 4 October 2026

`conjoin` is the fold of `&` from its unit, so a single argument meets the unit alone; previously the argument itself was returned, as a reference. Now `conjoin(x)` is `pack<int>`, `conjoin(c)` for a `copack_for<A, B>` is `copack_for<pack<A>, pack<B>>`, and `conjoin(o)` for an `optional<int>` is `optional<pack<int>>`; a `void` value stays `void`. The unit of a carrier is of its own kind: `just<void>`, `expected<void, E>`, or an engaged `optional<pack<>>`. The result's shape no longer depends on the number of arguments. `disjoin` returns a single carrier by value. Both previously returned `decltype(arg)`, so `auto &&r = fn::conjoin(42);` dangled.

## Deduction and `conjoin` hold values; `as_copack` and `as_choice` keep references — 4 October 2026

Class template argument deduction for `pack`, `copack`, `just` and `choice` removes only references and cv-qualifiers from each argument. For an lvalue `int x`, `pack{x}` is `pack<int>`; previously it was `pack<int&>`, which `as_pack(x)` still yields. An array or a function is never turned into a pointer: `just{arr}` and `just{f}` fail to compile, where they deduced `just<int*>` and `just<int(*)(int)>`, and `pack{f}` fails where it deduced `pack<int(&)(int)>`. `pack{"abc"}` is `pack<char[4]>`. A function type is refused as a `pack` element and as a `copack` alternative, where it failed inside the library. `conjoin` holds a leading lvalue by value, as `&` holds every further operand: `conjoin(x, y)` is `pack<int, int>`, where it was `pack<int&, int>`; `as_pack(x) & y` keeps the reference.

`as_copack` and `as_choice` preserve the value category, as `as_pack` does: for an lvalue `x`, `as_copack(x)` is `copack<int&>` and `as_choice(x)` is `choice<int&>`; previously both copied. An lvalue the lift cannot refer to is refused rather than copied: `as_copack` of an lvalue `pack` or array, and `as_choice` of an lvalue copack, array or function. `as_choice("hi")`, now refused, was `choice<char const*>`. Move the source, or use deduction, to copy.

## `transform` over a copack keeps lvalue-reference results — 4 October 2026

`transform` and `transform_error` over a copack keep an lvalue-reference result as a reference alternative: an lvalue `copack_for<int, long>` mapped through `[](auto &v) -> auto & { return v; }` yields `copack_for<int&, long&>`; previously the referents were copied into `copack_for<int, long>`. Rvalue-reference results, and references to a `pack` or a `copack`, still enter as values. A reference result that could refer into an argument expiring with the call, previously copied, now fails to compile. For example, `std::move(c).transform([](auto const &v) -> auto const & { return v; })` is refused; return by value instead. `expected`, `optional` and `choice` over a copack follow.

## `|` and `&` keep lvalue-reference payloads — 4 October 2026

The disjunction sums, and the conjunction multiplies, `T&` for an `optional<T&>` operand, rather than its value type `T`. A reference to a `pack` or a `copack`, which is no alternative, still enters the sum as its value, as a `transform` result does. `optional<int&> | optional<long&>` is `optional<copack_for<int&, long&>>`; previously the referents were copied into `optional<copack_for<int, long>>`. `optional<int&> | optional<int>` is `optional<copack_for<int, int&>>`; previously it was `optional<int&>`, bound to the right operand's value, and failed to compile for an rvalue right operand. `optional<int const&> | optional<long>` and `optional<int const> | optional<long>` compile, where they failed inside the operator. Identity-cluster operands follow: `just<int> | optional<int&>` is `choice_for<int, int&>`, where it was `just<int>`. `|` places each value directly into the alternative its payload names, so an lvalue `int` is never ambiguous between alternatives `int` and `int&`.

`optional<int&> & optional<long>` is `optional<pack<int&, long>>`; previously the referent was copied into `optional<pack<int, long>>`. `optional<int const&> & optional<long&>` is `optional<pack<int const&, long&>>`, where the referent's `const` leaked into `optional<pack<int const, long>>`. `just<int> & optional<int&>` is `optional<pack<int, int&>>`, where it was `optional<pack<int, int>>`. `optional<int&> & just<void>` is `optional<pack<int&>>`, no longer the owning `optional<pack<int>>` of the 27 September entry on `&` taking a `void` side.

## `copack` admits lvalue-reference alternatives — 4 October 2026

A `copack` alternative may be an lvalue reference `T&`, held as a pointer to its referent; previously an alternative could not be a reference, and a reference had to be wrapped in a `pack`. `T`, `T&` and `T const&` are distinct alternatives. As with `optional<T&>`, assignment and `emplace` rebind, and comparison compares referents. As from a `pack<T&>`, callables, `get` and `get_ptr` reach the referent as `T&`, or as `T const&` through a `const` copack, whatever its value category. A reference to a `pack` or a `copack` remains refused, as do rvalue references and references to arrays or functions. `choice<T&>` and `expected<copack<T&>, E>` follow.

The converting constructors of `copack` and `choice` and their value assignments consider only the alternatives whose decayed type is the value's own, and select among them as overload resolution selects among functions taking each. For an lvalue `int x`, `copack_for<int, int&>{x}` is ambiguous and rejected; `std::in_place_type<int&>` names the alternative. A `copack_for<int, int const&>` can be built only through `std::in_place_type` or widening, since `int` and `int const&` are ambiguous for every `int` value. `copack{std::in_place_type<int&>, x}` deduces `copack<int&>`.

`and_then` over a copack whose branches return `optional<T&>` and other optionals joins the references into the result's copack, e.g. `optional<copack_for<X&, Y>>`; previously such a branch set was refused.

## `<fn/monadic.hpp>` becomes `<fn/traits.hpp>`; `monadic_invocable` rejects an incomplete functor — 27 September 2026

Replace includes of `<fn/monadic.hpp>` with `<fn/traits.hpp>`; no compatibility header is provided. `some_in_place_type` moves to `<fn/traits.hpp>` and remains available through `<fn/copack.hpp>`.

`monadic_invocable` requires a complete functor type and a complete nested `apply`. Querying a forward-declared library or user-defined functor, or one whose `apply` is only declared, now fails to compile. Previously, its answer could change after the definition, making the program ill-formed with no diagnostic required. Include the functor's defining header before querying.

## `apply` traits reject an incomplete `pack` or `copack` operand — 27 September 2026

`apply`, `apply_r` and their traits reject incomplete `pack` or `copack` operands. Previously, trait queries could cache `false` (or `void` for `apply_result`) even after the type definition became available. Include `<fn/pack.hpp>` or `<fn/copack.hpp>` before querying. `typelist_applicable` still works from template arguments alone.

## `pack` and `copack` operations move to `<fn/algebra.hpp>` — 27 September 2026

`operator&` over `pack` and `copack`, `conjoin`, and `disjoin` move to `<fn/algebra.hpp>`. Include this header when using these operations without a carrier header. The `expected`, `optional`, and `just` headers include it.

`<fn/copack.hpp>` includes `<fn/pack.hpp>`; the reverse dependency is removed. A copack transform returning `void` therefore needs only `<fn/copack.hpp>`. Code using `copack` through `<fn/pack.hpp>` must include `<fn/copack.hpp>` explicitly.

## `&` takes a `void` side as the unit factor `pack<>` — 27 September 2026

`&` treats a `void` value as the unit factor `pack<>`. For example, `expected<int, E> & just<void>` yields `expected<pack<int>, E>`; previously it yielded `expected<int, E>`. This breaking change applies across carrier pairings in either order. Copack values distribute into packs, and `optional<T&> & just<void>` yields an owning `optional<pack<T>>`. Two `void` values still yield `void`.

## `pack::append` builds its result in place — 27 September 2026

`pack::append` constructs the final pack directly. Initializing its base from a temporary could otherwise relocate elements again and terminate if a move threw inside a `noexcept` call. Bracing each aggregate layer also prevents an element's conversion operator from initializing a whole layer in place of the element.

## `transform` over a copack maps a `void` result to `pack<>` — 27 September 2026

`transform` over a copack represents `void` callback results as `pack<>`. Mixed `void` and `int` results yield `copack_for<pack<>, int>`; all-`void` results yield `copack<pack<>>`. This applies through `expected`, `optional` and `choice`, and to `transform_error` over a copack error. Plain error types still reject `void` results. Mutable operands can select a `void` overload where they previously fell back to a valued `const` overload.

Results are converted before spliced arguments expire, fixing a dangling reference. The `noexcept` specification includes the selected overload's explicit result conversion. Rvalues spliced before a `pack` argument are stored by value, fixing a compilation failure.

`expected<void, E>::copack_value()` lifts to `expected<copack<pack<>>, E>`.

## `and_then` joins `void` and valued branches through `pack<>` — 26 September 2026

`and_then` accepts branches returning both `void`-valued and valued `expected` results. For example, `A -> expected<void, E>` and `B -> expected<int, E>` join as `expected<copack_for<pack<>, int>, E>`; this previously failed to compile. An all-`void` join stays `void`.

## `void` recovery joins a value grade as `pack<>` — 26 September 2026

`or_else` accepts a `void`-valued recovery into a copack value side, representing success as `pack<>`. For example, recovering `expected<copack<V>, E>` through `expected<void, G>` yields `expected<copack_for<V, pack<>>, G>`; this previously failed to compile. This also applies to branches over a copack error and pipeline recovery from `optional<copack<V>>`. An all-`void` join stays `void`.

`void` lifts to `copack<pack<>>`, including in `same_value_kind` and pipeline recovery into `optional`. A recovery returned by reference from `optional` has its copy included in the `noexcept` specification.

## Singular copacks support the tuple protocol — 24 September 2026

A `copack` with exactly one alternative supports the tuple protocol: `std::tuple_size_v<copack<T>>` is 1, `std::tuple_element_t<0, copack<T>>` is `T`, and `get<0>` returns the same reference as the index-less `get`. This supports structured bindings and generic code that uses tuple traits with ADL `get`. A structured binding over a singular copack, including a singular choice's `value()`, now binds its alternative. Previously, it bound the public `data` and `index` members.

The protocol is limited to singular copacks. A wider copack selects among different alternative types at run time, so there is no single element type to expose. `copack<>` remains outside the protocol: it has no values, whereas the empty product `pack<>` represents the unit.

For `copack<pack<A, B>>`, the tuple element is the entire `pack`. `fn::apply` still dispatches the copack and passes the pack's fields as separate arguments; `pfn::apply` does not accept copacks.

Both `get` overloads exclude volatile copacks through their constraints. Previously, probing the index-less `get` with a volatile copack could produce an error in its body.

## `choice` becomes `just` over a copack — 21 September 2026

`choice<Ts...>` is now an alias of `just<copack<Ts...>>`. The specialization forwards operations on alternatives to its `copack` payload. The `<fn/choice.hpp>` header is gone; `<fn/just.hpp>` declares `choice`, `choice_for` and `some_choice`.

Version `0.1.0` rejected copack payloads in `just` to avoid duplicating `choice`. The alias now gives both spellings the same type. A `transform` callback returning a nonempty copack produces a choice through the member operation as well as the pipeline operation. The separate pipeline promotion overloads and their `applicable_transform_promote` concept are removed.

Deduction guides on `just` restore value and in-place deduction for the `choice` alias: `choice{42}` deduces `choice<int>`, as does `choice{std::in_place_type<int>, 42}`. `as_choice` lifts a value into a single alternative or wraps a copack as the choice over its alternatives.

The consequences are breaking:

- `some_just` admits a choice, `some_identity` is `some_just` or the identity `expected`, and `same_kind` holds between any two `just`s. Generic code that read `some_just` as a single-branch payload must test the payload.
- `choice::value()` returns the `copack` payload, no longer `*this` as its base, and a choice does not convert to a copack. The copack's alternative-wise surface — construction, assignment, `emplace`, `has_value`, `get_ptr` and the `apply` family — is forwarded instead, and a narrower choice widens into a wider one by construction and assignment.
- The choice comparisons are `just`'s, over the payloads; their `noexcept` follows the alternatives' comparisons instead of being promised unconditionally.
- Member `and_then` accepts `just` results, including choices and `just<void>`. Choice branches may return different `just` types: their payloads form a normalized choice, with returned choices contributing their alternatives and `just<void>` contributing `pack<>`. If the result types agree after cv/ref removal, the result keeps that `just` type. Pipeline `fn::and_then` uses the same payload join when an identity `expected` with a copack payload binds to `just` results.
- For `just<T>` with a non-copack payload, pipeline `transform` rejects callbacks returning a copack reference. The removed promotion overloads copied such results into an owning choice. A choice's per-alternative `transform` still normalizes copack reference results into an owning choice.
- Diagnostics spell `just<copack<...>>`.
- Version `0.2.0-dev` opens the breaking release cycle, with inline ABI namespace `v0_2_dev` (`v0_2_dev_cxx26` in C++26 mode).

## Visual Studio 2022 returns as the MSVC floor — 13 September 2026

Bazel's [minimal version selection](https://bazel.build/external/module#version-selection) can select a later `libfn` release when another dependency requests it, even if the consumer still requests `0.1.0`. Keeping Visual Studio 2022 support avoids requiring those consumers to upgrade their compiler for this reason. Microsoft still [supports Visual Studio 2022](https://learn.microsoft.com/en-us/lifecycle/products/visual-studio-2022).

The build workflow restores C++20 Debug and Release builds and tests on `windows-2022`, alongside the Visual Studio 2026 jobs. **Visual Studio 2022 is again the minimum supported Visual Studio version**, superseding the MSVC change in the entry below. The GCC, Clang and Apple Clang requirements are unchanged.

## Compiler support narrows — 23 August 2026

A supported compiler is one whose upstream still takes fixes: LLVM maintains only its latest major release, and Apple cannot be expected to backport fixes for this library's template-metaprogramming demands into older Xcode toolchains. The floors therefore move to what CI actually proves, obsoleting the `0.1.0` documentation:

- **clang 19 is the minimum supported clang** (was 16); the Linux lanes for clang 16 to 18 retire.
- **Apple Clang 21.0 replaces 16.0**; the macOS 15 CI lanes retire, leaving macOS 26 with Apple Clang, brew clang 21 and gcc 15.
- **Visual Studio 2026 replaces 2022** as the MSVC floor.
- **The clang 15–18 storage-poison workaround is removed** from `fn::optional` and `fn::expected`: the affected paths return their result prvalue directly again, no longer forcing a move around the miscompiled copy-elision.
- **A preprocessor guard refuses clang older than 19** (in `libfn_version.hpp`, included on every entry path, the single header too): the storage-poison miscompile is silent — corrupted values at `-O1` and above, no diagnostic — so affected compilers now fail loudly at inclusion instead of emitting wrong code.

Users on a dropped toolchain can stay on the `0.1.0` release.

## libfn 0.1.0 — 23 August 2026

The first tagged release, described in full by the `0.1.0-rc1` entry below. Changes from `0.1.0-rc1`:

- **The documentation site is versioned**: every release keeps an immutable copy of its docs and single header under `/v<x.y.z>/` ([all versions](https://libfn.org/versions.html)).
- **The single-header release asset carries signed build provenance**, and the README states each distribution channel's contract.
- **The release procedure and version cadence are documented** in CONTRIBUTING; immediately after each tag, `main` opens the next `-dev` cycle under a renamed ABI namespace.
- **Draft pull requests run only the cheap correctness gates**; the full CI matrix returns on ready-for-review.

## libfn 0.1.0-rc1 — 18 August 2026

libfn is a header-only C++20 functional-programming library: `fn`'s monadic composition and types, layered over `pfn`'s C++23/26 vocabulary-type polyfills. The `0.1.0` tag is the first release, opening the versioning contract that SemVer's bare `0.y.z` otherwise leaves informal: a `y` bump is a breaking change (API and/or ABI), a `z` bump stays compatible — and, being header-only, a binary links against exactly one libfn version.

A first release has no prior version to diff against, so this entry presents what the library offers at `0.1.0`.

### The monadic vocabulary

- **Value/error channel pairs**: `and_then`/`or_else`, `transform`/`transform_error`, `inspect`/`inspect_error`.
- **`fail`, `recover` and `filter` round out the set**: force an error, clear one, or test the value.
- **`just`, `choice` and an error-unit `expected`** form one identity cluster around a shared bind.
- **`and_then` and `or_else` join heterogeneous** `expected`/`optional` branches into their lossless superset.
- **The same two verbs also convert directly** between `expected` and `optional` carriers.
- **`value_or` extracts the value or a fallback**; `discard` drops a result kept only for its side effects.
- **`copack_value`, `copack_error`, `as_copack` and `as_pack`** lift plain data into the monadic types.

### The type algebra: pack and copack

- **`pack` is the product**: a move-friendly, tuple-like holder for a fixed set of values.
- **`pack` carries multiple values** through `expected`, `optional`, `choice` and every monadic operation.
- **`pack` supports structured bindings and `std::get`** via the tuple protocol; a nested `pack` element flattens.
- **`pack` compares element-wise**: `==` and lexicographic `<=>`, each computed from the elements' own operators.
- **`copack` is the co-product**: a tagged union; `choice` wraps it with `and_then`, `transform` and `inspect`.
- **`copack<>` is the empty co-product**: uninhabited, the identity grade every error union builds from.
- **The error channel is graded**: sequencing derives each pipeline's exact `copack` of failure modes.
- **`choice::and_then` joins branches** of differing `choice` types into their combined superset.
- **`copack` and `choice` construct an alternative in place**, and assign from a value matching exactly one.
- **`emplace` reconstructs a copack/choice alternative** in place, when assignment itself refuses.

### Multidispatch: apply

- **`apply`/`apply_r` dispatch one callable** across `pack`, `copack`, `choice`, `optional` and `expected` uniformly.
- **`apply_type` and `apply_type_r` add exhaustive**, type-indexed dispatch across all four carriers.
- **Every `apply`-family member takes trailing arguments**, appended after each arm's unpacked content.
- **`fn::overload` builds an ad hoc visitor** by combining several callables into one.
- **`pfn` polyfills the C++26 apply trait family**: `is_applicable`, `is_nothrow_applicable`, `apply_result`.

### Composing pipelines: operator& and operator|

- **`operator&` conjoins two carriers**: values become a `pack`; the leftmost failure supplies the error.
- **`operator|` disjoins two carriers**: the leftmost success wins; both failing keeps every error in a `pack`.
- **`conjoin` and `disjoin` are the n-ary folds** of `&` and `|`.
- **`conjoin` also folds plain data** into a `pack`; a call mixing data and carriers matches nothing.
- **Both operators admit the identity cluster** and compose two ungraded error types directly.

### Standard-library polyfills: pfn

- **`pfn::expected` is a spec-faithful C++20 polyfill** of `std::expected`, plus `has_error()`.
- **`pfn::optional` is a full C++26-shaped polyfill** on C++20: `optional<T&>`, plus a range interface.
- **`fn::expected` and `fn::optional` build on the pfn versions**; `fn` is a strict superset of `pfn`.
- **`unexpected`, `unexpect`, `unexpect_t` and `bad_expected_access`** are available directly in namespace `fn`.
- **`expected` supports move-only value and error types**, in construction, assignment and comparison.

### Correctness guarantees

- **Every monadic operation is concept-constrained, constexpr**, with a computed `noexcept`.
- **The `|` and `&` pipelines carry a verb's computed `noexcept`** through the whole expression.
- **A monadic result is `[[nodiscard]]`**; `discard` spells the deliberate drop.
- **`copack`, `choice`, `optional` and `expected` assign** with the strong exception guarantee, never valueless.
- **Copy/move assignment is trivial** exactly when every held alternative's own assignment is.
- **A constraint asks the question its body performs**: every rejection is substitution-visible.

### Type ordering & ABI stability

- **`fn` and `pfn` live in an ABI-versioned namespace**; a mismatched version fails to link, never collides.
- **Type ordering is total by construction**; a sort-key collision is a compile error.
- **`pfn` keeps one ABI namespace across language modes**; only `fn`'s `copack`/`choice` layout varies by mode.

### Standards, compilers & packaging

- **Targets C++20 as the sole baseline** across every `fn`/`pfn` header; no later standard is required.
- **Supported compilers**: gcc 12+, clang 16+, Apple Clang 16+, and MSVC 2022+.
- **An opt-in `LIBFN_CXX26` mode** switches type ordering onto the standard `std::type_order` (gcc 16+).
- **`libfn::fn_cxx26` selects the mode with one link line**, carrying its define and its C++26 language requirement.
- **Installs as plain header-only CMake**, or as a tested Conan, vcpkg, Nix flake or Bazel module package.
- **Public headers live under** `include/fn` and `include/pfn`.

### Documentation & examples

- **`TYPE_ALGEBRA.md` works the library's type algebra** from first principles.
- **The API reference is generated from Doxygen comments**; the docs site also carries usage guides.
- **Worked examples** — a compiled RPN calculator and a polygon library — show the pipeline end to end.
- **The README's own worked example** is a compiled, tested source file, kept in sync with the prose.

### Project history

- **Project inception**: a handful of direct commits set up the repository, before the pull-request history begins.

### Previous changelog

- The dated entries this summary replaces remain readable at [324f335](https://github.com/libfn/functional/blob/324f3358165be1187fda978e83ba17d3263f25ae/CHANGELOG.md).
