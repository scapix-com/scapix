/*
	scapix/bridge/cs/exception.h

	Copyright (c) 2019-2026 Boris Rasin (boris@scapix.com)
*/

#ifndef SCAPIX_BRIDGE_CS_EXCEPTION_H
#define SCAPIX_BRIDGE_CS_EXCEPTION_H

#include <string>
#include <exception>
#include <scapix/bridge/cs/api.h>
#include <scapix/bridge/cs/ref.h>

namespace scapix::bridge::cs {

class exception : public std::exception
{
public:

	virtual const char* what() const noexcept override { return message().c_str(); }

	api::handle_type release()
	{
		return cs_exception.release();
	}

	const std::string& message() const
	{
		if (msg.empty())
			get_message();

		return msg;
	}

private:

	friend void api::throw_exception();

	exception(api::handle_type e) : cs_exception(e) {}

private:

	void get_message() const
	{
		api::funcs.get_exception_message(cs_exception.get(), &msg);
	}

	ref<> cs_exception;
	mutable std::string msg;

};

} // namespace scapix::bridge::cs

#endif // SCAPIX_BRIDGE_CS_EXCEPTION_H
