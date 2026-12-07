/*
	Lifetime of bridged C++ objects and their Objective-C objects (BridgeObject).

	Built with ARC, like generated code: ObjcCounter is declared the way Scapix generates
	Objective-C class for bridged C++ class Counter.

	Deadlocks fail the test by timeout (ctest).
*/

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <chrono>
#include <memory>
#include <mutex>
#include <random>
#include <thread>
#include <vector>

#include <scapix/bridge/objc/object.h>
#import <Foundation/Foundation.h>

namespace {

std::atomic<int> cpp_alive{0};
std::atomic<int> objc_alive{0};

struct Counter : scapix::bridge::objc::object<Counter>
{
	explicit Counter(int v = 0) : value(v) { ++cpp_alive; }
	Counter(const Counter& other) : object(other), value(other.value) { ++cpp_alive; }
	Counter(Counter&& other) noexcept : object(std::move(other)), value(other.value) { ++cpp_alive; }
	Counter& operator =(const Counter&) = default;
	Counter& operator =(Counter&&) noexcept = default;
	~Counter() { --cpp_alive; }

	int get() const { return value; }

	int value;
};

} // namespace

@interface ObjcCounter : BridgeObject
@property int tag; // Objective-C state of the object
-(instancetype)initWithValue:(int)value;
-(int)get;
@end

@implementation ObjcCounter

+(instancetype)allocWithZone:(struct _NSZone*)zone
{
	++objc_alive;
	return [super allocWithZone:zone];
}

-(void)dealloc
{
	--objc_alive;
}

-(instancetype)initWithValue:(int)value
{
	return scapix::bridge::objc::init<Counter, void(int)>(self, value);
}

-(int)get
{
	return scapix::bridge::objc::call<int (Counter::*)() const, &Counter::get, int>(self);
}

@end

namespace {

ObjcCounter* to_objc(std::shared_ptr<Counter> cpp)
{
	return scapix::bridge::objc::convert_objc<ObjcCounter*>(std::move(cpp));
}

std::shared_ptr<Counter> to_cpp(ObjcCounter* objc)
{
	return scapix::bridge::objc::convert_cpp<std::shared_ptr<Counter>>(objc);
}

bool none_alive()
{
	return cpp_alive == 0 && objc_alive == 0;
}

} // namespace

TEST_CASE("object created by Objective-C", "[objc][object]")
{
	@autoreleasepool
	{
		ObjcCounter* objc = [[ObjcCounter alloc] initWithValue:5];
		CHECK([objc get] == 5);

		auto cpp = to_cpp(objc);
		REQUIRE(cpp);
		CHECK(cpp->value == 5);
		CHECK(to_objc(cpp) == objc);
		CHECK(cpp_alive.load() == 1);
		CHECK(objc_alive.load() == 1);
	}

	CHECK(none_alive());
}

TEST_CASE("object created by C++, then held only by Objective-C", "[objc][object]")
{
	ObjcCounter* objc;

	@autoreleasepool
	{
		objc = to_objc(std::make_shared<Counter>(7));
	}

	CHECK(cpp_alive.load() == 1);
	CHECK(objc_alive.load() == 1);
	CHECK([objc get] == 7);

	@autoreleasepool
	{
		objc = nil;
	}

	CHECK(none_alive());
}

TEST_CASE("object held only by C++ keeps its Objective-C object", "[objc][object]")
{
	auto cpp = std::make_shared<Counter>(1);
	ObjcCounter* objc;

	@autoreleasepool
	{
		objc = to_objc(cpp);
		objc.tag = 42;
	}

	auto address = (__bridge void*)objc;

	@autoreleasepool
	{
		objc = nil;
	}

	CHECK(objc_alive.load() == 1);

	@autoreleasepool
	{
		ObjcCounter* again = to_objc(cpp);
		CHECK((__bridge void*)again == address);
		CHECK(again.tag == 42);
		CHECK(to_cpp(again) == cpp);
	}

	cpp.reset();
	CHECK(none_alive());
}

TEST_CASE("weak reference", "[objc][object]")
{
	__weak ObjcCounter* weak;
	auto cpp = std::make_shared<Counter>(3);

	@autoreleasepool
	{
		weak = to_objc(cpp);
	}

	CHECK(objc_alive.load() == 1);

	@autoreleasepool
	{
		// Objective-C held no references: loading weak reference keeps C++ object alive again.

		ObjcCounter* strong = weak;
		REQUIRE(strong != nil);
		cpp.reset();
		CHECK(cpp_alive.load() == 1);
		CHECK([strong get] == 3);
	}

	@autoreleasepool
	{
		CHECK(weak == nil);
	}

	CHECK(none_alive());
}

TEST_CASE("copied or moved C++ object keeps its own Objective-C object", "[objc][object]")
{
	auto cpp = std::make_shared<Counter>(9);

	@autoreleasepool
	{
		ObjcCounter* objc = to_objc(cpp);
		objc.tag = 1;

		{
			Counter moved(std::move(*cpp));
			Counter copied(*cpp);
			moved = std::move(copied);
			copied = moved;
		}

		CHECK(to_objc(cpp) == objc);
		CHECK(objc.tag == 1);
		CHECK([objc get] == 9);
	}

	cpp.reset();
	CHECK(none_alive());
}

// Worker threads use shared object (frequently replaced by main thread) in all ways:
// C++ to Objective-C conversion, weak reference loads, retain and release of strong references,
// while main thread and other workers release theirs.

TEST_CASE("concurrent retain, release and weak references", "[objc][object][threads]")
{
	constexpr auto duration = std::chrono::seconds(2);
	constexpr int workers = 8;

	std::mutex mutex;
	std::shared_ptr<Counter> shared_cpp;
	__weak ObjcCounter* shared_weak = nil;

	std::atomic<bool> stop{false};
	std::atomic<long> operations{0};
	std::atomic<long> failures{0};

	auto expect = [&](bool condition)
	{
		if (!condition)
			++failures;
	};

	auto worker = [&](unsigned seed)
	{
		std::mt19937 rng(seed);

		while (!stop)
		{
			@autoreleasepool
			{
				std::shared_ptr<Counter> cpp;
				ObjcCounter* from_weak;

				{
					std::lock_guard<std::mutex> lock(mutex);
					cpp = shared_cpp;
					from_weak = shared_weak;
				}

				if (!cpp)
					continue;

				int value = cpp->value;
				ObjcCounter* a = nil;
				ObjcCounter* b = nil;

				switch (rng() % 4)
				{
				case 0: // C++ to Objective-C, then release C++ reference first
					a = to_objc(cpp);
					cpp.reset();
					expect([a get] == value);
					break;

				case 1: // weak reference (possibly loaded after all other references are released)
					if (from_weak)
					{
						auto p = to_cpp(from_weak);
						expect(p && [from_weak get] == p->value);
					}
					break;

				case 2: // several strong references, released in random order
					a = to_objc(cpp);
					b = a;
					from_weak = nil;
					cpp.reset();
					if (rng() % 2)
						a = nil;
					else
						b = nil;
					expect([(a ? a : b) get] == value);
					break;

				case 3: // Objective-C to C++ to Objective-C
					a = to_objc(cpp);
					expect(to_objc(to_cpp(a)) == a);
					break;
				}

				++operations;
			}
		}
	};

	std::vector<std::thread> threads;

	for (int i = 0; i < workers; ++i)
		threads.emplace_back(worker, 1000 + i);

	int objects = 0;
	auto end = std::chrono::steady_clock::now() + duration;

	while (std::chrono::steady_clock::now() < end)
	{
		@autoreleasepool
		{
			auto cpp = std::make_shared<Counter>(++objects);
			ObjcCounter* objc = to_objc(cpp);
			std::shared_ptr<Counter> previous;

			std::lock_guard<std::mutex> lock(mutex);
			previous.swap(shared_cpp);
			shared_cpp = cpp;
			shared_weak = objc;
		}

		std::this_thread::sleep_for(std::chrono::microseconds(100));
	}

	stop = true;

	for (auto& thread : threads)
		thread.join();

	@autoreleasepool
	{
		std::lock_guard<std::mutex> lock(mutex);
		shared_cpp.reset();
		shared_weak = nil;
	}

	INFO(objects << " objects, " << operations.load() << " operations");
	CHECK(failures.load() == 0);
	CHECK(operations.load() > 0);
	CHECK(none_alive());
}
