/*
	scapix/bridge/js/convert.h

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#ifndef SCAPIX_BRIDGE_JS_CONVERT_H
#define SCAPIX_BRIDGE_JS_CONVERT_H

#include <stdexcept>
#include <type_traits>
#include <memory>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <unordered_map>
#include <unordered_set>
#include <functional>
#include <emscripten/val.h>
#include <scapix/core/type_traits.h>
#include <scapix/core/fixed_string.h>
#include <scapix/core/meta/for_each.h>
#include <scapix/bridge/js/struct.h>

namespace scapix::bridge::js {

template <typename T>
struct param
{
	using type = emscripten::val;
};

template<>
struct param<void>
{
	using type = void;
};

template <typename T>
using param_t = typename param<T>::type;

// Default: types emscripten::val converts itself (arithmetic, enums, std::string,
// embind registered classes and smart pointers). Embind binds any type at compile time,
// unregistered types fail at runtime.

template <typename Js, typename Cpp, typename = void>
struct convert
{
	static Cpp cpp(const emscripten::val& val)
	{
		return val.as<Cpp>();
	}

	static emscripten::val js(const Cpp& value)
	{
		return emscripten::val(value);
	}
};

template <typename Js, typename Cpp>
decltype(auto) convert_js(Cpp&& cpp)
{
	return convert<std::remove_cvref_t<Js>, std::remove_cvref_t<Cpp>>::js(std::forward<Cpp>(cpp));
}

template <typename Cpp, typename Js>
decltype(auto) convert_cpp(Js&& js)
{
	return convert<std::remove_cvref_t<Js>, std::remove_cvref_t<Cpp>>::cpp(std::forward<Js>(js));
}

// Numeric types copied through a JS typed array. Excludes bool (std::vector<bool> isn't contiguous)
// and 64-bit integers (BigInt64Array.set() rejects plain numbers, element-wise conversion accepts them).

template <typename T>
constexpr bool is_typed_array_element_v =
	(std::is_integral_v<T> && !std::is_same_v<T, bool> && sizeof(T) <= 4) ||
	std::is_same_v<T, float> || std::is_same_v<T, double>;

template <typename T, typename A>
struct convert<emscripten::val, std::vector<T, A>>
{
	static std::vector<T, A> cpp(const emscripten::val& val)
	{
		auto length = val["length"].as<unsigned>();

		if constexpr (is_typed_array_element_v<T>)
		{
			// single TypedArray.prototype.set() call, memcpy if val is a typed array of the same type

			std::vector<T, A> v(length);
			emscripten::val(emscripten::typed_memory_view(v.size(), v.data())).call<void>("set", val);
			return v;
		}
		else
		{
			std::vector<T, A> v;
			v.reserve(length);

			for (unsigned i = 0; i < length; ++i)
			{
				v.push_back(convert_cpp<T>(val[i]));
			}

			return v;
		}
	}

	static emscripten::val js(const std::vector<T, A>& v)
	{
		if constexpr (is_typed_array_element_v<T>)
		{
			// single copy on JS side from typed_memory_view

			return emscripten::val::array(v.begin(), v.end());
		}
		else
		{
			auto a = emscripten::val::array();

			// explicit const T& for std::vector<bool>,
			// alternatively could call convert_js<emscripten::val, const T&>()

			for (const T& i : v)
			{
				a.call<void>("push", convert_js<emscripten::val>(i));
			}

			return a;
		}
	}
};

template <typename K, typename V, typename C, typename A>
struct convert<emscripten::val, std::map<K, V, C, A>>
{
	static std::map<K, V, C, A> cpp(const emscripten::val& val)
	{
		std::map<K, V, C, A> m;

		auto entries = val.call<emscripten::val>("entries");

		auto size = val["size"].as<unsigned>();

		for(unsigned n = 0; n < size; ++n)
		{
			auto i = entries.call<emscripten::val>("next");

//			if (i["done"].as<bool>())
//				break;

			auto entry = i["value"];

			m.emplace
			(
				convert_cpp<K>(entry[0]),
				convert_cpp<V>(entry[1])
			);
		}

		return m;
	}

	static emscripten::val js(const std::map<K, V, C, A>& m)
	{
		auto jm = emscripten::val::global("Map").new_();

		for (const auto& i : m)
			jm.call<void>("set", convert_js<emscripten::val>(i.first), convert_js<emscripten::val>(i.second));

		return jm;
	}
};

template <typename K, typename C, typename A>
struct convert<emscripten::val, std::set<K, C, A>>
{
	static std::set<K, C, A> cpp(const emscripten::val& val)
	{
		std::set<K, C, A> s;

		auto values = val.call<emscripten::val>("values");

		auto size = val["size"].as<unsigned>();

		for (unsigned n = 0; n < size; ++n)
		{
			s.emplace
			(
				convert_cpp<K>(values.call<emscripten::val>("next")["value"])
			);
		}

		return s;
	}

	static emscripten::val js(const std::set<K, C, A>& s)
	{
		auto js = emscripten::val::global("Set").new_();

		for (const auto& i : s)
			js.call<void>("add", convert_js<emscripten::val>(i));

		return js;
	}
};

template <typename K, typename T, typename H, typename KE, typename A>
struct convert<emscripten::val, std::unordered_map<K, T, H, KE, A>>
{
	static std::unordered_map<K, T, H, KE, A> cpp(const emscripten::val& val)
	{
		std::unordered_map<K, T, H, KE, A> m;

		auto entries = val.call<emscripten::val>("entries");

		auto size = val["size"].as<unsigned>();

		for(unsigned n = 0; n < size; ++n)
		{
			auto i = entries.call<emscripten::val>("next");

//			if (i["done"].as<bool>())
//				break;

			auto entry = i["value"];

			m.emplace
			(
				convert_cpp<K>(entry[0]),
				convert_cpp<T>(entry[1])
			);
		}

		return m;
	}

	static emscripten::val js(const std::unordered_map<K, T, H, KE, A>& m)
	{
		auto jm = emscripten::val::global("Map").new_();

		for (const auto& i : m)
			jm.call<void>("set", convert_js<emscripten::val>(i.first), convert_js<emscripten::val>(i.second));

		return jm;
	}
};

template <typename K, typename H, typename KE, typename A>
struct convert<emscripten::val, std::unordered_set<K, H, KE, A>>
{
	static std::unordered_set<K, H, KE, A> cpp(const emscripten::val& val)
	{
		std::unordered_set<K, H, KE, A> s;

		auto values = val.call<emscripten::val>("values");

		auto size = val["size"].as<unsigned>();

		for (unsigned n = 0; n < size; ++n)
		{
			s.emplace
			(
				convert_cpp<K>(values.call<emscripten::val>("next")["value"])
			);
		}

		return s;
	}

	static emscripten::val js(const std::unordered_set<K, H, KE, A>& s)
	{
		auto js = emscripten::val::global("Set").new_();

		for (const auto& i : s)
			js.call<void>("add", convert_js<emscripten::val>(i));

		return js;
	}
};

template <typename R, typename ...Args>
struct convert<emscripten::val, std::function<R(Args...)>>
{
	static std::function<R(Args...)> cpp(const emscripten::val& val)
	{
		return std::function<R(Args...)>([val](Args... args)
		{
			if constexpr (std::is_void_v<R>)
				val(convert_js<emscripten::val>(std::forward<Args>(args))...);
			else
				return convert_cpp<R>(val(convert_js<emscripten::val>(std::forward<Args>(args))...));
		});
	}

	static emscripten::val js(const std::function<R(Args...)>& func)
	{
//		static_assert(false, "unsupported: convert std::function<> to JavaScript callback");
		throw std::logic_error("unsupported: convert std::function<> to JavaScript callback");

#if 0
		// "BindingError", message: "_emval_take_value has unknown type NSt3__28functionIFvvEEE"

		return emscripten::val(std::function<param_t<R>(param_t<Args>...)>([func](param_t<Args>... args)
		{
			if constexpr (std::is_void_v<R>)
				func(convert_cpp<Args>(std::forward<param_t<Args>>(args))...);
			else
				return convert_js<emscripten::val>(func(convert_cpp<Args>(std::forward<param_t<Args>>(args))...));
		}));
#endif
	}
};

template <typename Struct>
struct convert<emscripten::val, Struct, std::enable_if_t<is_struct_v<Struct>>>
{
	using fields = typename struct_<Struct>::fields;

	static emscripten::val js(const Struct& value)
	{
		auto obj = emscripten::val::object();

		meta::for_each<fields>([&]<typename Field>()
		{
			obj.set((const char*)Field::name, convert_js<emscripten::val>(value.*Field::ptr));
		});

		return obj;
	}

	static Struct cpp(const emscripten::val& value)
	{
		Struct obj;

		meta::for_each<fields>([&]<typename Field>()
		{
			obj.*Field::ptr = convert_cpp<decltype(obj.*Field::ptr)>(value[(const char*)Field::name]);
		});

		return obj;
	}

};

} // namespace scapix::bridge::js

#endif // SCAPIX_BRIDGE_JS_CONVERT_H
