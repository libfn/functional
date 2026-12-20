// Copyright (c) 2024 Bronek Kozicki
//
// Distributed under the ISC License. See accompanying file LICENSE.md
// or copy at https://opensource.org/licenses/ISC

#ifndef INCLUDE_FN_COPACK
#define INCLUDE_FN_COPACK

#include <fn/detail/functional.hpp>
#include <fn/detail/meta.hpp>
#include <fn/detail/traits.hpp>
#include <fn/detail/variadic_union.hpp>
#include <fn/functional.hpp>
#include <fn/pack.hpp>
#include <fn/traits.hpp>
#include <libfn_version.hpp>
#include <pfn/type_traits.hpp>
#include <pfn/utility.hpp>

#include <memory>
#include <type_traits>
#include <utility>

#include <fn/detail/macro_begin.hpp>

namespace fn {
inline namespace LIBFN_VERSION {

/**
 * @brief Checks if a type is a `copack` (with any alternatives, including none)
 *
 * @tparam T Type to check, possibly cv-ref qualified
 */
template <typename T>
concept some_copack = detail::_some_copack<T>;

/**
 * @brief Checks if a type is the empty `copack<>` - the uninhabited zero
 *
 * A carrier side of this type is statically known never to hold a value, which is what renders
 * the operations over that side vacuous.
 *
 * @tparam T Type to check, possibly cv-ref qualified
 */
template <typename T>
concept empty_copack = some_copack<T> && (::std::remove_cvref_t<T>::size == 0);

namespace detail {
// How a reference to a product or a sum takes part in conjunction, disjunction and grading is an open
// question, so neither is admitted as a referent.
template <typename T>
static constexpr bool _is_valid_copack_subtype //
    = (not some_copack<T>)
      && (not some_in_place_type<T>)                            //
      &&(::std::is_lvalue_reference_v<T>                        //
             ? ::std::is_object_v<::std::remove_reference_t<T>> //
                   && (not ::std::is_array_v<::std::remove_reference_t<T>>) && (not some_pack<T>)
             : ::std::is_object_v<T> && ::std::is_same_v<T, ::std::remove_cv_t<T>>);

// The alternative a value selects: overload resolution among functions taking each alternative of the
// value's decayed type, so that a merely convertible value selects nothing; void when nothing is selected.
// A by-value parameter ties with every viable reference binding, so the owning alternative is selected
// exactly where no reference alternative binds - decided here without asking it to copy the value.
template <typename V, typename A>
constexpr inline bool _binds_alternative = ::std::is_reference_v<A> && ::std::is_convertible_v<V, A>
                                           && ::std::is_same_v<::std::remove_cvref_t<A>, ::std::remove_cvref_t<V>>;
template <typename V, typename A, bool = _binds_alternative<V, A>> struct _select_arm {
  struct _never final {};
  static void _select(_never);
};
template <typename V, typename A> struct _select_arm<V, A, true> {
  static auto _select(A) -> ::std::type_identity<A>;
};
template <typename V, typename... As> struct _select_arms : _select_arm<V, As>... {
  using _select_arm<V, As>::_select...;
};
template <typename V, typename... As> struct _selected_alternative {
  using type
      = ::std::conditional_t<(not(... || _binds_alternative<V, As>)) && type_one_of<::std::remove_cvref_t<V>, As...>,
                             ::std::remove_cvref_t<V>, void>;
};
template <typename V, typename... As>
  requires(not type_one_of<::std::remove_cvref_t<V>, As...>)
          && requires { _select_arms<V, As...>::_select(::std::declval<V>()); }
struct _selected_alternative<V, As...> {
  using type = decltype(_select_arms<V, As...>::_select(::std::declval<V>()))::type;
};
template <typename V, typename... As> using _selected_alternative_t = _selected_alternative<V, As...>::type;

struct _apply_autodetect_tag final {};

// Whether comparing an alternative can throw. An alternative the other side does not have is never
// compared, so it cannot throw - and need not even be comparable, which is why this is a guarded
// specialization rather than a disjunction: unlike a requires-clause, a noexcept-specifier is an
// ordinary constant expression, and every operand of its `||` has to be well-formed.
template <typename T, typename... Tx> constexpr inline bool _nothrow_eq_with = true;
template <typename T, typename... Tx>
  requires type_one_of<T, Tx...>
constexpr inline bool _nothrow_eq_with<T, Tx...> = noexcept(::std::declval<::std::remove_reference_t<T> const &>()
                                                            == ::std::declval<::std::remove_reference_t<T> const &>());

template <typename Fn, typename Self, typename T, typename... Args> struct _typelist_select_apply_result;
template <typename Fn, typename Self, template <typename...> typename Tpl, typename... Ts, typename... Args>
struct _typelist_select_apply_result<Fn, Self, Tpl<Ts...>, Args...> {
  using T0 = select_nth_t<0, Ts...>;
  using R0 = ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, T0>, Args...>::type;
  static constexpr bool type_found
      = (...
         && ::std::is_same_v<R0,
                             typename ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>);
  // If every alternative is applicable here, they must all yield the same result type.
  static_assert(not(... && ::fn::detail::_is_applicable<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::value)
                || type_found);
  using type = ::std::conditional_t<type_found, R0, void>;
};

struct _collapsing_copack_tag final {};

namespace _collapsing_copack {
template <typename... Ts> struct typelist;
template <typename... Ts> extern typelist<Ts...> const &typelist_v;

template <typename... Ts, typename T>
auto operator^(typelist<Ts...> const &, typelist<T> const &) -> typelist<Ts..., T> const &;
template <typename... Ts, typename... Us>
auto operator^(typelist<Ts...> const &, typelist<::fn::copack<Us...>> const &) -> typelist<Ts..., Us...> const &;

template <typename... Ts> using flattened = ::std::remove_cvref_t<decltype((typelist_v<> ^ ... ^ typelist_v<Ts>))>;

template <template <typename...> typename Tpl, typename T> struct normalized;
template <template <typename...> typename Tpl, typename... Ts> struct normalized<Tpl, typelist<Ts...>> {
  using type = typename ::fn::detail::normalized<Ts...>::template apply<Tpl>;
};
} // namespace _collapsing_copack

// Reject invalid alternatives before normalization, whose errors would escape SFINAE.
template <bool, template <typename...> typename Tpl, typename... Rs> struct _collapsing_copack_gate {};
template <template <typename...> typename Tpl, typename... Rs> struct _collapsing_copack_gate<true, Tpl, Rs...> {
  using type = _collapsing_copack::normalized<Tpl, _collapsing_copack::flattened<Rs...>>::type;
};

template <typename R> constexpr inline bool _collapsible_result = some_copack<R> || _is_valid_copack_subtype<R>;

// A copack represents void success with pack<>.
template <typename V> using _sum_element_t = ::std::conditional_t<::std::is_void_v<V>, ::fn::pack<>, V>;

// What a callback result contributes to the collapsing copack: an lvalue reference to an admissible
// referent stays a reference, anything else decays to its value
template <typename R>
using _collapsed_t = _sum_element_t<
    ::std::conditional_t<::std::is_lvalue_reference_v<R> && _is_valid_copack_subtype<R>, R, ::std::remove_cvref_t<R>>>;

template <typename Fn, typename Self, typename T, typename... Args> struct _typelist_collapsing_copack;
template <typename Fn, typename Self, template <typename...> typename Tpl, typename... Ts, typename... Args>
struct _typelist_collapsing_copack<Fn, Self, Tpl<Ts...>, Args...>
    : _collapsing_copack_gate<
          (...
           && _collapsible_result<
               _collapsed_t<typename ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>>),
          Tpl,
          _collapsed_t<typename ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>...> {};

template <typename T, typename Fn, typename Self, typename... Args> struct _copack_apply_result final {
  using type = T;
};
template <typename Fn, typename Self, typename... Args>
struct _copack_apply_result<_apply_autodetect_tag, Fn, Self, Args...> final {
  using type = _typelist_select_apply_result<Fn, Self, ::std::remove_cvref_t<Self>, Args...>::type;
};
template <typename Fn, typename Self, typename... Args>
struct _copack_apply_result<_collapsing_copack_tag, Fn, Self, Args...> final
    : _typelist_collapsing_copack<Fn, Self, ::std::remove_cvref_t<Self>, Args...> {};

// Convert results before spliced arguments expire. Keep callback invocability
// unchanged so the injector preserves overload selection.
template <typename To, typename Fn, typename... Args> struct _nothrow_copack_inject : ::std::false_type {};
template <typename To, typename Fn, typename... Args>
  requires ::std::is_void_v<::std::invoke_result_t<Fn, Args...>>
struct _nothrow_copack_inject<To, Fn, Args...>
    : ::std::bool_constant<
          ::std::is_nothrow_invocable_v<Fn, Args...> && ::std::is_nothrow_constructible_v<To, ::fn::pack<>>> {};
template <typename To, typename Fn, typename... Args>
  requires(not ::std::is_void_v<::std::invoke_result_t<Fn, Args...>>) && requires {
    To(::std::in_place_type<_collapsed_t<::std::invoke_result_t<Fn, Args...>>>,
       ::std::invoke(::std::declval<Fn>(), ::std::declval<Args>()...));
  }
struct _nothrow_copack_inject<To, Fn, Args...>
    : ::std::bool_constant<noexcept(To(::std::in_place_type<_collapsed_t<::std::invoke_result_t<Fn, Args...>>>,
                                       ::std::invoke(::std::declval<Fn>(), ::std::declval<Args>()...)))> {};

// An owner that is an rvalue can give and cannot lend. Every operation whose callback is handed a
// piece of a carrier, and whose result is stored in the new one, asks the one question below:
// does the result lend, and does what the callback was handed expire with the call? Each half is
// defined once.
//
// The algebra sees into a payload as far as its own shapes go: a reference, or the elements of a
// pack and the alternatives of a copack, whatever their cv qualification. These two are spliced and
// collapsed into the carrier. Any other type is an opaque value - a carrier held as a payload
// included, which stays atomic - and may lend, or own, what the library cannot see.

// What a payload holds by reference
template <typename T> constexpr inline bool _lent = ::std::is_lvalue_reference_v<T>;
template <typename T>
  requires(not ::std::is_reference_v<T>) && (not ::std::is_same_v<T, ::std::remove_cv_t<T>>)
constexpr inline bool _lent<T> = _lent<::std::remove_cv_t<T>>;
template <typename... Ts> constexpr inline bool _lent<::fn::pack<Ts...>> = (... || _lent<Ts>);
template <typename... Ts> constexpr inline bool _lent<::fn::copack<Ts...>> = (... || _lent<Ts>);

// What a payload holds by value, and so takes with it when it expires
template <typename T> constexpr inline bool _owned = not ::std::is_reference_v<T>;
template <typename T>
  requires(not ::std::is_reference_v<T>) && (not ::std::is_same_v<T, ::std::remove_cv_t<T>>)
constexpr inline bool _owned<T> = _owned<::std::remove_cv_t<T>>;
template <typename... Ts> constexpr inline bool _owned<::fn::pack<Ts...>> = (... || _owned<Ts>);
template <typename... Ts> constexpr inline bool _owned<::fn::copack<Ts...>> = (... || _owned<Ts>);

// Whether an argument handed to a callback expires with the call: it is not an lvalue, and it owns
// something. An rvalue pack of references hands the callback lvalues which outlive it.
template <typename Arg>
constexpr inline bool _expiring = (not ::std::is_lvalue_reference_v<Arg>) && _owned<::std::remove_cvref_t<Arg>>;

// Whether a callback result lends, by what becomes of it. A mapped result becomes the payload of
// its side: a reference which collapses to one, or a pack or a copack holding one. A bound result
// is a carrier, which lends what either of its sides holds by reference.
struct _mapped final {};
struct _bound final {};

template <typename R> constexpr inline bool _carrier_lends = false;
template <typename T> constexpr inline bool _carrier_lends<::fn::just<T>> = _lent<T>;
template <typename T> constexpr inline bool _carrier_lends<::fn::optional<T>> = _lent<T>;
template <typename T, typename E> constexpr inline bool _carrier_lends<::fn::expected<T, E>> = _lent<T> || _lent<E>;

template <typename How, typename R> constexpr inline bool _result_lends = false;
template <typename R>
constexpr inline bool _result_lends<_mapped, R>
    = ::std::is_lvalue_reference_v<_collapsed_t<R>> || _lent<::std::remove_cvref_t<R>>;
template <typename R> constexpr inline bool _result_lends<_bound, R> = _carrier_lends<::std::remove_cvref_t<R>>;

// The question. A reference to something which outlives the call is not told apart from one into
// an expiring argument, and is refused with it: no type tells them apart. The callable is not
// asked either, as optional's transform does not ask it. Asked of a callback already known to be
// applicable on V; a copack is asked of each alternative, which the callback is handed alone.
template <typename How, typename Fn, typename... V>
constexpr inline bool _admissible
    = (not _result_lends<How, typename ::fn::detail::_apply_result<Fn, V...>::type>) || (not(... || _expiring<V>));

template <typename How, typename Fn, typename Self, typename T> constexpr inline bool _admissible_each = false;
template <typename How, typename Fn, typename Self, template <typename...> typename Tpl, typename... Ts>
constexpr inline bool _admissible_each<How, Fn, Self, Tpl<Ts...>>
    = (... && _admissible<How, Fn, apply_const_lvalue_t<Self, Ts>>);

template <typename How, typename Fn, typename V>
  requires _some_copack<::std::remove_cvref_t<V>>
constexpr inline bool _admissible<How, Fn, V> = _admissible_each<How, Fn, V, ::std::remove_cvref_t<V>>;

template <typename Fn, typename... V> constexpr inline bool _admissible_map = _admissible<_mapped, Fn, V...>;
template <typename Fn, typename... V> constexpr inline bool _admissible_bind = _admissible<_bound, Fn, V...>;

// Where the result is converted into a side the carrier already has, as recover, fail and filter
// convert theirs: it lends only if that side can hold a reference
template <typename Side, typename Fn, typename... V>
constexpr inline bool _admissible_into = (not _lent<Side>) || _admissible_map<Fn, V...>;

// copack::transform also takes extra arguments, handed to every alternative's callback. One expires
// unless it is an lvalue, and a pack or a copack among them is spliced through a temporary pack.
template <typename Arg>
constexpr inline bool _expiring_extra = (not ::std::is_lvalue_reference_v<Arg>) || _some_pack<Arg> || _some_copack<Arg>;

template <typename Fn, typename Alt, typename... Args>
constexpr inline bool _admissible_result
    = (not _result_lends<_mapped, typename ::fn::detail::_apply_result<Fn, Alt, Args...>::type>)
      || (not(_expiring<Alt> || ... || _expiring_extra<Args>));
template <typename Fn, typename Self, typename T, typename... Args> constexpr inline bool _admissible_results = false;
template <typename Fn, typename Self, template <typename...> typename Tpl, typename... Ts, typename... Args>
constexpr inline bool _admissible_results<Fn, Self, Tpl<Ts...>, Args...>
    = (... && _admissible_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>);

template <typename To, typename Fn> struct _copack_injector final {
  Fn fn;

  template <typename... Args>
  constexpr auto operator()(Args &&...args) const noexcept(_nothrow_copack_inject<To, Fn, Args...>::value) -> To
    requires ::std::is_invocable_v<Fn, Args...>
  {
    using result = ::std::invoke_result_t<Fn, Args...>;
    if constexpr (::std::is_void_v<result>) {
      ::std::invoke(FWD(fn), FWD(args)...);
      return To{::fn::pack<>{}};
    } else
      return To(::std::in_place_type<_collapsed_t<result>>, ::std::invoke(FWD(fn), FWD(args)...));
  }
};

template <typename To, typename Fn> struct _copack_admission final {
  template <typename... Args>
  auto operator()(Args &&...) const -> To
    requires(::std::is_void_v<::std::invoke_result_t<Fn, Args...>> && ::std::is_constructible_v<To, ::fn::pack<>>)
            || ((not ::std::is_void_v<::std::invoke_result_t<Fn, Args...>>)
                && ::std::is_constructible_v<To,
                                             ::std::in_place_type_t<_collapsed_t<::std::invoke_result_t<Fn, Args...>>>,
                                             ::std::invoke_result_t<Fn, Args...>>)
  {
    ::pfn::unreachable(); // LCOV_EXCL_LINE
  }
};

template <typename To, typename Data, typename Fn, typename... Args>
  requires _typelist_applicable_r<To, _copack_admission<To, Fn &&>, Data &&, Args &&...>
[[nodiscard]] constexpr auto _collapsing_apply(Data &&data, ::std::size_t index, Fn &&fn, Args &&...args) //
    noexcept(_is_nothrow_rts_applicable<To, _copack_injector<To, Fn &&>, Data &&, Args &&...>) -> To
{
  static_assert(_admissible_results<Fn &&, Data &&, ::std::remove_cvref_t<Data>, Args &&...>,
                "a reference result must not refer into an argument which expires with the call");
  return apply_variadic_union<To, ::std::remove_cvref_t<Data>>(FWD(data), index, _copack_injector<To, Fn &&>{FWD(fn)},
                                                               FWD(args)...);
}

// The result type of copack::transform on Cp. Substitution fails cleanly for any other Cp: MSVC
// substitutes into a candidate's return type before checking its constraints, where a non-copack
// would instantiate _copack_apply_result with an undefined base.
template <typename Fn, typename Cp, typename... Args> struct _copack_transform {};
template <typename Fn, typename Cp, typename... Args>
  requires _some_copack<::std::remove_cvref_t<Cp>>
           && requires { typename _copack_apply_result<_collapsing_copack_tag, Fn &&, Cp &&, Args &&...>::type; }
struct _copack_transform<Fn, Cp, Args...> {
  using type = _copack_apply_result<_collapsing_copack_tag, Fn &&, Cp &&, Args &&...>::type;
};
template <typename Fn, typename Cp, typename... Args>
using _copack_transform_t = _copack_transform<Fn, Cp, Args...>::type;

// Everything copack::transform requires of a call on Cp, which it asserts rather than constrains on;
// a pipe gate has no other overload to fall back to, so it may ask this instead of probing the member.
// The empty copack has no transform.
template <typename Fn, typename Cp, typename... Args>
concept _copack_transformable
    = (not empty_copack<Cp>)
      && _typelist_applicable<Fn, Cp, Args &&...> && requires { typename _copack_transform_t<Fn, Cp, Args...>; }
      && _typelist_applicable_r<_copack_transform_t<Fn, Cp, Args...>,
                                _copack_admission<_copack_transform_t<Fn, Cp, Args...>, Fn &&>, Cp &&, Args &&...>
      && _admissible_results<Fn &&, Cp &&, ::std::remove_cvref_t<Cp>, Args &&...>;

struct _joining_superset_tag final {};

// Bind joins the payloads of just results. A choice contributes its alternatives, an ordinary
// just<T> contributes T, and just<void> contributes pack<>. Equal result types after cv/ref
// removal retain their type. Unlike bind, transform keeps a returned choice as a nested value.
namespace _joining_superset {
template <typename... Ts> struct typelist;
template <typename... Ts> extern typelist<Ts...> const &typelist_v;

template <typename... Ts, typename T>
auto operator^(typelist<Ts...> const &, typelist<::fn::just<T>> const &) -> typelist<Ts..., T> const &;
template <typename... Ts>
auto operator^(typelist<Ts...> const &, typelist<::fn::just<void>> const &) -> typelist<Ts..., ::fn::pack<>> const &;
template <typename... Ts, typename... Us>
auto operator^(typelist<Ts...> const &, typelist<::fn::just<::fn::copack<Us...>>> const &)
    -> typelist<Ts..., Us...> const &;

template <typename... Ts> using flattened = ::std::remove_cvref_t<decltype((typelist_v<> ^ ... ^ typelist_v<Ts>))>;

// Whether T is a specialization of the class template Tpl - the kind test the carrier joins below
// ask of each branch result
template <template <typename...> typename Tpl, typename T> constexpr inline bool is_kind = false;
template <template <typename...> typename Tpl, typename... Us> constexpr inline bool is_kind<Tpl, Tpl<Us...>> = true;

template <typename T> struct superset;
template <typename... Ts> struct superset<typelist<Ts...>> {
  using type = ::fn::just<typename ::fn::detail::normalized<Ts...>::template apply<::fn::copack>>;
};
} // namespace _joining_superset

// Rs are the branch results, cv/ref stripped
template <typename... Rs> struct _joining_superset_type {
  using type = _joining_superset::superset<_joining_superset::flattened<Rs...>>::type;
};
template <typename R0, typename... Rs>
  requires(... && ::std::is_same_v<R0, Rs>)
struct _joining_superset_type<R0, Rs...> {
  using type = R0;
};

// An all-just result set uses the join above. Other results must agree in exact type;
// the member then rejects non-just results. Divergent results trigger select's assertion.
template <typename Fn, typename Self, typename T, typename... Args> struct _typelist_joining_superset;
template <typename Fn, typename Self, template <typename...> typename Tpl, typename... Ts, typename... Args>
struct _typelist_joining_superset<Fn, Self, Tpl<Ts...>, Args...>
    : ::std::conditional_t<
          (... && _some_just<typename ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>),
          _joining_superset_type<::std::remove_cvref_t<
              typename ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>...>,
          _typelist_select_apply_result<Fn, Self, Tpl<Ts...>, Args...>> {};

template <typename Fn, typename Self, typename... Args>
struct _copack_apply_result<_joining_superset_tag, Fn, Self, Args...> final
    : _typelist_joining_superset<Fn, Self, ::std::remove_cvref_t<Self>, Args...> {};

template <typename Fn, typename Self, typename T, typename... Args> struct _typelist_type_select_invoke_result;
template <typename Fn, typename Self, template <typename...> typename Tpl, typename... Ts, typename... Args>
struct _typelist_type_select_invoke_result<Fn, Self, Tpl<Ts...>, Args...> {
  using T0 = select_nth_t<0, Ts...>;
  using R0 = ::fn::detail::_invoke_type_result<T0, Fn, apply_const_lvalue_t<Self, T0>, Args...>::type;
  static constexpr bool type_found
      = (...
         && ::std::is_same_v<
             R0, typename ::fn::detail::_invoke_type_result<Ts, Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>);
  // If every alternative is invocable here, they must all yield the same result type.
  static_assert(not(... && ::fn::detail::_is_type_invocable<Ts, Fn, apply_const_lvalue_t<Self, Ts>, Args...>::value)
                || type_found);
  using type = ::std::conditional_t<type_found, R0, void>;
};

template <typename Fn, typename Self, typename T, typename... Args> struct _typelist_type_collapsing_copack;
template <typename Fn, typename Self, template <typename...> typename Tpl, typename... Ts, typename... Args>
struct _typelist_type_collapsing_copack<Fn, Self, Tpl<Ts...>, Args...>
    : _collapsing_copack_gate<
          (...
           && _collapsible_result<::std::remove_cvref_t<
               typename ::fn::detail::_invoke_type_result<Ts, Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>>),
          Tpl,
          ::std::remove_cvref_t<
              typename ::fn::detail::_invoke_type_result<Ts, Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>...> {};

template <typename T, typename Fn, typename Self, typename... Args> struct _copack_invoke_type_result final {
  using type = T;
};
template <typename Fn, typename Self, typename... Args>
struct _copack_invoke_type_result<_apply_autodetect_tag, Fn, Self, Args...> final {
  using type = _typelist_type_select_invoke_result<Fn, Self, ::std::remove_cvref_t<Self>, Args...>::type;
};
template <typename Fn, typename Self, typename... Args>
struct _copack_invoke_type_result<_collapsing_copack_tag, Fn, Self, Args...> final
    : _typelist_type_collapsing_copack<Fn, Self, ::std::remove_cvref_t<Self>, Args...> {};

// _invoke exposes T&& for a non-const rvalue copack and T const& for every other source.
// Model those overloads when checking tagged construction and its exception specification.
template <typename Cp, typename T>
using _invoked_element_t
    = ::std::conditional_t<::std::is_rvalue_reference_v<Cp> && (not ::std::is_const_v<::std::remove_reference_t<Cp>>),
                           T &&, T const &>;
} // namespace detail

/**
 * @brief The canonical coproduct payload: exactly one alternative is present
 *
 * A discriminated union indexed by type, not by position. The alternatives are required to be
 * flat, unique and sorted in the library's total order over types, and an instantiation that
 * diverges - out of order, duplicated, or nested - is ill-formed; spell `copack_for`, which
 * normalizes any list into the canonical form, rather than name that order by hand. Every
 * evaluation of a copack is an exhaustive dispatch: a callback set missing any alternative is
 * rejected at compile time. A structural type when its alternatives are.
 *
 * @tparam Ts The alternatives - flat, unique and sorted in the canonical order
 */
template <typename... Ts> struct copack;

/**
 * @brief The empty copack: the algebra's zero, uninhabited by construction
 *
 * A carrier side of type `copack<>` cannot be engaged. As the identity of the union, it
 * vanishes inside `copack_for`. The special members allow carriers to use it in union storage.
 * `fn::expected` and `fn::optional` instead store a trivially copyable placeholder for such a side,
 * so the non-trivial copy and move constructors of `copack<>` do not prevent trivial carrier copies.
 */
template <> struct copack<> final { // NOSONAR cpp:S3624 no resource to manage
  // A deleted constexpr non-copy/move constructor keeps the type literal for C++20 constexpr carriers.
  // Copy and move are user-provided to prevent implicit lifetime creation and std::bit_cast.
  // Leave the default constructor undeclared: Clang 21's __builtin_is_implicit_lifetime incorrectly
  // accepts a deleted trivial constructor (llvm/llvm-project#161163).
  /**
   * @brief In-place constructor; deleted because there are no alternatives
   */
  template <typename T> constexpr explicit copack(::std::in_place_type_t<T>, auto &&...args) = delete;
  /**
   * @brief Destructor
   */
  constexpr ~copack() noexcept = default;
  /**
   * @brief Copy constructor; unreachable because no source value can exist
   */
  [[noreturn]] copack(copack const &) noexcept { ::pfn::unreachable(); } // LCOV_EXCL_LINE
  /**
   * @brief Move constructor; unreachable because no source value can exist
   */
  [[noreturn]] copack(copack &&) noexcept { ::pfn::unreachable(); } // LCOV_EXCL_LINE
  /**
   * @brief Copy assignment
   */
  constexpr copack &operator=(copack const &) noexcept = default;
  /**
   * @brief Move assignment
   */
  constexpr copack &operator=(copack &&) noexcept = default;

  /**
   * @brief The number of alternatives
   */
  static constexpr ::std::size_t size = 0;
  /**
   * @brief Whether `T` is one of the alternatives
   */
  template <typename T> static constexpr bool has_type = false;
};

/**
 * @brief The storage and operations of a non-empty copack
 *
 * Holds one alternative in a variadic union together with its index. The special members are
 * exactly as trivial, available and nothrow as the alternatives permit; mutation follows the
 * standard's reinit discipline, with the strong exception guarantee and no valueless state.
 *
 * @tparam Ts The alternatives - flat, unique and sorted in the canonical order
 */
template <typename... Ts>
  requires(sizeof...(Ts) > 0)
struct copack<Ts...> {
  static_assert((... && detail::_is_valid_copack_subtype<Ts>));
  static_assert(::std::same_as<typename detail::normalized<Ts...>::template apply<::fn::copack>, copack>);

  /**
   * @brief The union holding the alternatives
   */
  using data_t = detail::variadic_union<Ts...>;
  /**
   * @brief The union holding the active alternative
   */
  data_t data;
  /**
   * @brief The index of the active alternative
   */
  ::std::size_t index;

  /**
   * @brief The number of alternatives
   */
  static constexpr ::std::size_t size = sizeof...(Ts);

  // What copying and moving a copack cost, asked of the storage that performs them - see the concepts
  // in detail/variadic_union.hpp. Everything below is specified and constrained in these terms, so
  // that no declaration has to restate what the storage does, and none can drift from it.
  static constexpr bool _copyable = (... && detail::_makeable<data_t, Ts, Ts const &>);
  static constexpr bool _movable = (... && detail::_makeable<data_t, Ts, Ts>);
  static constexpr bool _nothrow_copyable = (... && detail::_nothrow_makeable<data_t, Ts, Ts const &>);
  static constexpr bool _nothrow_movable = (... && detail::_nothrow_makeable<data_t, Ts, Ts>);

  // Assignment requires of every alternative its own `operator=`, and `_reassign` uses it whenever
  // the incoming alternative is the one already held; a different alternative is replaced by
  // construction, through `_reinit`. Each helper chooses its arm per alternative - so the choice
  // belongs INSIDE the fold: hoisting it out would demand that one arm serve them all, and would
  // reject a copack whose alternatives simply need different ones. The nothrow disjunct is what keeps
  // the strong guarantee without a valueless state - some arm must be unable to lose the value in
  // hand.
  static constexpr bool _copy_assignable
      = (...
         && (::std::is_copy_assignable_v<detail::_union_member_t<Ts>> && detail::_makeable<data_t, Ts, Ts const &>
             && (detail::_nothrow_makeable<data_t, Ts, Ts const &> || detail::_nothrow_makeable<data_t, Ts, Ts>)));
  static constexpr bool _nothrow_copy_assignable = (...
                                                    && (::std::is_nothrow_copy_assignable_v<detail::_union_member_t<Ts>>
                                                        && detail::_nothrow_makeable<data_t, Ts, Ts const &>));
  static constexpr bool _move_assignable
      = (...
         && (::std::is_move_assignable_v<detail::_union_member_t<Ts>> && detail::_nothrow_makeable<data_t, Ts, Ts>));
  static constexpr bool _nothrow_move_assignable
      = (... && ::std::is_nothrow_move_assignable_v<detail::_union_member_t<Ts>>);

  // Each special member is trivial exactly when every alternative permits it, with the gates
  // `std::variant` uses. The trivial arm IS the compiler's defaulted member - for the assignments,
  // member-wise copying of the union's object representation - which for types passing these gates
  // is observationally identical to the general arms: a pure optimization, not different semantics.
  static constexpr bool _trivially_destructible = (... && ::std::is_trivially_destructible_v<Ts>);
  static constexpr bool _trivially_copy_constructible = (... && ::std::is_trivially_copy_constructible_v<Ts>);
  static constexpr bool _trivially_move_constructible = (... && ::std::is_trivially_move_constructible_v<Ts>);
  static constexpr bool _trivially_copy_assignable
      = (...
         && (::std::is_trivially_copy_constructible_v<Ts>
             && ::std::is_trivially_copy_assignable_v<detail::_union_member_t<Ts>>
             && ::std::is_trivially_destructible_v<Ts>));
  static constexpr bool _trivially_move_assignable
      = (...
         && (::std::is_trivially_move_constructible_v<Ts>
             && ::std::is_trivially_move_assignable_v<detail::_union_member_t<Ts>>
             && ::std::is_trivially_destructible_v<Ts>));

  /**
   * @brief The `I`-th alternative in the canonical order
   *
   * @tparam I Index of the alternative
   */
  template <::std::size_t I> using select_nth = detail::select_nth_t<I, Ts...>;

  /**
   * @brief Checks if `T` is one of the alternatives
   *
   * @tparam T Type to look for
   */
  template <typename T> static constexpr bool has_type = data_t::template has_type<T>;

  // Every dispatch below is nothrow exactly when the call on each alternative is: which one runs is
  // a run-time choice, so one throwing alternative is enough to make the whole dispatch throwing.
  template <typename Ret>
  [[nodiscard]] constexpr auto
  _invoke(auto &&fn) const & noexcept(detail::_is_nothrow_rtst_invocable<Ret, decltype(fn), copack const &>)
  {
    return detail::invoke_type_variadic_union<Ret, data_t>(this->data, this->index, FWD(fn));
  }

  template <typename Ret>
  [[nodiscard]] constexpr auto
  _invoke(auto &&fn) && noexcept(detail::_is_nothrow_rtst_invocable<Ret, decltype(fn), copack &&>)
  {
    return detail::invoke_type_variadic_union<Ret, data_t>(::std::move(*this).data, ::std::move(*this).index, FWD(fn));
  }

  template <typename Fn>
  [[nodiscard]] constexpr auto _transform(Fn &&fn) const & noexcept(
      detail::_is_nothrow_rtst_invocable<
          typename detail::_copack_invoke_type_result<detail::_collapsing_copack_tag, Fn &&, copack const &>::type,
          Fn &&, copack const &>) ->
      typename detail::_copack_invoke_type_result<detail::_collapsing_copack_tag, Fn &&, copack const &>::type
  {
    using type = detail::_copack_invoke_type_result<detail::_collapsing_copack_tag, Fn &&, copack const &>::type;
    return detail::invoke_type_variadic_union<type, data_t>(this->data, index, FWD(fn));
  }

  template <typename Fn>
  [[nodiscard]] constexpr auto _transform(Fn &&fn) && noexcept(
      detail::_is_nothrow_rtst_invocable<
          typename detail::_copack_invoke_type_result<detail::_collapsing_copack_tag, Fn &&, copack &&>::type, Fn &&,
          copack &&>) ->
      typename detail::_copack_invoke_type_result<detail::_collapsing_copack_tag, Fn &&, copack &&>::type
  {
    using type = detail::_copack_invoke_type_result<detail::_collapsing_copack_tag, Fn &&, copack &&>::type;
    return detail::invoke_type_variadic_union<type, data_t>(::std::move(*this).data, index, FWD(fn));
  }

  /**
   * @brief Constructs the alternative the value selects
   *
   * The value selects among the alternatives of its own decayed type - such as `T`, `T&` and
   * `T const&` - as overload resolution selects among functions taking each; an ambiguous selection
   * is rejected. A merely convertible non-alternative is rejected too, so interconvertible
   * alternatives never make a resolution puzzle. Explicit exactly where the conversion to that
   * alternative is. Deleted where a reference alternative would bind to a temporary, as
   * `optional<T&>`'s converting constructor is; the binding is judged by
   * `pfn::reference_converts_from_temporary`, inheriting its emulation where the compiler lacks the
   * builtin.
   *
   * @param v Value of one alternative
   */
  template <typename U, typename T = detail::_selected_alternative_t<U, Ts...>>
  constexpr copack(U &&v) // NOSONAR cpp:S1709,S6458 implicit arm of the explicit pair; has_type excludes self
      noexcept(detail::_nothrow_makeable<data_t, T, decltype(v)>)
    requires has_type<T> && (detail::_makeable<data_t, T, decltype(v)>) && (::std::is_convertible_v<decltype(v), T>)
      : data(detail::make_variadic_union<T, data_t>(FWD(v))), index(detail::type_index<T, Ts...>)
  {
  }

  template <typename U, typename T = detail::_selected_alternative_t<U, Ts...>>
  constexpr explicit copack(U &&v) // NOSONAR cpp:S6458 has_type excludes self
      noexcept(detail::_nothrow_makeable<data_t, T, decltype(v)>)
    requires has_type<T> && (detail::_makeable<data_t, T, decltype(v)>) && (not ::std::is_convertible_v<decltype(v), T>)
      : data(detail::make_variadic_union<T, data_t>(FWD(v))), index(detail::type_index<T, Ts...>)
  {
  }

  template <typename U, typename T = detail::_selected_alternative_t<U, Ts...>>
  constexpr explicit(not ::std::is_convertible_v<U &&, T>) copack(U &&v) // NOSONAR cpp:S6458 has_type excludes self
    requires ::std::is_reference_v<T> && ::pfn::reference_converts_from_temporary_v<T, U>
  = delete;

  /**
   * @brief Constructs the alternative `T` in place from the arguments
   *
   * @tparam T The alternative to construct
   * @param args Arguments to construct the alternative from
   */
  template <typename T>
  constexpr explicit copack(::std::in_place_type_t<T>,
                            auto &&...args) noexcept(detail::_nothrow_makeable<data_t, T, decltype(args)...>)
    requires has_type<T> && detail::_makeable<data_t, T, decltype(args)...>
      : data(detail::make_variadic_union<T, data_t>(FWD(args)...)), index(detail::type_index<T, Ts...>)
  {
  }

  /**
   * @brief Widening constructor from a copack over a subset of the alternatives
   *
   * The active alternative relocates into this copack; implicit, as the subset-to-superset
   * direction can never lose information.
   *
   * @param arg The narrower copack
   */
  template <typename... Tx>
  constexpr copack(copack<Tx...> const &arg) // NOSONAR cpp:S1709 implicit widening by design
      noexcept((... && detail::_nothrow_makeable<data_t, Tx, Tx const &>))
    requires detail::is_superset_of<copack, copack<Tx...>> && (not ::std::is_same_v<copack, copack<Tx...>>)
                 && (... && detail::_makeable<data_t, Tx, Tx const &>) && (sizeof...(Tx) > 0)
      : data(FWD(arg).template _invoke<data_t>([]<typename T>(::std::in_place_type_t<T>, auto &&v) -> data_t {
          return detail::make_variadic_union<T, data_t>(detail::_rebound<T>(FWD(v)));
        })),
        index(FWD(arg).template _invoke<::std::size_t>([]<typename T>(::std::in_place_type_t<T>, auto &&) { //
          return detail::type_index<T, Ts...>;
        }))
  {
  }

  /**
   * @brief Widening constructor from a copack over a subset of the alternatives
   */
  template <typename... Tx>
  constexpr copack(copack<Tx...> &&arg) // NOSONAR cpp:S1709 implicit widening by design
      noexcept((... && detail::_nothrow_makeable<data_t, Tx, Tx>))
    requires detail::is_superset_of<copack, copack<Tx...>> && (not ::std::is_same_v<copack, copack<Tx...>>)
                 && (... && detail::_makeable<data_t, Tx, Tx>) && (sizeof...(Tx) > 0)
      : data(FWD(arg).template _invoke<data_t>([]<typename T>(::std::in_place_type_t<T>, auto &&v) -> data_t {
          return detail::make_variadic_union<T, data_t>(FWD(v));
        })),
        index(FWD(arg).template _invoke<::std::size_t>([]<typename T>(::std::in_place_type_t<T>, auto &&) { //
          return detail::type_index<T, Ts...>;
        }))
  {
  }

  /**
   * @brief Widening constructor from a copack whose type is spelled as a tag
   *
   * @param arg The narrower copack
   */
  template <typename... Tx>
  constexpr copack(::std::in_place_type_t<copack<Tx...>>, some_copack auto &&arg) //
      noexcept((... && detail::_nothrow_makeable<data_t, Tx, detail::_invoked_element_t<decltype(arg), Tx>>))
    requires ::std::is_same_v<::std::remove_cvref_t<decltype(arg)>, copack<Tx...>>
                 && detail::is_superset_of<copack, copack<Tx...>> && (sizeof...(Tx) > 0)
                 && (... && detail::_makeable<data_t, Tx, detail::_invoked_element_t<decltype(arg), Tx>>)
      : data(FWD(arg).template _invoke<data_t>([]<typename T>(::std::in_place_type_t<T>, auto &&v) -> data_t {
          return detail::make_variadic_union<T, data_t>(detail::_rebound<T>(FWD(v)));
        })),
        index(FWD(arg).template _invoke<::std::size_t>([]<typename T>(::std::in_place_type_t<T>, auto &&) { //
          return detail::type_index<T, Ts...>;
        }))
  {
  }

  /**
   * @brief Copy constructor; trivial where every alternative's is
   *
   * @param other The copack to copy from
   */
  constexpr copack(copack const &other)
    requires _trivially_copy_constructible
  = default;
  constexpr copack(copack const &other) noexcept(_nothrow_copyable)
    requires(not _trivially_copy_constructible) && _copyable
      : data(detail::invoke_type_variadic_union<data_t, data_t>(            //
            other.data, other.index,                                        //
            []<typename T>(::std::in_place_type_t<T>, auto &&v) -> data_t { //
              return detail::make_variadic_union<T, data_t>(detail::_rebound<T>(v));
            })),
        index(other.index)
  {
  }

  /**
   * @brief Move constructor; trivial where every alternative's is
   *
   * @param other The copack to move from
   */
  constexpr copack(copack &&other)
    requires _trivially_move_constructible
  = default;
  constexpr copack(copack &&other) noexcept(_nothrow_movable)
    requires(not _trivially_move_constructible) && _movable
      : data(detail::invoke_type_variadic_union<data_t, data_t>(            //
            ::std::move(other).data, other.index,                           //
            []<typename T>(::std::in_place_type_t<T>, auto &&v) -> data_t { //
              return detail::make_variadic_union<T, data_t>(FWD(v));
            })),
        index(other.index)
  {
  }

  /**
   * @brief Destructor
   */
  constexpr ~copack()
    requires _trivially_destructible
  = default;
  constexpr ~copack() noexcept
    requires(not _trivially_destructible)
  {
    detail::invoke_type_variadic_union<void, data_t>( //
        this->data, index, [this]<typename T>(::std::in_place_type_t<T>, auto &&) {
          ::std::destroy_at(detail::ptr_variadic_union<T, data_t>(this->data));
        });
  }

  // Replaces the alternative in hand with a `T` built from `args`, mirroring reinit-expected
  // ([expected.object.assign]): a copack always holds one of its alternatives - there is no valueless
  // state to fall back on - so the one it holds is destroyed only once its replacement is certain.
  // Which arm applies is decided per alternative, not for the copack as a whole: a nothrow-copyable one
  // is built straight over the old, and one whose copy can throw is copied into a temporary first,
  // where only its (nothrow) move goes near the storage.
  //
  // The standard's third arm - snapshot the old, roll back on throw - belongs to assignment of the
  // SAME alternative, which is `_reassign`'s job; here the old alternative is a different type, and
  // admitting a snapshot arm would gate the incoming alternative on the outgoing one's movability.
  // An alternative that can be neither built nor moved without throwing is constrained away instead.
  //
  // The arm is chosen by asking the storage what it can do, never by a trait that restates it:
  // `std::is_nothrow_move_constructible_v` asks about `T(T&&)`, the storage performs `T{...}`, and
  // the two can disagree - braced initialization considers initializer-list constructors first, so a
  // type can promise a nothrow move and still throw from `T{std::move(t)}`. Believing that promise
  // here would destroy the old alternative and then fail to replace it.
  template <typename T, typename... Args>
  constexpr void _reinit(Args &&...args) noexcept(detail::_nothrow_makeable<data_t, T, Args...>)
    requires has_type<T> && detail::_makeable<data_t, T, Args...>
             && (detail::_nothrow_makeable<data_t, T, Args...> || detail::_nothrow_makeable<data_t, T, T>)
  {
    if constexpr (detail::_nothrow_makeable<data_t, T, Args...>) {
      ::std::destroy_at(this);
      ::std::construct_at(this, ::std::in_place_type<T>, FWD(args)...);
    } else {
      detail::_union_member_t<T> tmp{FWD(args)...}; // may throw, and the storage is untouched until it cannot
      ::std::destroy_at(this);
      ::std::construct_at(this, ::std::in_place_type<T>, detail::_held<T>(::std::move(tmp))); // cannot throw: see above
    }
  }

  // Assigns the incoming alternative with its own `operator=` when it is the one already held: the
  // arms mirror `_reinit`'s shape, and the third is the standard's snapshot-and-restore - live here,
  // where old and new are the same type, so the constraint that admits the alternative also
  // guarantees its snapshot.
  template <typename T, typename V>
  constexpr void _reassign(V &&v) noexcept(::std::is_nothrow_assignable_v<detail::_union_member_t<T> &, V>)
  {
    auto *held = detail::ptr_variadic_union<T, data_t>(this->data);
    if constexpr (::std::is_nothrow_assignable_v<detail::_union_member_t<T> &, V>) {
      *held = FWD(v);
    } else if constexpr (::std::is_nothrow_assignable_v<T &, T>) {
      T tmp{FWD(v)}; // may throw, and the value in hand is untouched until it cannot
      *held = ::std::move(tmp);
    } else if constexpr (detail::_nothrow_makeable<data_t, T, T>) {
      T snap{::std::move(*held)};
      try {
        *held = FWD(v);
      } catch (...) {
        ::std::destroy_at(this);
        ::std::construct_at(this, ::std::in_place_type<T>, ::std::move(snap)); // cannot throw: see above
        throw;
      }
    } else {
      T snap{*held}; // the copy that cannot throw, where the move is the one that can
      try {
        *held = FWD(v);
      } catch (...) {
        ::std::destroy_at(this);
        ::std::construct_at(this, ::std::in_place_type<T>, snap); // restored by that same nothrow copy
        throw;
      }
    }
  }

  /**
   * @brief Copy assignment, with the strong exception guarantee
   *
   * @param other The copack to copy from
   * @return Reference to `*this`
   */
  // Assignment requires of every alternative its own `operator=`, and uses it when the incoming
  // alternative is the one already held; a different alternative is replaced by construction, as
  // [variant.assign] does. A copack therefore no longer offers an operation its alternative refuses -
  // a pack holding a reference deletes assignment precisely because C++ cannot rebind a reference,
  // and destroy-and-reconstruct would synthesize exactly that.
  constexpr copack &operator=(copack const &other)
    requires _trivially_copy_assignable
  = default;
  constexpr copack &operator=(copack const &other) noexcept(_nothrow_copy_assignable)
    requires(not _trivially_copy_assignable) && _copy_assignable
  {
    if (this != &other) {
      if (index == other.index) {
        detail::invoke_type_variadic_union<void, data_t>( //
            other.data, other.index, [this]<typename T>(::std::in_place_type_t<T>, auto &&v) {
              this->template _reassign<T>(detail::_rebound<T>(v));
            });
      } else {
        detail::invoke_type_variadic_union<void, data_t>( //
            other.data, other.index, [this]<typename T>(::std::in_place_type_t<T>, auto &&v) {
              this->template _reinit<T>(detail::_rebound<T>(v));
            });
      }
    }
    return *this;
  }

  /**
   * @brief Move assignment, with the strong exception guarantee
   *
   * @param other The copack to move from
   * @return Reference to `*this`
   */
  // The nothrow move construction is still demanded - `_reinit`'s replacement arm and `_reassign`'s
  // snapshot both rest on it - but the operator itself is only as nothrow as the alternatives' own
  // move assignment. Where moving can throw, a nothrow-copy-assignable copack is still assignable from
  // an rvalue, by copy.
  constexpr copack &operator=(copack &&other)
    requires _trivially_move_assignable
  = default;
  constexpr copack &operator=(copack &&other) noexcept(_nothrow_move_assignable)
    requires(not _trivially_move_assignable) && _move_assignable
  {
    if (this != &other) {
      if (index == other.index) {
        detail::invoke_type_variadic_union<void, data_t>( //
            ::std::move(other).data, other.index,
            [this]<typename T>(::std::in_place_type_t<T>, auto &&v) { this->template _reassign<T>(FWD(v)); });
      } else {
        detail::invoke_type_variadic_union<void, data_t>( //
            ::std::move(other).data, other.index,
            [this]<typename T>(::std::in_place_type_t<T>, auto &&v) { this->template _reinit<T>(FWD(v)); });
      }
    }
    return *this;
  }

  /**
   * @brief Widening copy assignment from a copack over a subset of the alternatives
   *
   * @param arg The narrower copack
   * @return Reference to `*this`
   */
  // Constrained on the alternatives the source can actually deliver, like the widening
  // constructors: routing through construction and same-type assignment would let an uninvolved
  // alternative of the destination forbid the assignment, and would build a whole temporary copack.
  // The incoming alternative is assigned in place when it is the one held, and replaces it by
  // construction otherwise, exactly as the same-type operator= does.
  template <typename... Tx>
  constexpr copack &operator=(copack<Tx...> const &arg) //
      noexcept((...
                && (::std::is_nothrow_copy_assignable_v<detail::_union_member_t<Tx>>
                    && detail::_nothrow_makeable<data_t, Tx, Tx const &>)))
    requires detail::is_superset_of<copack, copack<Tx...>> && (not ::std::is_same_v<copack, copack<Tx...>>)
             && (...
                 && (::std::is_copy_assignable_v<detail::_union_member_t<Tx>>
                     && detail::_makeable<data_t, Tx, Tx const &>
                     && (detail::_nothrow_makeable<data_t, Tx, Tx const &>
                         || detail::_nothrow_makeable<data_t, Tx, Tx>)))
             && (sizeof...(Tx) > 0)
  {
    arg.template _invoke<void>([this]<typename T>(::std::in_place_type_t<T>, auto &&v) {
      if (this->index == detail::type_index<T, Ts...>)
        this->template _reassign<T>(detail::_rebound<T>(v));
      else
        this->template _reinit<T>(detail::_rebound<T>(v));
    });
    return *this;
  }

  /**
   * @brief Widening move assignment from a copack over a subset of the alternatives
   *
   * @param arg The narrower copack
   * @return Reference to `*this`
   */
  template <typename... Tx>
  constexpr copack &operator=(copack<Tx...> &&arg) //
      noexcept((... && ::std::is_nothrow_move_assignable_v<detail::_union_member_t<Tx>>))
    requires detail::is_superset_of<copack, copack<Tx...>> && (not ::std::is_same_v<copack, copack<Tx...>>)
             && (...
                 && (::std::is_move_assignable_v<detail::_union_member_t<Tx>>
                     && detail::_nothrow_makeable<data_t, Tx, Tx>))
             && (sizeof...(Tx) > 0)
  {
    ::std::move(arg).template _invoke<void>([this]<typename T>(::std::in_place_type_t<T>, auto &&v) {
      if (this->index == detail::type_index<T, Ts...>)
        this->template _reassign<T>(FWD(v));
      else
        this->template _reinit<T>(FWD(v));
    });
    return *this;
  }

  /**
   * @brief Assignment from a value of one alternative, with the strong exception guarantee
   *
   * @param v Value of one alternative
   * @return Reference to `*this`
   */
  // Takes a value of exactly one alternative, as the converting constructors do - never
  // std::variant's converting-assignment resolution, so a convertible non-alternative stays
  // rejected and interconvertible alternatives never make a resolution puzzle. The one route
  // otherwise - converting constructor, then whole-copack assignment - builds a temporary copack and
  // lets an uninvolved alternative forbid the assignment; this overload consults only the
  // alternative involved, assigning in place when it is the one held and replacing by
  // construction otherwise.
  template <typename U, typename T = detail::_selected_alternative_t<U, Ts...>>
  constexpr copack &operator=(U &&v) //
      noexcept(::std::is_nothrow_assignable_v<detail::_union_member_t<T> &, decltype(v)>
               && detail::_nothrow_makeable<data_t, T, decltype(v)>)
    requires has_type<T> && ::std::is_assignable_v<detail::_union_member_t<T> &, decltype(v)>
             && detail::_makeable<data_t, T, decltype(v)>
             && (detail::_nothrow_makeable<data_t, T, decltype(v)> || detail::_nothrow_makeable<data_t, T, T>)
  {
    if (index == detail::type_index<T, Ts...>)
      this->template _reassign<T>(FWD(v));
    else
      this->template _reinit<T>(FWD(v));
    return *this;
  }

  /**
   * @brief Destroys the alternative held and constructs a `T` from the arguments, with the strong
   *        exception guarantee
   *
   * @tparam T The alternative to construct
   * @param args Arguments to construct the new alternative from
   * @return Reference to the new alternative
   */
  // The mutation path for alternatives that do not support assignment: destroy-and-reconstruct,
  // requested at the call site by name, constructing a new `T` rather than claiming an assignment
  // the type refused. Always reconstructs, also when `T` is the alternative already held -
  // assign-when-same is `operator=`'s meaning and stays there - so the constraint asks about `T`
  // alone: the outgoing alternative is only destroyed, whatever its own traits. Arguments that
  // refer into the alternative held will dangle, as with std::optional's and std::variant's
  // emplace.
  template <typename T>
  constexpr T &emplace(auto &&...args) //
      noexcept(detail::_nothrow_makeable<data_t, T, decltype(args)...>)
    requires has_type<T> && detail::_makeable<data_t, T, decltype(args)...>
             && (detail::_nothrow_makeable<data_t, T, decltype(args)...> || detail::_nothrow_makeable<data_t, T, T>)
  {
    this->template _reinit<T>(FWD(args)...);
    return detail::_held<T>(*detail::ptr_variadic_union<T, data_t>(this->data));
  }

  /**
   * @brief Checks if `T` is the active alternative
   *
   * @tparam T The alternative to ask about
   * @return Whether `T` is the alternative held
   */
  template <typename T>
    requires has_type<T>
  [[nodiscard]] constexpr bool has_value(::std::in_place_type_t<T> = ::std::in_place_type<T>) const noexcept
  {
    return detail::invoke_type_variadic_union<bool, data_t>( //
        this->data, index,
        []<typename U>(::std::in_place_type_t<U>, auto &&) constexpr -> bool { return ::std::is_same_v<T, U>; });
  }

  /**
   * @brief Pointer to the alternative `T` - to the referent, for a reference alternative - or `nullptr`
   *        where it is not the one held
   *
   * The escape hatch for direct access: unlike `apply`, no dispatch and no exhaustiveness - the
   * caller names one alternative and tests the result.
   *
   * @tparam T The alternative to access
   * @return Pointer to the alternative, or `nullptr`
   */
  template <typename T>
    requires has_type<T>
  [[nodiscard]] constexpr auto get_ptr(::std::in_place_type_t<T> = ::std::in_place_type<T>) noexcept
      -> ::std::add_pointer_t<T>
  {
    return has_value(::std::in_place_type<T>)
               ? ::std::addressof(detail::_held<T>(*detail::ptr_variadic_union<T, data_t>(data)))
               : nullptr;
  }

  template <typename T>
    requires has_type<T>
  [[nodiscard]] constexpr auto get_ptr(::std::in_place_type_t<T> = ::std::in_place_type<T>) const noexcept
      -> ::std::add_pointer_t<::std::remove_reference_t<T> const>
  {
    return has_value(::std::in_place_type<T>)
               ? ::std::addressof(detail::_held<T>(*detail::ptr_variadic_union<T, data_t>(data)))
               : nullptr;
  }

  /**
   * @brief Eliminates the copack: the active alternative routes into the callable
   *
   * The dispatch is exhaustive - every alternative must have a viable arm, selected by ordinary
   * overload resolution - and the result type is deduced, so all alternatives must yield the same
   * one; `apply_r` serves where they differ. A tuple-like alternative is unpacked one level into
   * its elements, and trailing arguments follow the content.
   *
   * @param fn Callable applied on the active alternative; `fn::overload` fuses arms into one
   * @param args Additional arguments, appended after the alternative's content
   * @return The callable's result
   */
  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply(Fn &&fn, Args &&...args) & noexcept(
      detail::_is_nothrow_rts_applicable<
          typename detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack &, Args &&...>::type,
          Fn &&, copack &, Args &&...>) ->
      typename detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack &, Args &&...>::type
    requires typelist_applicable<Fn, copack &, Args &&...>
  {
    using type = detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack &, Args &&...>::type;
    return detail::apply_variadic_union<type, data_t>(this->data, index, FWD(fn), FWD(args)...);
  }

  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply(Fn &&fn, Args &&...args) const & noexcept(
      detail::_is_nothrow_rts_applicable<
          typename detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack const &, Args &&...>::type,
          Fn &&, copack const &, Args &&...>) ->
      typename detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack const &, Args &&...>::type
    requires typelist_applicable<Fn, copack const &, Args &&...>
  {
    using type = detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack const &, Args &&...>::type;
    return detail::apply_variadic_union<type, data_t>(this->data, index, FWD(fn), FWD(args)...);
  }

  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply(Fn &&fn, Args &&...args) && noexcept(
      detail::_is_nothrow_rts_applicable<
          typename detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack &&, Args &&...>::type,
          Fn &&, copack &&, Args &&...>) ->
      typename detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack &&, Args &&...>::type
    requires typelist_applicable<Fn, copack &&, Args &&...>
  {
    using type = detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack &&, Args &&...>::type;
    return detail::apply_variadic_union<type, data_t>(::std::move(*this).data, index, FWD(fn), FWD(args)...);
  }

  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply(Fn &&fn, Args &&...args) const && noexcept(
      detail::_is_nothrow_rts_applicable<typename detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&,
                                                                               copack const &&, Args &&...>::type,
                                         Fn &&, copack const &&, Args &&...>) ->
      typename detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack const &&, Args &&...>::type
    requires typelist_applicable<Fn, copack const &&, Args &&...>
  {
    using type = detail::_copack_apply_result<detail::_apply_autodetect_tag, Fn &&, copack const &&, Args &&...>::type;
    return detail::apply_variadic_union<type, data_t>(::std::move(*this).data, index, FWD(fn), FWD(args)...);
  }

  /**
   * @brief Eliminates the copack, converting each branch's result to `Ret`
   *
   * The escape from result-type convergence: every alternative converts implicitly into its
   * parent copack, so `apply_r` targeting a `copack_for` of the branch results accepts branches
   * that disagree.
   *
   * @tparam Ret Type the results convert to
   * @param fn Callable applied on the active alternative; `fn::overload` fuses arms into one
   * @param args Additional arguments, appended after the alternative's content
   * @return The callable's result, converted to `Ret`
   */
  template <typename Ret, typename Fn, typename... Args>
  [[nodiscard]] constexpr auto
  apply_r(Fn &&fn, Args &&...args) & noexcept(detail::_is_nothrow_rts_applicable<Ret, Fn &&, copack &, Args &&...>)
      -> Ret
    requires typelist_applicable_r<Ret, Fn, copack &, Args &&...>
  {
    using type = detail::_copack_apply_result<Ret, Fn &&, copack &, Args &&...>::type;
    return detail::apply_variadic_union<type, data_t>(this->data, index, FWD(fn), FWD(args)...);
  }

  template <typename Ret, typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply_r(Fn &&fn, Args &&...args) const & noexcept(
      detail::_is_nothrow_rts_applicable<Ret, Fn &&, copack const &, Args &&...>) -> Ret
    requires typelist_applicable_r<Ret, Fn, copack const &, Args &&...>
  {
    using type = detail::_copack_apply_result<Ret, Fn &&, copack const &, Args &&...>::type;
    return detail::apply_variadic_union<type, data_t>(this->data, index, FWD(fn), FWD(args)...);
  }

  template <typename Ret, typename Fn, typename... Args>
  [[nodiscard]] constexpr auto
  apply_r(Fn &&fn, Args &&...args) && noexcept(detail::_is_nothrow_rts_applicable<Ret, Fn &&, copack &&, Args &&...>)
      -> Ret
    requires typelist_applicable_r<Ret, Fn, copack &&, Args &&...>
  {
    using type = detail::_copack_apply_result<Ret, Fn &&, copack &&, Args &&...>::type;
    return detail::apply_variadic_union<type, data_t>(::std::move(*this).data, index, FWD(fn), FWD(args)...);
  }

  template <typename Ret, typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply_r(Fn &&fn, Args &&...args) const && noexcept(
      detail::_is_nothrow_rts_applicable<Ret, Fn &&, copack const &&, Args &&...>) -> Ret
    requires typelist_applicable_r<Ret, Fn, copack const &&, Args &&...>
  {
    using type = detail::_copack_apply_result<Ret, Fn &&, copack const &&, Args &&...>::type;
    return detail::apply_variadic_union<type, data_t>(::std::move(*this).data, index, FWD(fn), FWD(args)...);
  }

  /**
   * @brief Eliminates the copack, keyed by the alternative's type
   *
   * The active arm receives `std::in_place_type<T>` for the alternative held, followed by its
   * content - a tuple-like alternative's elements form is the row's one signature - so the handler
   * knows which injection placed the value, even where C++'s implicit conversions would conflate
   * the payloads.
   *
   * @param fn Callable applied on the tag and the alternative's content
   * @param args Additional arguments, appended after the content
   * @return The callable's result
   */
  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply_type(Fn &&fn, Args &&...args) & noexcept(
      detail::_is_nothrow_rtst_invocable<
          typename detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>,
                                                      copack &, Args &&...>::type,
          detail::_apply_type_fn<Fn>, copack &, Args &&...>) ->
      typename detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>, copack &,
                                                  Args &&...>::type
    requires detail::_typelist_type_invocable<detail::_apply_type_fn<Fn>, copack &, Args &&...>
  {
    using type = detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>, copack &,
                                                    Args &&...>::type;
    return detail::invoke_type_variadic_union<type, data_t>(this->data, index, detail::_apply_type_fn<Fn>{FWD(fn)},
                                                            FWD(args)...);
  }

  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply_type(Fn &&fn, Args &&...args) const & noexcept(
      detail::_is_nothrow_rtst_invocable<
          typename detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>,
                                                      copack const &, Args &&...>::type,
          detail::_apply_type_fn<Fn>, copack const &, Args &&...>) ->
      typename detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>,
                                                  copack const &, Args &&...>::type
    requires detail::_typelist_type_invocable<detail::_apply_type_fn<Fn>, copack const &, Args &&...>
  {
    using type = detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>,
                                                    copack const &, Args &&...>::type;
    return detail::invoke_type_variadic_union<type, data_t>(this->data, index, detail::_apply_type_fn<Fn>{FWD(fn)},
                                                            FWD(args)...);
  }

  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply_type(Fn &&fn, Args &&...args) && noexcept(
      detail::_is_nothrow_rtst_invocable<
          typename detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>,
                                                      copack &&, Args &&...>::type,
          detail::_apply_type_fn<Fn>, copack &&, Args &&...>) ->
      typename detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>, copack &&,
                                                  Args &&...>::type
    requires detail::_typelist_type_invocable<detail::_apply_type_fn<Fn>, copack &&, Args &&...>
  {
    using type = detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>,
                                                    copack &&, Args &&...>::type;
    return detail::invoke_type_variadic_union<type, data_t>(::std::move(*this).data, index,
                                                            detail::_apply_type_fn<Fn>{FWD(fn)}, FWD(args)...);
  }

  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply_type(Fn &&fn, Args &&...args) const && noexcept(
      detail::_is_nothrow_rtst_invocable<
          typename detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>,
                                                      copack const &&, Args &&...>::type,
          detail::_apply_type_fn<Fn>, copack const &&, Args &&...>) ->
      typename detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>,
                                                  copack const &&, Args &&...>::type
    requires detail::_typelist_type_invocable<detail::_apply_type_fn<Fn>, copack const &&, Args &&...>
  {
    using type = detail::_copack_invoke_type_result<detail::_apply_autodetect_tag, detail::_apply_type_fn<Fn>,
                                                    copack const &&, Args &&...>::type;
    return detail::invoke_type_variadic_union<type, data_t>(::std::move(*this).data, index,
                                                            detail::_apply_type_fn<Fn>{FWD(fn)}, FWD(args)...);
  }

  /**
   * @brief Eliminates the copack, keyed by the alternative's type, converting the result to `Ret`
   *
   * @tparam Ret Type the results convert to
   * @param fn Callable applied on the tag and the alternative's content
   * @param args Additional arguments, appended after the content
   * @return The callable's result, converted to `Ret`
   */
  template <typename Ret, typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply_type_r(Fn &&fn, Args &&...args) & noexcept(
      detail::_is_nothrow_rtst_invocable<Ret, detail::_apply_type_fn<Fn>, copack &, Args &&...>) -> Ret
    requires detail::_typelist_type_invocable_r<Ret, detail::_apply_type_fn<Fn>, copack &, Args &&...>
  {
    using type = detail::_copack_invoke_type_result<Ret, detail::_apply_type_fn<Fn>, copack &, Args &&...>::type;
    return detail::invoke_type_variadic_union<type, data_t>(this->data, index, detail::_apply_type_fn<Fn>{FWD(fn)},
                                                            FWD(args)...);
  }

  template <typename Ret, typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply_type_r(Fn &&fn, Args &&...args) const & noexcept(
      detail::_is_nothrow_rtst_invocable<Ret, detail::_apply_type_fn<Fn>, copack const &, Args &&...>) -> Ret
    requires detail::_typelist_type_invocable_r<Ret, detail::_apply_type_fn<Fn>, copack const &, Args &&...>
  {
    using type = detail::_copack_invoke_type_result<Ret, detail::_apply_type_fn<Fn>, copack const &, Args &&...>::type;
    return detail::invoke_type_variadic_union<type, data_t>(this->data, index, detail::_apply_type_fn<Fn>{FWD(fn)},
                                                            FWD(args)...);
  }

  template <typename Ret, typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply_type_r(Fn &&fn, Args &&...args) && noexcept(
      detail::_is_nothrow_rtst_invocable<Ret, detail::_apply_type_fn<Fn>, copack &&, Args &&...>) -> Ret
    requires detail::_typelist_type_invocable_r<Ret, detail::_apply_type_fn<Fn>, copack &&, Args &&...>
  {
    using type = detail::_copack_invoke_type_result<Ret, detail::_apply_type_fn<Fn>, copack &&, Args &&...>::type;
    return detail::invoke_type_variadic_union<type, data_t>(::std::move(*this).data, index,
                                                            detail::_apply_type_fn<Fn>{FWD(fn)}, FWD(args)...);
  }

  template <typename Ret, typename Fn, typename... Args>
  [[nodiscard]] constexpr auto apply_type_r(Fn &&fn, Args &&...args) const && noexcept(
      detail::_is_nothrow_rtst_invocable<Ret, detail::_apply_type_fn<Fn>, copack const &&, Args &&...>) -> Ret
    requires detail::_typelist_type_invocable_r<Ret, detail::_apply_type_fn<Fn>, copack const &&, Args &&...>
  {
    using type = detail::_copack_invoke_type_result<Ret, detail::_apply_type_fn<Fn>, copack const &&, Args &&...>::type;
    return detail::invoke_type_variadic_union<type, data_t>(::std::move(*this).data, index,
                                                            detail::_apply_type_fn<Fn>{FWD(fn)}, FWD(args)...);
  }

  /**
   * @brief Maps the alternatives, the branch results forming a new normalized copack
   *
   * The self-flattening map: the callable is dispatched exhaustively, and the branch results -
   * heterogeneous types allowed, a copack result dissolving into the set, a `void` one entering as
   * `pack<>`, an lvalue reference staying one where a copack can hold it - flatten, deduplicate and
   * sort into the `copack_for` of them all. Each alternative is handed over in `*this`'s cv/ref
   * category, a reference alternative as its referent; where the callable does not accept one, the
   * call is ill-formed. A kept reference requires the alternative and `args` to be lvalues, none of
   * `args` a pack or a copack.
   *
   * @param fn Callable applied on the active alternative; `fn::overload` fuses arms into one
   * @param args Additional arguments, appended after the alternative's content
   * @return A copack of the normalized branch-result set, holding the active branch's result
   */
  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto transform(Fn &&fn, Args &&...args) & noexcept(
      detail::_is_nothrow_rts_applicable<
          typename detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&, copack &, Args &&...>::type,
          detail::_copack_injector<
              typename detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&, copack &, Args &&...>::type,
              Fn &&>,
          copack &, Args &&...>)
  {
    static_assert(typelist_applicable<Fn, copack &, Args &&...>);
    using type = detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&, copack &, Args &&...>::type;
    return detail::_collapsing_apply<type>(this->data, index, FWD(fn), FWD(args)...);
  }

  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto transform(Fn &&fn, Args &&...args) const & noexcept(
      detail::_is_nothrow_rts_applicable<
          typename detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&, copack const &,
                                                Args &&...>::type,
          detail::_copack_injector<typename detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&,
                                                                         copack const &, Args &&...>::type,
                                   Fn &&>,
          copack const &, Args &&...>)
  {
    static_assert(typelist_applicable<Fn, copack const &, Args &&...>);
    using type = detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&, copack const &, Args &&...>::type;
    return detail::_collapsing_apply<type>(this->data, index, FWD(fn), FWD(args)...);
  }

  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto transform(Fn &&fn, Args &&...args) && noexcept(
      detail::_is_nothrow_rts_applicable<
          typename detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&, copack &&, Args &&...>::type,
          detail::_copack_injector<
              typename detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&, copack &&, Args &&...>::type,
              Fn &&>,
          copack &&, Args &&...>)
  {
    static_assert(typelist_applicable<Fn, copack &&, Args &&...>);
    using type = detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&, copack &&, Args &&...>::type;
    return detail::_collapsing_apply<type>(::std::move(*this).data, index, FWD(fn), FWD(args)...);
  }

  template <typename Fn, typename... Args>
  [[nodiscard]] constexpr auto transform(Fn &&fn, Args &&...args) const && noexcept(
      detail::_is_nothrow_rts_applicable<
          typename detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&, copack const &&,
                                                Args &&...>::type,
          detail::_copack_injector<typename detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&,
                                                                         copack const &&, Args &&...>::type,
                                   Fn &&>,
          copack const &&, Args &&...>)
  {
    static_assert(typelist_applicable<Fn, copack const &&, Args &&...>);
    using type = detail::_copack_apply_result<detail::_collapsing_copack_tag, Fn &&, copack const &&, Args &&...>::type;
    return detail::_collapsing_apply<type>(::std::move(*this).data, index, FWD(fn), FWD(args)...);
  }
};

// CTAD for single-element copack
template <typename T>
  requires detail::_is_valid_copack_subtype<T>
explicit copack(::std::in_place_type_t<T>, auto &&...) -> copack<T>;
template <typename T>
  requires detail::_is_valid_copack_subtype<::std::remove_cvref_t<T>>
explicit copack(T &&) -> copack<::std::remove_cvref_t<T>>;

namespace detail {
// What a lift holds: a reference to an lvalue, the value of an rvalue
template <typename Src>
using _lifted_t = ::std::conditional_t<::std::is_lvalue_reference_v<Src>, Src, ::std::remove_cvref_t<Src>>;

// The value lift builds `copack<_lifted_t<Src>>` - a class whose body refuses an in_place tag as
// an alternative. MSVC (C++20 mode) compiles a candidate's noexcept-specifier once deduction
// succeeds, BEFORE the constraint rejects the tag, so the specifier must not name that copack unless
// the guard holds: a guarded specialization, as `_nothrow_eq_with` is, and for the same reason.
template <typename Src> constexpr inline bool _nothrow_copack_lift = false;
template <typename Src>
  requires(not some_in_place_type<Src>)
constexpr inline bool _nothrow_copack_lift<Src> = ::std::is_nothrow_constructible_v<copack<_lifted_t<Src>>, Src>;
} // namespace detail

// Lifts
/**
 * @brief Lifts a value into a singular copack, preserving its value category
 *
 * `as_copack(42)` yields `copack<int>`; an lvalue `x` yields `copack<int &>` - a reference rather
 * than a copy - where `copack{x}` yields `copack<int>`.
 *
 * @deprecated Name the type instead: `copack<int &>{x}` refers to `x`, and deduction, as in
 * `copack{x}`, copies.
 *
 * @param src Value to lift
 * @return A `copack` holding `src`, or a reference to it
 */
[[nodiscard, deprecated("name the type: fn::copack<T &>{x} refers, fn::copack{x} copies")]] constexpr auto
as_copack(auto &&src) //
    noexcept(detail::_nothrow_copack_lift<decltype(src)>) -> decltype(auto)
  requires(not some_in_place_type<decltype(src)>)
{
  return copack<detail::_lifted_t<decltype(src)>>(FWD(src));
}

/**
 * @brief Lifts arguments into a singular copack of `T`, constructed in place
 *
 * @deprecated Construct the copack instead: `copack<T>{std::in_place_type<T>, args...}`.
 *
 * @tparam T The sole alternative
 * @param args Arguments to construct the alternative from
 * @return `copack<T>` holding the alternative
 */
template <typename T>
[[nodiscard, deprecated("construct fn::copack<T>{std::in_place_type<T>, args...}")]] constexpr auto
as_copack(::std::in_place_type_t<T>, auto &&...args) //
    noexcept(::std::is_nothrow_constructible_v<copack<T>, ::std::in_place_type_t<T>, decltype(args)...>)
        -> decltype(auto)
  requires ::std::is_constructible_v<copack<T>, ::std::in_place_type_t<T>, decltype(args)...>
{
  return copack<T>(::std::in_place_type<T>, FWD(args)...);
}

/**
 * @brief Compares two copacks: equal when they hold the same alternative type with equal values
 *
 * The copacks need not have the same alternative sets: an alternative the other side cannot hold
 * compares unequal without being compared - and need not even be equality-comparable.
 *
 * @param lh Left copack
 * @param rh Right copack
 * @return Whether the active alternatives are the same type with equal values
 */
template <typename... Ts, typename... Tx>
[[nodiscard]] constexpr bool operator==(copack<Ts...> const &lh, copack<Tx...> const &rh) //
    noexcept((... && detail::_nothrow_eq_with<Ts, Tx...>))
  requires(... && (::std::equality_comparable<Ts> || not detail::type_one_of<Ts, Tx...>)) //
          && ((sizeof...(Ts)) > 0) && ((sizeof...(Tx)) > 0)
{
  return lh.template _invoke<bool>([&rh]<typename T>(::std::in_place_type_t<T> d, auto const &lh) {
    if constexpr (::std::remove_cvref_t<decltype(rh)>::template has_type<T>) {
      return rh.has_value(d) && lh == *rh.get_ptr(d);
    } else {
      return false;
    }
  });
}

// No operator!=: C++20 rewrites `a != b` as `!(a == b)`, so the synthesized candidate inherits
// operator=='s constraints and the two cannot drift apart.

/**
 * @brief Builds the canonical `copack` for any list of types
 *
 * The user-facing construction alias: flattens nested copacks, deduplicates, and sorts into the
 * library's canonical order, resolving to the one valid `copack` - in an API signature the two
 * are the same type. Spell `copack_for` rather than `copack`, so that no spelling in your project
 * is tied to one compiler's alternative order.
 *
 * @tparam Ts Types to combine - alternatives and copacks of them, in any order, duplicates allowed
 */
template <typename... Ts>
using copack_for
    = detail::_collapsing_copack::normalized<::fn::copack, detail::_collapsing_copack::flattened<Ts...>>::type;

namespace detail {
template <typename T> struct _sole_alternative {};
template <typename T> struct _sole_alternative<::fn::copack<T>> {
  using type = T;
};
} // namespace detail

/**
 * @brief Accesses the sole alternative of a singular copack
 *
 * Only a `copack` with exactly one alternative qualifies - the access needs no dispatch and cannot
 * miss. Returns the entire alternative, preserving const qualification and value category.
 * Volatile copacks are excluded.
 *
 * @param c The singular copack, in any value category
 * @return Reference to the sole alternative
 */
template <some_copack Cp>
  requires requires { typename detail::_sole_alternative<::std::remove_cvref_t<Cp>>::type; }
[[nodiscard]] constexpr decltype(auto) get(Cp &&c) noexcept
{
  using type = detail::_sole_alternative<::std::remove_cvref_t<Cp>>::type;
  if constexpr (::std::is_lvalue_reference_v<Cp> || ::std::is_reference_v<type>)
    return (*c.get_ptr(::std::in_place_type<type>));
  else
    return ::std::move(*c.get_ptr(::std::in_place_type<type>));
}

/**
 * @brief Tuple-protocol element access to the sole alternative of a singular copack
 *
 * `std::tuple_size_v<copack<T>>` is 1 and `std::tuple_element_t<0, copack<T>>` is `T`.
 * `get<0>` returns the same reference as the index-less `get`, and excludes volatile copacks.
 * ADL makes it available to structured bindings and generic code using `using std::get; get<0>(c);`.
 * A `pack` alternative is returned whole; `apply` passes its fields as separate arguments.
 *
 * @tparam I Element index; only 0
 * @param c The singular copack, in any value category
 * @return Reference to the sole alternative
 */
template <::std::size_t I, some_copack C>
  requires(I == 0) && requires { typename detail::_sole_alternative<::std::remove_cvref_t<C>>::type; }
[[nodiscard]] constexpr decltype(auto) get(C &&c) noexcept
{
  return ::fn::get(FWD(c));
}

namespace detail {
// Compare exact branch result types: stripping cv/ref could select a convergent path
// whose type assertion fails. Tpl avoids a dependency on the expected header.
template <template <typename...> typename Tpl, typename E> struct _joining_expected_tag final {};
template <template <typename...> typename Tpl, typename T> struct _joining_recovery_tag final {};
template <template <typename...> typename Tpl> struct _joining_optional_tag final {};
template <template <typename...> typename Tpl, typename T> struct _joining_optional_recovery_tag final {};

namespace _joining_expected {
template <typename T> struct parts;
template <template <typename...> typename Tpl, typename V, typename E> struct parts<Tpl<V, E>> {
  using value_type = V;
  using error_type = E;
};

template <typename T> struct parts_one;
template <template <typename...> typename T1, typename V> struct parts_one<T1<V>> {
  using type = V;
};

template <typename... Ts> constexpr inline bool all_same = true; // zero or one element
template <typename T0, typename... Ts>
  requires(sizeof...(Ts) > 0)
constexpr inline bool all_same<T0, Ts...> = (... && ::std::is_same_v<T0, Ts>);

// Exact convergence preserves the result type, including void.
template <typename... Ts> struct list_join {};
template <typename T0, typename... Ts>
  requires all_same<T0, Ts...>
struct list_join<T0, Ts...> {
  using type = T0;
};
template <typename T0, typename... Ts>
  requires(not all_same<T0, Ts...>)
          && _collapsible_result<_sum_element_t<T0>> && (... && _collapsible_result<_sum_element_t<Ts>>)
struct list_join<T0, Ts...> {
  using type = ::fn::copack_for<_sum_element_t<T0>, _sum_element_t<Ts>...>;
};

template <typename E, typename... Es> struct graded_join {};
template <typename E, typename... Es>
  requires _some_copack<E>
struct graded_join<E, Es...> {
  using type = ::fn::copack_for<E, _sum_element_t<Es>...>;
};
template <typename E, typename... Es>
  requires(not _some_copack<E>) && (... && ::std::is_same_v<E, Es>)
struct graded_join<E, Es...> {
  using type = E;
};
// A singular lift in any branch preserves grading.
template <typename E, typename... Es>
  requires(not _some_copack<E>) && (not(... && ::std::is_same_v<E, Es>))
          && (... && (::std::is_same_v<E, Es> || ::std::is_same_v<::fn::copack<_sum_element_t<E>>, Es>))
struct graded_join<E, Es...> {
  using type = ::fn::copack<_sum_element_t<E>>;
};
} // namespace _joining_expected

template <template <typename...> typename Tpl, typename E, typename... Rs> struct _joined_expected {};
template <template <typename...> typename Tpl, typename E, typename... Rs>
  requires requires {
    typename _joining_expected::list_join<typename _joining_expected::parts<Rs>::value_type...>::type;
    typename _joining_expected::graded_join<E, typename _joining_expected::parts<Rs>::error_type...>::type;
  }
struct _joined_expected<Tpl, E, Rs...> {
  static constexpr bool _hetero_join = true;
  using type
      = Tpl<typename _joining_expected::list_join<typename _joining_expected::parts<Rs>::value_type...>::type,
            typename _joining_expected::graded_join<E, typename _joining_expected::parts<Rs>::error_type...>::type>;
};

template <template <typename...> typename Tpl, typename T, typename... Rs> struct _joined_recovery {};
template <template <typename...> typename Tpl, typename T, typename... Rs>
  requires requires {
    typename _joining_expected::graded_join<T, typename _joining_expected::parts<Rs>::value_type...>::type;
    typename _joining_expected::list_join<typename _joining_expected::parts<Rs>::error_type...>::type;
  }
struct _joined_recovery<Tpl, T, Rs...> {
  static constexpr bool _hetero_join = true;
  using type
      = Tpl<typename _joining_expected::graded_join<T, typename _joining_expected::parts<Rs>::value_type...>::type,
            typename _joining_expected::list_join<typename _joining_expected::parts<Rs>::error_type...>::type>;
};

template <template <typename...> typename Tpl, typename... Rs> struct _joined_optional {};
template <template <typename...> typename Tpl, typename... Rs>
  requires requires { typename _joining_expected::list_join<typename _joining_expected::parts_one<Rs>::type...>::type; }
struct _joined_optional<Tpl, Rs...> {
  static constexpr bool _hetero_join = true;
  using type = Tpl<typename _joining_expected::list_join<typename _joining_expected::parts_one<Rs>::type...>::type>;
};

// the recovery join into a one-parameter carrier: self's pass-through value joins every branch's
// value under the grade-sticky rules; unlike the same-kind traits there is no select tier - self's
// value must always enter the join, which handles exact convergence itself
template <template <typename...> typename Tpl, typename T, typename... Rs> struct _joined_optional_recovery {};
template <template <typename...> typename Tpl, typename T, typename... Rs>
  requires requires {
    typename _joining_expected::graded_join<T, typename _joining_expected::parts_one<Rs>::type...>::type;
  }
struct _joined_optional_recovery<Tpl, T, Rs...> {
  static constexpr bool _hetero_join = true;
  using type
      = Tpl<typename _joining_expected::graded_join<T, typename _joining_expected::parts_one<Rs>::type...>::type>;
};

// a heterogeneous set that is not all-expected answers (no `type`), it does not assert: the join
// owns every heterogeneous shape, and only convergent sets keep the select trait's diagnostics
struct _no_join {};

template <typename T>
concept _is_hetero_join = requires { T::_hetero_join; };

// Applicability of the bind's dispatch: per-branch for a copack side - the autodetect
// _is_applicable would substitute the select trait's type and trip its convergence assert for the
// very sets the join owns - plain _is_applicable otherwise.
template <typename Fn, typename V> constexpr inline bool _bind_applicable = _is_applicable<Fn, V>::value;
template <typename Fn, typename V>
  requires _some_copack<::std::remove_cvref_t<V>>
constexpr inline bool _bind_applicable<Fn, V> = _is_ts_applicable<Fn, V>;

template <template <typename...> typename Tpl, typename E, typename Fn, typename Self, typename T, typename... Args>
struct _typelist_joining_expected;
template <template <typename...> typename Tpl, typename E, typename Fn, typename Self,
          template <typename...> typename Tpl2, typename... Ts, typename... Args>
struct _typelist_joining_expected<Tpl, E, Fn, Self, Tpl2<Ts...>, Args...>
    : ::std::conditional_t<
          (sizeof...(Ts) == 0), _no_join,
          ::std::conditional_t<
              _joining_expected::all_same<
                  typename ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type...>,
              _typelist_select_apply_result<Fn, Self, Tpl2<Ts...>, Args...>,
              ::std::conditional_t<
                  (...
                   && _joining_superset::is_kind<Tpl, ::std::remove_cvref_t<typename ::fn::detail::_apply_result<
                                                          Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>>),
                  _joined_expected<Tpl, E,
                                   ::std::remove_cvref_t<typename ::fn::detail::_apply_result<
                                       Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>...>,
                  _no_join>>> {};

template <template <typename...> typename Tpl, typename T, typename Fn, typename Self, typename U, typename... Args>
struct _typelist_joining_recovery;
template <template <typename...> typename Tpl, typename T, typename Fn, typename Self,
          template <typename...> typename Tpl2, typename... Ts, typename... Args>
struct _typelist_joining_recovery<Tpl, T, Fn, Self, Tpl2<Ts...>, Args...>
    : ::std::conditional_t<
          (sizeof...(Ts) == 0), _no_join,
          ::std::conditional_t<
              _joining_expected::all_same<
                  typename ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type...>,
              _typelist_select_apply_result<Fn, Self, Tpl2<Ts...>, Args...>,
              ::std::conditional_t<
                  (...
                   && _joining_superset::is_kind<Tpl, ::std::remove_cvref_t<typename ::fn::detail::_apply_result<
                                                          Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>>),
                  _joined_recovery<Tpl, T,
                                   ::std::remove_cvref_t<typename ::fn::detail::_apply_result<
                                       Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>...>,
                  _no_join>>> {};

template <template <typename...> typename Tpl, typename E, typename Fn, typename Self, typename... Args>
struct _copack_apply_result<_joining_expected_tag<Tpl, E>, Fn, Self, Args...>
    : _typelist_joining_expected<Tpl, E, Fn, Self, ::std::remove_cvref_t<Self>, Args...> {};

template <template <typename...> typename Tpl, typename T, typename Fn, typename Self, typename... Args>
struct _copack_apply_result<_joining_recovery_tag<Tpl, T>, Fn, Self, Args...>
    : _typelist_joining_recovery<Tpl, T, Fn, Self, ::std::remove_cvref_t<Self>, Args...> {};

template <template <typename...> typename Tpl, typename Fn, typename Self, typename U, typename... Args>
struct _typelist_joining_optional;
template <template <typename...> typename Tpl, typename Fn, typename Self, template <typename...> typename Tpl2,
          typename... Ts, typename... Args>
struct _typelist_joining_optional<Tpl, Fn, Self, Tpl2<Ts...>, Args...>
    : ::std::conditional_t<
          (sizeof...(Ts) == 0), _no_join,
          ::std::conditional_t<
              _joining_expected::all_same<
                  typename ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type...>,
              _typelist_select_apply_result<Fn, Self, Tpl2<Ts...>, Args...>,
              ::std::conditional_t<
                  (...
                   && _joining_superset::is_kind<Tpl, ::std::remove_cvref_t<typename ::fn::detail::_apply_result<
                                                          Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>>),
                  _joined_optional<Tpl, ::std::remove_cvref_t<typename ::fn::detail::_apply_result<
                                            Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>...>,
                  _no_join>>> {};

template <template <typename...> typename Tpl, typename Fn, typename Self, typename... Args>
struct _copack_apply_result<_joining_optional_tag<Tpl>, Fn, Self, Args...>
    : _typelist_joining_optional<Tpl, Fn, Self, ::std::remove_cvref_t<Self>, Args...> {};

template <template <typename...> typename Tpl, typename T, typename Fn, typename Self, typename U, typename... Args>
struct _typelist_joining_optional_recovery;
template <template <typename...> typename Tpl, typename T, typename Fn, typename Self,
          template <typename...> typename Tpl2, typename... Ts, typename... Args>
struct _typelist_joining_optional_recovery<Tpl, T, Fn, Self, Tpl2<Ts...>, Args...>
    : ::std::conditional_t<
          (sizeof...(Ts) == 0), _no_join,
          ::std::conditional_t<
              (...
               && _joining_superset::is_kind<Tpl, ::std::remove_cvref_t<typename ::fn::detail::_apply_result<
                                                      Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>>),
              _joined_optional_recovery<Tpl, T,
                                        ::std::remove_cvref_t<typename ::fn::detail::_apply_result<
                                            Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>...>,
              _no_join>> {};

template <template <typename...> typename Tpl, typename T, typename Fn, typename Self, typename... Args>
struct _copack_apply_result<_joining_optional_recovery_tag<Tpl, T>, Fn, Self, Args...>
    : _typelist_joining_optional_recovery<Tpl, T, Fn, Self, ::std::remove_cvref_t<Self>, Args...> {};

// The cluster bind's join - the verb layer's assert-free twin of the superset join above, over a
// bare copack payload: an all-just set answers the same join, every other set leaves no `type` -
// the members' fall-back to select would assert where a probing concept must get an answer.
struct _joining_cluster_tag final {};

template <typename Fn, typename Self, typename T, typename... Args> struct _typelist_joining_cluster;
template <typename Fn, typename Self, template <typename...> typename Tpl, typename... Ts, typename... Args>
struct _typelist_joining_cluster<Fn, Self, Tpl<Ts...>, Args...>
    : ::std::conditional_t<
          (sizeof...(Ts) > 0)
              && (...
                  && _some_just<
                      typename ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>),
          _joining_superset_type<::std::remove_cvref_t<
              typename ::fn::detail::_apply_result<Fn, apply_const_lvalue_t<Self, Ts>, Args...>::type>...>,
          _no_join> {};

template <typename Fn, typename Self, typename... Args>
struct _copack_apply_result<_joining_cluster_tag, Fn, Self, Args...>
    : _typelist_joining_cluster<Fn, Self, ::std::remove_cvref_t<Self>, Args...> {};

// Dispatch expected and optional joins by converting each branch result to the tag's result
// type. The just join in just.hpp instead constructs the result from each branch's payload.
template <typename Tag, typename Cp, typename Fn>
  requires _some_copack<::std::remove_cvref_t<Cp>>
[[nodiscard]] constexpr auto _tagged_join_apply(Cp &&cp, Fn &&fn) //
    noexcept(_is_nothrow_rts_applicable<typename _copack_apply_result<Tag, Fn &&, Cp &&>::type, Fn &&, Cp &&>) ->
    typename _copack_apply_result<Tag, Fn &&, Cp &&>::type
{
  using type = _copack_apply_result<Tag, Fn &&, Cp &&>::type;
  using data_t = ::std::remove_cvref_t<Cp>::data_t;
  return apply_variadic_union<type, data_t>(FWD(cp).data, cp.index, FWD(fn));
}
} // namespace detail

} // namespace LIBFN_VERSION
} // namespace fn

// Wider copacks have no single alternative type to expose as a tuple element.
// copack<> has no values; treating it as an empty tuple would obscure its distinction from pack<>.
namespace std {
template <typename T> struct tuple_size<::fn::copack<T>> : ::std::integral_constant<::std::size_t, 1> {};

template <typename T> struct tuple_element<0, ::fn::copack<T>> {
  using type = T;
};

// As a const pack's, a const copack's reference alternative is const, so `tuple_element<0, copack
// const>` must match `get` and cannot defer to the generic `tuple_element<0, const T>`.
template <typename T> struct tuple_element<0, ::fn::copack<T> const> {
  using type = decltype(::fn::detail::_apply_const<::fn::copack<T> const &, T>);
};
} // namespace std

#include <fn/detail/macro_end.hpp>

#endif // INCLUDE_FN_COPACK
