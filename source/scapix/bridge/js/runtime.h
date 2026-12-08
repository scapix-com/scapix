/*
	scapix/bridge/js/runtime.h

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#ifndef SCAPIX_BRIDGE_JS_RUNTIME_H
#define SCAPIX_BRIDGE_JS_RUNTIME_H

#include <limits>
#include <string>
#include <type_traits>
#include <utility>
#include <emscripten/val.h>
#include <emscripten/wire.h>

// JavaScript side of the bridge (runtime.cpp).

namespace scapix::bridge::js::detail {

enum class kind
{
	nullish,    // null, undefined
	primitive,  // number, bigint, string, boolean, symbol
	function,
	iterable,   // object implementing iterable protocol: Array, TypedArray, Map, Set, generator, etc.
	object      // any other object
};

kind kind_of(const emscripten::val& value);

// Calls target(...args) (method is undefined) or target[method](...args).
// Throws JavaScript exception as scapix::bridge::js::error.
// C++ exception thrown through JavaScript keeps unwinding as C++ exception.

emscripten::val call(const emscripten::val& target, const emscripten::val& method, const emscripten::val& args);

// Creates JavaScript function (...args) => invoke(data, args), invoke returns value_result handle.
// Calls destroy(data) after the function is garbage collected.

emscripten::val make_function(emscripten::EM_VAL (*invoke)(void* data, emscripten::EM_VAL args), void (*destroy)(void* data), void* data);

// Object implements method in JavaScript: own function, not bound C++ function of class type
// (inherited by JavaScript class extending C++ class).

bool implemented(const emscripten::val& object, const emscripten::val& method, emscripten::internal::TYPEID type);

// String(value), does not throw.

std::string to_string(const emscripten::val& value);

// C++ called from JavaScript returns exception to JavaScript, which throws it after Wasm returns:
// exception unwinding Wasm frames to JavaScript does not restore Wasm stack pointer (stack memory leak).
//
// Result of C++ function bound to JavaScript (bind.h), registered with embind (runtime.cpp):
//
//   void_result:      undefined; exception: 1
//   number_result:    number; exception: NaN (thrown only if exception is pending: NaN can be valid floating point result)
//   embind_result<T>: T converted by embind (bool: 0/1, enum: number, std::string: pointer); exception: 2, NaN or 0
//   value_result:     any JavaScript value; exception: handle 1 (never valid emval handle)

// Call from catch block: stores current exception (scapix::bridge::js::current_exception_js) for JavaScript to throw.

void set_exception() noexcept;

struct void_result
{
	int exception;

	static void_result success() noexcept { return {0}; }
	static void_result failure() noexcept { return {1}; }
};

struct number_result
{
	double value;

	static number_result failure() noexcept { return {std::numeric_limits<double>::quiet_NaN()}; }
};

struct value_result
{
	emscripten::EM_VAL handle;

	static value_result failure() noexcept { return {reinterpret_cast<emscripten::EM_VAL>(1)}; }
};

enum class result_kind
{
	void_,
	number,
	value,
	embind_bool,
	embind_number,
	embind_pointer
};

bool register_result(emscripten::internal::TYPEID result, emscripten::internal::TYPEID type, result_kind kind);

template <typename T>
struct embind_result
{
	static constexpr result_kind kind =
		std::is_same_v<T, bool> ? result_kind::embind_bool :
		std::is_enum_v<T> ? result_kind::embind_number :
		result_kind::embind_pointer;

	using wire_type =
		std::conditional_t<kind == result_kind::embind_bool, int,
		std::conditional_t<kind == result_kind::embind_number, double,
		typename emscripten::internal::BindingType<T>::WireType>>;

	wire_type wire;

	template <typename V>
	static embind_result success(V&& value)
	{
		[[maybe_unused]] bool r = registered;

		if constexpr (kind == result_kind::embind_bool)
			return {value ? 1 : 0};
		else if constexpr (kind == result_kind::embind_number)
			return {static_cast<double>(static_cast<std::underlying_type_t<T>>(value))};
		else
			return {emscripten::internal::BindingType<T>::toWireType(std::forward<V>(value), emscripten::internal::rvp::default_tag{})};
	}

	static embind_result failure() noexcept
	{
		if constexpr (kind == result_kind::embind_bool)
			return {2};
		else if constexpr (kind == result_kind::embind_number)
			return {std::numeric_limits<double>::quiet_NaN()};
		else
			return {nullptr};
	}

	static inline const bool registered = register_result(emscripten::internal::TypeID<embind_result>::get(), emscripten::internal::TypeID<T>::get(), kind);
};

} // namespace scapix::bridge::js::detail

namespace emscripten::internal {

template <>
struct BindingType<scapix::bridge::js::detail::value_result>
{
	using WireType = EM_VAL;

	static WireType toWireType(scapix::bridge::js::detail::value_result result, rvp::default_tag)
	{
		return result.handle;
	}
};

template <>
struct BindingType<scapix::bridge::js::detail::void_result>
{
	using WireType = int;

	static WireType toWireType(scapix::bridge::js::detail::void_result result, rvp::default_tag)
	{
		return result.exception;
	}
};

template <typename T>
struct BindingType<scapix::bridge::js::detail::embind_result<T>>
{
	using WireType = typename scapix::bridge::js::detail::embind_result<T>::wire_type;

	static WireType toWireType(scapix::bridge::js::detail::embind_result<T> result, rvp::default_tag)
	{
		return result.wire;
	}
};

template <>
struct BindingType<scapix::bridge::js::detail::number_result>
{
	using WireType = double;

	static WireType toWireType(scapix::bridge::js::detail::number_result result, rvp::default_tag)
	{
		return result.value;
	}
};

} // namespace emscripten::internal

#endif // SCAPIX_BRIDGE_JS_RUNTIME_H
