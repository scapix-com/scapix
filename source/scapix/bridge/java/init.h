/*
	scapix/bridge/java/init.h

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#ifndef SCAPIX_BRIDGE_JAVA_INIT_H
#define SCAPIX_BRIDGE_JAVA_INIT_H

#include <scapix/jni/native_method.h>
#include <scapix/jni/cpp_object.h>
#include <scapix/jni/cpp_function.h>
#include <scapix/jni/module.h>
#include <scapix/bridge/java/on_load.h>
#include <scapix/core/fixed_string.h>

// Native methods of generated Java classes: generated code names these, not scapix::jni internals.

namespace scapix::bridge::java {

// Native method "_init" of Java class ClassName: creates C++ peer T(args...).

template <fixed_string ClassName, typename T, typename ...Args>
inline constexpr auto init = &jni::cpp_object_of<ClassName, T>::template init<Args...>;

// Native method "call" of Java class implementing functional interface: calls C++ std::function<F>.

template <typename F>
inline constexpr auto call = &jni::cpp_function_peer_impl<F>::call;

} // namespace scapix::bridge::java

#endif // SCAPIX_BRIDGE_JAVA_INIT_H
