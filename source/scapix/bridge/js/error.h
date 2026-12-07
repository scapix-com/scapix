/*
	scapix/bridge/js/error.h

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#ifndef SCAPIX_BRIDGE_JS_ERROR_H
#define SCAPIX_BRIDGE_JS_ERROR_H

#include <exception>
#include <string>
#include <utility>
#include <emscripten/val.h>
#include <scapix/bridge/js/runtime.h>

namespace scapix::bridge::js {

// JavaScript exception (any thrown value) in C++.
// Thrown back to JavaScript as the original value.

class error : public std::exception
{
public:

	explicit error(emscripten::val value) : value_(std::move(value)), message(detail::to_string(value_)) {}

	const char* what() const noexcept override { return message.c_str(); }
	const emscripten::val& value() const noexcept { return value_; }

private:

	emscripten::val value_;
	std::string message;
};

[[noreturn]] inline void throw_type_error(const std::string& message)
{
	throw error(emscripten::val::global("TypeError").new_(message));
}

// JavaScript value of the exception being handled (call from catch block):
// original value of scapix::bridge::js::error, otherwise Error with message from std::exception::what().

inline emscripten::val current_exception_js()
{
	try
	{
		throw;
	}
	catch (const error& e)
	{
		return e.value();
	}
	catch (const std::exception& e)
	{
		return emscripten::val::global("Error").new_(std::string(e.what()));
	}
	catch (...)
	{
		return emscripten::val::global("Error").new_(std::string("unknown C++ exception"));
	}
}

} // namespace scapix::bridge::js

#endif // SCAPIX_BRIDGE_JS_ERROR_H
