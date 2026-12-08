/*
	scapix/bridge/js/runtime.cpp

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#include <cstdlib>
#include <memory>
#include <emscripten/em_js.h>
#include <emscripten/bind.h>
#include <scapix/bridge/js/runtime.h>
#include <scapix/bridge/js/error.h>

// EM_JS functions are only called through C++ functions below: headers using them link this object file
// (JavaScript code and result type registration) from static library.

using emscripten::EM_VAL;

EM_JS_DEPS(scapix_bridge_js, "$Emval,$whenDependentTypesAreResolved,$registeredTypes,$getWasmTableEntry,$stringToNewUTF8,$stackSave,$stackRestore,_emval_decref");

// Result returned from C++ to JavaScript (runtime.h): exception is thrown by JavaScript after Wasm returns.
// Registered as wrapper of type converting the result (in TypeScript generation mode: as that type).

EM_JS(void, scapix_js_register_result, (const void* result, const void* type, int kind), {
	var exceptions = Module["scapixExceptions"] ||= [];
	var converters = [
		(type) => (wire) => { if (wire) throw exceptions.pop(); },
		(type) => (wire) => { if (wire !== wire && exceptions.length) throw exceptions.pop(); return wire; },
		(type) => (wire) => { if (wire === 1) throw exceptions.pop(); return type.fromWireType(wire); },
		(type) => (wire) => { if (wire === 2) throw exceptions.pop(); return type.fromWireType(wire); },
		(type) => (wire) => { if (wire !== wire) throw exceptions.pop(); return type.fromWireType(wire); },
		(type) => (wire) => { if (!wire) throw exceptions.pop(); return type.fromWireType(wire); }
	];
	whenDependentTypesAreResolved([result], [type], ([type]) => [type.fromWireType ? {
		name: type.name,
		fromWireType: converters[kind](type),
		toWireType: (destructors, value) => type.toWireType(destructors, value)
	} : type]);
});

EM_JS(void, scapix_js_set_exception, (EM_VAL exception), {
	(Module["scapixExceptions"] ||= []).push(Emval.toValue(exception));
	__emval_decref(exception);
});

EM_JS(int, scapix_js_kind, (EM_VAL value), {
	var v = Emval.toValue(value);
	if (v == null) return 0;
	switch (typeof v) {
		case "function": return 2;
		case "object": return typeof v[Symbol.iterator] === "function" ? 3 : 4;
		default: return 1;
	}
});

EM_JS(EM_VAL, scapix_js_call, (EM_VAL target, EM_VAL method, EM_VAL args, bool* failed), {
	var sp = stackSave();
	try {
		var t = Emval.toValue(target);
		var m = Emval.toValue(method);
		var a = Emval.toValue(args);
		return Emval.toHandle(m === undefined ? t(...a) : t[m](...a));
	} catch (e) {
		stackRestore(sp);
		if (e instanceof WebAssembly.Exception) throw e;
		HEAP8[failed] = 1;
		return Emval.toHandle(e);
	}
});

EM_JS(EM_VAL, scapix_js_make_function, (void* invoke, void* destroy, void* data), {
	var registry = Module["scapixFunctions"] ||= new FinalizationRegistry((held) => getWasmTableEntry(held[0])(held[1]));
	var f = (...args) => {
		var handle = getWasmTableEntry(invoke)(data, Emval.toHandle(args));
		if (handle === 1) throw Module["scapixExceptions"].pop();
		var result = Emval.toValue(handle);
		__emval_decref(handle);
		return result;
	};
	registry.register(f, [destroy, data]);
	return Emval.toHandle(f);
});

EM_JS(bool, scapix_js_implemented, (EM_VAL object, EM_VAL method, const void* type), {
	var m = Emval.toValue(method);
	var f = Emval.toValue(object)[m];
	return typeof f === "function" && f !== registeredTypes[type].registeredClass.instancePrototype[m];
});

EM_JS(char*, scapix_js_to_string, (EM_VAL value), {
	var v = Emval.toValue(value);
	var s;
	try { s = String(v); } catch (e) { s = Object.prototype.toString.call(v); }
	return stringToNewUTF8(s);
});

namespace scapix::bridge::js::detail {

kind kind_of(const emscripten::val& value)
{
	if (value.isNull() || value.isUndefined())
		return kind::nullish;

	return static_cast<kind>(scapix_js_kind(value.as_handle()));
}

emscripten::val call(const emscripten::val& target, const emscripten::val& method, const emscripten::val& args)
{
	bool failed = false;
	auto result = emscripten::val::take_ownership(scapix_js_call(target.as_handle(), method.as_handle(), args.as_handle(), &failed));

	if (failed)
		throw error(std::move(result));

	return result;
}

emscripten::val make_function(EM_VAL (*invoke)(void* data, EM_VAL args), void (*destroy)(void* data), void* data)
{
	return emscripten::val::take_ownership(scapix_js_make_function(reinterpret_cast<void*>(invoke), reinterpret_cast<void*>(destroy), data));
}

bool implemented(const emscripten::val& object, const emscripten::val& method, emscripten::internal::TYPEID type)
{
	return scapix_js_implemented(object.as_handle(), method.as_handle(), type);
}

std::string to_string(const emscripten::val& value)
{
	std::unique_ptr<char, decltype(&std::free)> str(scapix_js_to_string(value.as_handle()), &std::free);
	return str.get();
}

bool register_result(emscripten::internal::TYPEID result, emscripten::internal::TYPEID type, result_kind kind)
{
	scapix_js_register_result(result, type, static_cast<int>(kind));
	return true;
}

void set_exception() noexcept
{
	scapix_js_set_exception(current_exception_js().release_ownership());
}

} // namespace scapix::bridge::js::detail

EMSCRIPTEN_BINDINGS(scapix_bridge_js)
{
	using emscripten::internal::TypeID;
	using namespace scapix::bridge::js::detail;

	register_result(TypeID<void_result>::get(), TypeID<void>::get(), result_kind::void_);
	register_result(TypeID<number_result>::get(), TypeID<double>::get(), result_kind::number);
	register_result(TypeID<value_result>::get(), TypeID<emscripten::val>::get(), result_kind::value);
}
