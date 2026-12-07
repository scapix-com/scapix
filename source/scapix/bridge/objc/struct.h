/*
	scapix/bridge/objc/struct.h

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#ifndef SCAPIX_BRIDGE_OBJC_STRUCT_H
#define SCAPIX_BRIDGE_OBJC_STRUCT_H

#include <type_traits>

namespace scapix::bridge::objc {

template <typename Struct>
struct struct_;

template <typename T, typename = void>
struct is_struct : std::false_type {};

template <typename T>
struct is_struct<T, std::void_t<typename struct_<T>::fields>> : std::true_type {};

template <typename T>
constexpr bool is_struct_v = is_struct<T>::value;

} // namespace scapix::bridge::objc

#endif // SCAPIX_BRIDGE_OBJC_STRUCT_H
