/*
	scapix/bridge/js/convert.h

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#ifndef SCAPIX_BRIDGE_JS_CONVERT_H
#define SCAPIX_BRIDGE_JS_CONVERT_H

#include <concepts>
#include <cstddef>
#include <limits>
#include <tuple>
#include <type_traits>
#include <utility>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <functional>
#include <emscripten/val.h>
#include <emscripten/wire.h>
#include <scapix/core/meta/for_each.h>
#include <scapix/bridge/js/object.h>
#include <scapix/bridge/js/struct.h>
#include <scapix/bridge/js/error.h>
#include <scapix/bridge/js/runtime.h>

namespace scapix::bridge::js {

// Types converted by Scapix specialize convert<T>:
//
//   static emscripten::val js(const T&);   // optionally also T&& (or forwarding reference): moves from rvalue
//   static T cpp(const emscripten::val&);
//
// Embind passes them as emscripten::val (see BindingType below), so they can be used in emscripten::val calls.
// Other types are converted by embind: arithmetic, enums, std::string, bound classes and smart pointers.
//
// cpp() throws scapix::bridge::js::error (JavaScript TypeError) if value can't be converted.

template <typename T>
struct convert
{
};

template <typename T>
concept converted = requires(const T& value, const emscripten::val& js)
{
	{ convert<T>::js(value) } -> std::same_as<emscripten::val>;
	{ convert<T>::cpp(js) } -> std::same_as<T>;
};

template <typename T>
emscripten::val convert_js(T&& value)
{
	using type = std::remove_cvref_t<T>;

	if constexpr (converted<type>)
		return convert<type>::js(std::forward<T>(value));
	else if constexpr (std::is_same_v<type, emscripten::val>)
		return std::forward<T>(value);
	else
		return emscripten::val(std::forward<T>(value));
}

namespace detail {

// Argument of emscripten::val call (method, set, etc.): types converted by Scapix are converted here,
// emscripten::val::call() passes arguments to embind as lvalues (rvalue would be copied).
// Other types are passed to embind.

template <typename T>
decltype(auto) js_arg(T&& value)
{
	if constexpr (converted<std::remove_cvref_t<T>>)
		return convert_js(std::forward<T>(value));
	else
		return std::forward<T>(value);
}

} // namespace detail

template <typename T>
T convert_cpp(const emscripten::val& value)
{
	if constexpr (converted<T>)
		return convert<T>::cpp(value);
	else
		return value.template as<T>();
}

// Calls JavaScript function (method is undefined) or method of target object (method is JavaScript string).
// Throws JavaScript exception as scapix::bridge::js::error.

template <typename R, typename... Args>
R call_js(const emscripten::val& target, const emscripten::val& method, Args&&... args)
{
	static_assert(!std::is_reference_v<R>, "JavaScript result is converted to C++ value: store it to return by reference (reference_result)");

	emscripten::val packed_args;

	if constexpr (sizeof...(Args) == 0)
		packed_args = emscripten::val::array();
	else
		packed_args = emscripten::val::global("Array").call<emscripten::val>("of", detail::js_arg(std::forward<Args>(args))...);

	auto result = detail::call(target, method, packed_args);

	if constexpr (!std::is_void_v<R>)
		return convert_cpp<std::remove_cvref_t<R>>(result);
}

// method == nullptr: calls JavaScript function.

template <typename R, typename... Args>
R call_js(const emscripten::val& target, const char* method, Args&&... args)
{
	return call_js<R>(target, method ? emscripten::val::u8string(method) : emscripten::val::undefined(), std::forward<Args>(args)...);
}

namespace detail {

template <typename T>
void object_base(const object<T>*);

} // namespace detail

// Class bridged to JavaScript (derived from scapix::bridge::object): embind class held by std::shared_ptr.
//
// When nonintrusive bridge removes scapix::bridge::object, classify by embind instead:
// class not converted by Scapix, which embind passes as pointer to class_ instance (GenericBindingType).
// Same result in every translation unit and module (embind finds class by TypeID at runtime):
//
//   template <typename T>
//   concept bridged_object = std::is_class_v<T> && !converted<T> &&
//       std::is_same_v<typename emscripten::internal::BindingType<T>::WireType, T*>;
//
// Requires every embind class to be registered with smart_ptr<std::shared_ptr<T>> (generated bindings are).
//
// Not a generated trait (like scapix::jni::cpp_class_traits<T>): reference_result<R> is also instantiated outside
// generated code (convert<std::function>, other modules), where the specialization may not be visible:
// different storage of the same reference_result<R> in different translation units (ODR violation).

template <typename T>
concept bridged_object = requires(T* p) { detail::object_base(p); };

// JavaScript result returned to C++ by reference (virtual function implemented in JavaScript,
// std::function from JavaScript function). Reference is valid until the next result is stored
// (like reference to class member):
//
//   bridged object: shares ownership of C++ object (not copied: abstract class, class implemented in JavaScript)
//   other types:    converted value, next value is assigned to the same object;
//                   stored directly if default constructible and move assignable, otherwise in std::optional
//
// Copy is empty: each copy stores its own results.

template <typename R>
class reference_result
{
	static_assert(std::is_reference_v<R>);

	using value_type = std::remove_cvref_t<R>;

	static constexpr bool shared = bridged_object<value_type>;
	static constexpr bool direct = !shared && std::is_default_constructible_v<value_type> && std::is_move_assignable_v<value_type>;

	using storage_type =
		std::conditional_t<shared, std::shared_ptr<value_type>,
		std::conditional_t<direct, value_type,
		std::optional<value_type>>>;

public:

	reference_result() = default;
	reference_result(const reference_result&) noexcept(std::is_nothrow_default_constructible_v<storage_type>) {}
	reference_result& operator=(const reference_result&) noexcept { return *this; }

	R store(const emscripten::val& result)
	{
		if constexpr (shared)
		{
			stored = convert_cpp<std::shared_ptr<value_type>>(result);

			if (!stored)
				throw_type_error("null returned by reference");

			return static_cast<R>(*stored);
		}
		else if constexpr (direct)
		{
			stored = convert_cpp<value_type>(result);
			return static_cast<R>(stored);
		}
		else
		{
			auto value = convert_cpp<value_type>(result);

			if constexpr (std::is_move_assignable_v<value_type>)
			{
				if (stored)
				{
					*stored = std::move(value);
					return static_cast<R>(*stored);
				}
			}

			return static_cast<R>(stored.emplace(std::move(value)));
		}
	}

private:

	storage_type stored{};
};

namespace detail {

// C++ called from JavaScript (bind.h, std::function) returns result or exception to JavaScript (see runtime.h).

template <typename T>
concept number = std::is_arithmetic_v<T> && !std::is_same_v<T, bool> && (std::is_floating_point_v<T> || sizeof(T) <= 4);

template <typename R, typename T = std::remove_cvref_t<R>>
struct result_type
{
	using type = value_result;
};

template <typename R, typename T>
	requires std::is_void_v<T>
struct result_type<R, T>
{
	using type = void_result;
};

template <typename R, number T>
struct result_type<R, T>
{
	using type = number_result;
};

template <typename R, typename T>
	requires std::is_same_v<T, bool> || std::is_enum_v<T> || std::is_same_v<T, std::string>
struct result_type<R, T>
{
	using type = embind_result<T>;
};

template <typename R>
using result_t = typename result_type<R>::type;

// Calls func(), returns its result or exception.

template <typename Result, typename Func>
Result return_js(Func&& func)
{
	using R = std::invoke_result_t<Func>;

	try
	{
		if constexpr (std::is_same_v<Result, value_result>)
		{
			if constexpr (std::is_void_v<R>)
			{
				std::forward<Func>(func)();
				return {emscripten::val::undefined().release_ownership()};
			}
			else if constexpr (std::is_same_v<std::remove_cvref_t<R>, bool>)
			{
				return {emscripten::EM_VAL(std::forward<Func>(func)() ? emscripten::internal::_EMVAL_TRUE : emscripten::internal::_EMVAL_FALSE)};
			}
			else
			{
				return {convert_js(std::forward<Func>(func)()).release_ownership()};
			}
		}
		else if constexpr (std::is_same_v<Result, void_result>)
		{
			std::forward<Func>(func)();
			return Result::success();
		}
		else if constexpr (std::is_same_v<Result, number_result>)
		{
			return {static_cast<double>(std::forward<Func>(func)())};
		}
		else
		{
			return Result::success(std::forward<Func>(func)());
		}
	}
	catch (...)
	{
		set_exception();
		return Result::failure();
	}
}

// Parameter of C++ function called from JavaScript: types converted by Scapix are passed as emscripten::val
// and converted by from_param() (conversion error is returned to JavaScript as exception), other types are converted by embind.

template <typename T>
using param_t = std::conditional_t<converted<std::remove_cvref_t<T>>, emscripten::val, T>;

template <typename T>
using arg_t = std::conditional_t<converted<std::remove_cvref_t<T>>, std::remove_cvref_t<T>, T&&>;

template <typename T>
arg_t<T> from_param(param_t<T>& param)
{
	if constexpr (converted<std::remove_cvref_t<T>>)
		return convert_cpp<std::remove_cvref_t<T>>(param);
	else
		return static_cast<T&&>(param);
}

} // namespace detail

namespace detail {

// Matches T, const T&, T&&, etc: convert<T>::js(V&&) moves elements of rvalue container.

template <typename V, typename T>
concept same_as_cvref = std::same_as<std::remove_cvref_t<V>, T>;

// Element (or member) of Owner, moved if Owner is non-const rvalue.

template <typename Owner, typename T>
constexpr decltype(auto) forward_like(T& element) noexcept
{
	if constexpr (std::is_lvalue_reference_v<Owner> || std::is_const_v<std::remove_reference_t<Owner>>)
		return static_cast<const T&>(element);
	else
		return std::move(element);
}

} // namespace detail

// Numeric types copied with a single TypedArray.prototype.set() call. Excludes bool (std::vector<bool> isn't contiguous)
// and 64-bit integers (BigInt64Array.set() rejects numbers, element-wise conversion accepts them).

template <typename T>
constexpr bool is_typed_array_element_v =
	(std::is_integral_v<T> && !std::is_same_v<T, bool> && sizeof(T) <= 4) ||
	std::is_same_v<T, float> || std::is_same_v<T, double>;

// std::vector <-> Array, from any iterable

template <typename T, typename A>
struct convert<std::vector<T, A>>
{
	template <detail::same_as_cvref<std::vector<T, A>> V>
	static emscripten::val js(V&& v)
	{
		if constexpr (is_typed_array_element_v<T>)
		{
			// single copy on JS side from typed_memory_view

			return emscripten::val::array(v.begin(), v.end());
		}
		else if constexpr (std::is_same_v<T, bool>)
		{
			auto a = emscripten::val::array();

			for (bool i : v)
				a.call<void>("push", i);

			return a;
		}
		else
		{
			auto a = emscripten::val::array();

			for (auto& i : v)
				a.call<void>("push", detail::js_arg(detail::forward_like<V>(i)));

			return a;
		}
	}

	static std::vector<T, A> cpp(const emscripten::val& value)
	{
		if (detail::kind_of(value) != detail::kind::iterable)
			throw_type_error("expected iterable (Array, TypedArray, Set, etc.)");

		if constexpr (is_typed_array_element_v<T>)
		{
			// Array or TypedArray: single TypedArray.prototype.set() call, memcpy for TypedArray of the same type

			if (auto length = value["length"]; length.isNumber())
			{
				std::vector<T, A> v(length.template as<std::size_t>());
				emscripten::val(emscripten::typed_memory_view(v.size(), v.data())).call<void>("set", value);
				return v;
			}
		}

		std::vector<T, A> v;

		for (emscripten::val&& i : value)
			v.push_back(convert_cpp<T>(i));

		return v;
	}
};

// std::map, std::unordered_map <-> Map, from Map, iterable of [key, value] pairs, or object (string keys)

template <typename Map>
struct convert_map
{
	using key_type = typename Map::key_type;
	using mapped_type = typename Map::mapped_type;

	template <detail::same_as_cvref<Map> M>
	static emscripten::val js(M&& m)
	{
		auto jm = emscripten::val::global("Map").new_();

		for (auto& [key, value] : m)
			jm.call<void>("set", detail::js_arg(key), detail::js_arg(detail::forward_like<M>(value)));

		return jm;
	}

	static Map cpp(const emscripten::val& value)
	{
		switch (detail::kind_of(value))
		{
		case detail::kind::iterable:
			return from_entries(value);
		case detail::kind::object:
			return from_entries(emscripten::val::global("Object").call<emscripten::val>("entries", value));
		default:
			throw_type_error("expected Map, iterable of [key, value] pairs, or object");
		}
	}

private:

	static Map from_entries(const emscripten::val& entries)
	{
		Map m;

		for (emscripten::val&& entry : entries)
			m.emplace(convert_cpp<key_type>(entry[0]), convert_cpp<mapped_type>(entry[1]));

		return m;
	}
};

template <typename K, typename V, typename C, typename A>
struct convert<std::map<K, V, C, A>> : convert_map<std::map<K, V, C, A>>
{
};

template <typename K, typename V, typename H, typename E, typename A>
struct convert<std::unordered_map<K, V, H, E, A>> : convert_map<std::unordered_map<K, V, H, E, A>>
{
};

// std::set, std::unordered_set <-> Set, from any iterable

template <typename Set>
struct convert_set
{
	using key_type = typename Set::key_type;

	static emscripten::val js(const Set& s)
	{
		auto js = emscripten::val::global("Set").new_();

		for (const auto& key : s)
			js.call<void>("add", detail::js_arg(key));

		return js;
	}

	static Set cpp(const emscripten::val& value)
	{
		if (detail::kind_of(value) != detail::kind::iterable)
			throw_type_error("expected iterable (Set, Array, etc.)");

		Set s;

		for (emscripten::val&& key : value)
			s.emplace(convert_cpp<key_type>(key));

		return s;
	}
};

template <typename K, typename C, typename A>
struct convert<std::set<K, C, A>> : convert_set<std::set<K, C, A>>
{
};

template <typename K, typename H, typename E, typename A>
struct convert<std::unordered_set<K, H, E, A>> : convert_set<std::unordered_set<K, H, E, A>>
{
};

// std::function <-> function, empty std::function <-> null (or undefined)

template <typename Signature>
struct js_function;

// std::function target: JavaScript function

template <typename R, typename... Args>
struct js_function<R(Args...)>
{
	R operator()(Args... args) const
	{
		if constexpr (std::is_reference_v<R>)
			return result.store(call_js<emscripten::val>(function, emscripten::val::undefined(), std::forward<Args>(args)...));
		else
			return call_js<R>(function, emscripten::val::undefined(), std::forward<Args>(args)...);
	}

	struct no_result {};

	emscripten::val function;
	[[no_unique_address]] mutable std::conditional_t<std::is_reference_v<R>, reference_result<R>, no_result> result = {};
};

template <typename R, typename... Args>
struct convert<std::function<R(Args...)>>
{
	using function_type = std::function<R(Args...)>;

	template <detail::same_as_cvref<function_type> F>
	static emscripten::val js(F&& func)
	{
		if (!func)
			return emscripten::val::null();

		// JavaScript function converted to std::function: original JavaScript function

		if (auto target = func.template target<js_function<R(Args...)>>())
			return target->function;

		// JavaScript function owns a copy of std::function (moved from rvalue), destroyed after the function is garbage collected

		return detail::make_function(&invoke, &destroy, new function_type(std::forward<F>(func)));
	}

	static function_type cpp(const emscripten::val& value)
	{
		switch (detail::kind_of(value))
		{
		case detail::kind::nullish:
			return {};
		case detail::kind::function:
			return js_function<R(Args...)>{value};
		default:
			throw_type_error("expected function");
		}
	}

private:

	static emscripten::EM_VAL invoke(void* data, emscripten::EM_VAL args)
	{
		const auto& func = *static_cast<const function_type*>(data);
		const auto js_args = emscripten::val::take_ownership(args);

		return detail::return_js<detail::value_result>([&]() -> R
		{
			return [&]<std::size_t... I>(std::index_sequence<I...>) -> R
			{
				std::tuple<std::remove_cvref_t<Args>...> cpp_args{convert_cpp<std::remove_cvref_t<Args>>(js_args[I])...};
				return func(static_cast<Args&&>(std::get<I>(cpp_args))...);
			}
			(std::index_sequence_for<Args...>{});
		})
		.handle;
	}

	static void destroy(void* data)
	{
		delete static_cast<function_type*>(data);
	}
};

// struct <-> object

template <typename Struct>
	requires is_struct_v<Struct>
struct convert<Struct>
{
	using fields = typename struct_<Struct>::fields;

	template <detail::same_as_cvref<Struct> S>
	static emscripten::val js(S&& value)
	{
		auto obj = emscripten::val::object();

		meta::for_each<fields>([&]<typename Field>()
		{
			obj.set((const char*)Field::name, convert_js(detail::forward_like<S>(value.*Field::ptr)));
		});

		return obj;
	}

	static Struct cpp(const emscripten::val& value)
	{
		if (value.isNull() || value.isUndefined())
			throw_type_error("expected object");

		Struct obj;

		meta::for_each<fields>([&]<typename Field>()
		{
			obj.*Field::ptr = convert_cpp<std::remove_cvref_t<decltype(obj.*Field::ptr)>>(value[(const char*)Field::name]);
		});

		return obj;
	}
};

} // namespace scapix::bridge::js

// Embind passes types converted by Scapix as emscripten::val.
// Custom marshalling, see emscripten/test/embind/test_custom_marshal.cpp

namespace emscripten::internal {

template <scapix::bridge::js::converted T>
struct TypeID<T>
{
	static constexpr TYPEID get()
	{
		return TypeID<val>::get();
	}
};

template <scapix::bridge::js::converted T>
struct BindingType<T>
{
	using WireType = EM_VAL;

	// Embind forwards rvalue arguments (emscripten::val calls) and results.

	template <typename V>
	static WireType toWireType(V&& value, rvp::default_tag)
	{
		return scapix::bridge::js::convert<T>::js(std::forward<V>(value)).release_ownership();
	}

	static T fromWireType(WireType wire)
	{
		return scapix::bridge::js::convert<T>::cpp(val::take_ownership(wire));
	}
};

} // namespace emscripten::internal

#endif // SCAPIX_BRIDGE_JS_CONVERT_H
