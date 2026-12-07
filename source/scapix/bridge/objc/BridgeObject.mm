/*
	scapix/bridge/objc/BridgeObject.mm

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#if __has_feature(objc_arc)
#error BridgeObject.mm overrides retain and release: compile it with -fno-objc-arc
#endif

#include <scapix/bridge/objc/object.h>
#import "BridgeObjectPrivate.h"

using scapix::bridge::objc::object_base;

namespace {

// Called when objc_refs changes from -1 to 0.
// Returns false if C++ object is gone.

bool acquire(os_unfair_lock& cpp_lock, const std::atomic<std::intptr_t>& objc_refs, std::shared_ptr<object_base>& cpp_shared, const std::weak_ptr<object_base>& cpp_weak)
{
	os_unfair_lock_lock(&cpp_lock);

	if (objc_refs >= 0 && !cpp_shared)
		cpp_shared = cpp_weak.lock();

	bool alive = static_cast<bool>(cpp_shared);

	os_unfair_lock_unlock(&cpp_lock);
	return alive;
}

// Called when objc_refs changes from 0 to -1.
// Caller must release returned reference to C++ object after unlocking: this may destroy C++ object.

std::shared_ptr<object_base> relinquish(os_unfair_lock& cpp_lock, const std::atomic<std::intptr_t>& objc_refs, std::shared_ptr<object_base>& cpp_shared)
{
	std::shared_ptr<object_base> last;

	os_unfair_lock_lock(&cpp_lock);

	if (objc_refs < 0)
		last.swap(cpp_shared);

	os_unfair_lock_unlock(&cpp_lock);
	return last;
}

} // namespace

@implementation BridgeObject

-(void)attachObject:(std::shared_ptr<object_base>)ptr
{
	os_unfair_lock_lock(&cpp_lock);

	cpp_object = ptr.get();
	cpp_weak = ptr;

	if (objc_refs >= 0)
		cpp_shared.swap(ptr);

	os_unfair_lock_unlock(&cpp_lock);

	// Reference held by C++ object (not counted in objc_refs).

	[super retain];
}

-(void)detachObject
{
	// Reference held by C++ object (not counted in objc_refs).

	[super release];
}

-(instancetype)retain
{
	if (objc_refs.fetch_add(1) == -1)
		acquire(cpp_lock, objc_refs, cpp_shared, cpp_weak);

	return [super retain];
}

-(BOOL)retainWeakReference
{
	// Called by objc_loadWeakRetained() with runtime's side table locked.
	// Taking cpp_lock here is safe: it is never held while calling into the runtime.

	if (objc_refs.fetch_add(1) == -1 && !acquire(cpp_lock, objc_refs, cpp_shared, cpp_weak))
	{
		// C++ object is gone: it released this object, which is about to be deallocated.

		--objc_refs;
		return NO;
	}

	// Succeeds: this object is not deallocating while C++ object (holding a reference to it) is alive.

	return [super retainWeakReference];
}

-(oneway void)release
{
	// If this is the last Objective-C reference, release reference to C++ object
	// after [super release] (at the end of scope): this may destroy C++ object,
	// which then releases (and deallocates) this object.

	std::shared_ptr<object_base> last;

	if (objc_refs.fetch_sub(1) == 0)
		last = relinquish(cpp_lock, objc_refs, cpp_shared);

	[super release];
}

@end

namespace scapix::bridge::objc {

void release_wrapper(CFTypeRef wrapper) noexcept
{
	[(__bridge BridgeObject*)wrapper detachObject];
}

} // namespace scapix::bridge::objc
