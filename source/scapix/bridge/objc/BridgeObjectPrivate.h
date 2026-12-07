#import "BridgeObject.h"

#include <memory>
#include <atomic>
#include <cstdint>
#include <os/lock.h>

namespace scapix::bridge::objc {

class object_base;

} // namespace scapix::bridge::objc

// BridgeObject and its C++ object keep each other alive while Objective-C holds references to BridgeObject.
//
// C++ object holds one reference to BridgeObject: from attachObject: to detachObject (called by C++ object destructor).
// It is not counted in objc_refs, which counts references held by Objective-C:
//
// - When Objective-C acquires its first reference, BridgeObject acquires (shared) reference to C++ object.
// - When Objective-C releases its last reference, BridgeObject releases (shared) reference to C++ object.
//   When C++ releases its last reference, C++ object is destroyed, and it releases BridgeObject.

@interface BridgeObject ()
{
	// References held by Objective-C, minus one: alloc returns a reference -retain does not see.
	// -1 when Objective-C holds no references.

	std::atomic<std::intptr_t> objc_refs;

	// Guards cpp_shared, when objc_refs changes between -1 and 0.
	// Never held while calling into Objective-C runtime or destroying C++ object:
	// runtime calls retainWeakReference with its own lock held.

	os_unfair_lock cpp_lock;
	std::shared_ptr<scapix::bridge::objc::object_base> cpp_shared;

	@public

	// Set by attachObject:, never changed.

	std::weak_ptr<scapix::bridge::objc::object_base> cpp_weak;
	scapix::bridge::objc::object_base* cpp_object;
}

-(void)attachObject:(std::shared_ptr<scapix::bridge::objc::object_base>)ptr;
-(void)detachObject;

@end
