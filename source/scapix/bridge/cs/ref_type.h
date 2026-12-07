/*
	scapix/bridge/cs/ref_type.h

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#ifndef SCAPIX_BRIDGE_CS_REF_TYPE_H
#define SCAPIX_BRIDGE_CS_REF_TYPE_H

namespace scapix::bridge::cs {

enum class ref_type
{
	weak,
	weak_track_resurrection,
	normal,
	pinned,
};

} // namespace scapix::bridge::cs

#endif // SCAPIX_BRIDGE_CS_REF_TYPE_H
