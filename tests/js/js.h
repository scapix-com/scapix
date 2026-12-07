/*
	Test helpers for JavaScript bridge.
*/

#ifndef SCAPIX_TESTS_JS_JS_H
#define SCAPIX_TESTS_JS_JS_H

#include <utility>
#include <emscripten/val.h>

// Evaluates JavaScript expression in global scope.

inline emscripten::val js(const char* expression)
{
	return emscripten::val::global("eval")(emscripten::val(expression));
}

// Calls JavaScript function, returns thrown value (undefined if nothing was thrown).

template <typename... Args>
emscripten::val js_thrown(const emscripten::val& func, Args&&... args)
{
	return js("(f, ...args) => { try { f(...args); } catch (e) { return e; } }")(func, std::forward<Args>(args)...);
}

#endif // SCAPIX_TESTS_JS_JS_H
