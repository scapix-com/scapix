/*
	scapix/bridge/js/bind.h

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#ifndef SCAPIX_BRIDGE_JS_BIND_H
#define SCAPIX_BRIDGE_JS_BIND_H

#include <memory>
#include <tuple>
#include <utility>
#include <emscripten/bind.h>
#include <scapix/core/fixed_string.h>
#include <scapix/core/remove_function_qualifiers.h>
#include <scapix/bridge/js/convert.h>

namespace scapix::bridge::js {

// Bound constructors and functions take and return C++ types (see convert.h).
// C++ exception is thrown to JavaScript as Error with what() message (scapix::bridge::js::error as original value),
// conversion error as TypeError.

template <typename Class, typename... Args>
detail::value_result constructor(detail::param_t<Args>... params)
{
	return detail::return_js<detail::value_result>([&]
	{
		std::tuple<detail::arg_t<Args>...> args{detail::from_param<Args>(params)...};
		return std::apply([](auto&... a) { return std::make_shared<Class>(static_cast<Args&&>(a)...); }, args);
	});
}

template <typename Signature, Signature Function>
struct function_impl
{
	template <typename Type = remove_function_qualifiers_t<Signature>>
	struct select;

	template <typename R, typename... Args, typename Class>
	struct select<R(Class::*)(Args...)>
	{
		static detail::result_t<R> func(Class& obj, detail::param_t<Args>... params)
		{
			return detail::return_js<detail::result_t<R>>([&]() -> R
			{
				std::tuple<detail::arg_t<Args>...> args{detail::from_param<Args>(params)...};
				return std::apply([&](auto&... a) -> R { return (obj.*Function)(static_cast<Args&&>(a)...); }, args);
			});
		}
	};

	template <typename R, typename... Args>
	struct select<R(Args...)>
	{
		static detail::result_t<R> func(detail::param_t<Args>... params)
		{
			return detail::return_js<detail::result_t<R>>([&]() -> R
			{
				std::tuple<detail::arg_t<Args>...> args{detail::from_param<Args>(params)...};
				return std::apply([](auto&... a) -> R { return Function(static_cast<Args&&>(a)...); }, args);
			});
		}
	};
};

template <typename Signature, Signature Function>
constexpr auto function = &function_impl<Signature, Function>::template select<>::func;

namespace detail {

// JavaScript string, created once per thread (emval handles are per thread).

template <fixed_string Name>
const emscripten::val& js_string()
{
	static thread_local const emscripten::val string = emscripten::val::u8string(Name.data());
	return string;
}

} // namespace detail

// Base of C++ class implemented in JavaScript (emscripten::class_::allow_subclass):
// JavaScript object passed to implement(), or instance of JavaScript class created by extend().
//
// Generated wrapper overrides virtual functions:
//
//   pure:     call<R, "name">(args...)
//   non-pure: implemented<"name">() ? call<R, "name">(args...) : base::name(args...)
//
// R is reference: call<R, "name">(result, args...), result is member: mutable reference_result<R> (convert.h).

template <typename T>
class wrapper : public emscripten::wrapper<T>
{
public:

	template <typename... Args>
	explicit wrapper(emscripten::val&& self, Args&&... args) :
		emscripten::wrapper<T>(emscripten::val(self), std::forward<Args>(args)...),
		object(std::move(self))
	{
	}

protected:

	// JavaScript object implements method: not inherited bound C++ function of T (JavaScript class extending T),
	// calling it would call virtual function again.

	template <fixed_string Name>
	bool implemented() const
	{
		return detail::implemented(object, detail::js_string<Name>(), emscripten::internal::TypeID<T>::get());
	}

	// Calls JavaScript method, converts arguments and result.
	// JavaScript exception is thrown as scapix::bridge::js::error.

	template <typename R, fixed_string Name, typename... Args>
		requires (!std::is_reference_v<R>)
	R call(Args&&... args) const
	{
		return call_js<R>(object, detail::js_string<Name>(), std::forward<Args>(args)...);
	}

	// R is reference: result is stored in result, reference is valid until the method is called again
	// (like reference to class member).

	template <typename R, fixed_string Name, typename... Args>
		requires std::is_reference_v<R>
	R call(reference_result<R>& result, Args&&... args) const
	{
		return result.store(call_js<emscripten::val>(object, detail::js_string<Name>(), std::forward<Args>(args)...));
	}

private:

	emscripten::val object;
};

} // namespace scapix::bridge::js

#endif // SCAPIX_BRIDGE_JS_BIND_H
