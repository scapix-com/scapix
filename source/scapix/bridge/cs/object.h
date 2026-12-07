/*
	scapix/bridge/cs/object.h

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#ifndef SCAPIX_BRIDGE_CS_OBJECT_H
#define SCAPIX_BRIDGE_CS_OBJECT_H

#include <memory>
#include <cassert>
#include <concepts>
#include <scapix/bridge/cs/ref.h>
#include <scapix/bridge/cs/convert.h>

#ifdef ENABLE_IL2CPP
#define SCAPIX_NO_RESURRECTION
#endif

namespace scapix::bridge::cs {

class object_base
{
protected:

	object_base() = default;
	object_base(const object_base&) {}
	object_base(object_base&&) = default;
	object_base& operator =(const object_base&) { return *this; }
	object_base& operator =(object_base&&) = default;

private:

	friend struct api::cpp_api;

	template <typename T, typename ...Args>
	friend object_base* init(api::handle_type weak_wrapper, Args&&... args);

	template <typename Cs, typename Cpp, typename>
	friend struct convert_shared;

	void attach(ref<> weak, std::shared_ptr<object_base> shared)
	{
		//assert(!wrapper && !self);

		wrapper = std::move(weak);
		self = std::move(shared);
	}

	// to do: with indirect inheritance support,
	// wrappers should depend on actual object type.

	template <typename T>
	ref<> get_ref(std::shared_ptr<object_base> shared)
	{
		ref<> strong(wrapper);

		if (!strong)
		{
			strong = ref<>(api::class_info<T>::cs_api.create(this));
#ifdef SCAPIX_NO_RESURRECTION
			attach(ref<>(strong, ref_type::weak), shared);
#else
			attach(ref<>(strong, ref_type::weak_track_resurrection), shared);
#endif
		}

		return strong;
	}

	const std::shared_ptr<object_base>& scapix_shared() const
	{
		assert(self);
		return self;
	}

	// Fix: finalize is called on arbitrary thread. Also in Java?

	bool finalize()
	{
#ifdef SCAPIX_NO_RESURRECTION
		wrapper.reset();
		self.reset(); // might destroy this object
#else
		std::weak_ptr<object_base> weak_self(self);
		self.reset(); // might destroy this object

		if (auto shared_self = weak_self.lock())
		{
			self = std::move(shared_self);
			return false;
		}
#endif
		return true;
	}

	ref<> wrapper; // weak_track_resurrection
	std::shared_ptr<object_base> self;

};

// to do: inheritance should be private, not to expose protected members

template <typename T>
class object : public object_base
{
protected:

	object() = default;
	object(const object&) = default;
	object(object&&) = default;
	object& operator =(const object&) = default;
	object& operator =(object&&) = default;

};

template <typename T, typename ...Args>
object_base* init(api::handle_type weak_wrapper, Args&&... args)
{
	auto obj = std::make_shared<T>(std::forward<Args>(args)...);
	auto ptr = obj.get();
	ptr->attach(ref<>(weak_wrapper), std::move(obj));
	return ptr;
}

template <std::derived_from<object_base> T>
struct convert_shared<ref<>, T>
{
	static std::shared_ptr<T> cpp(ref<> v)
	{
		if (!v)
			return nullptr;

		return std::static_pointer_cast<T>(api::get_cpp(v)->scapix_shared());
	}

	static ref<> cs(std::shared_ptr<T> v)
	{
		if (!v)
			return nullptr;

		auto p = v.get();
		return p->template get_ref<T>(std::move(v));
	}
};

} // namespace scapix::bridge::cs

#endif // SCAPIX_BRIDGE_CS_OBJECT_H
