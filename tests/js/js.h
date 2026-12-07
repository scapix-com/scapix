/*
	Test helpers for JavaScript bridge.
*/

#ifndef SCAPIX_TESTS_JS_JS_H
#define SCAPIX_TESTS_JS_JS_H

#include <emscripten/val.h>

// Evaluates JavaScript expression in global scope.

inline emscripten::val js(const char* expression)
{
	return emscripten::val::global("eval")(emscripten::val(expression));
}

#endif // SCAPIX_TESTS_JS_JS_H
