/*
	C++ classes bound to JavaScript the way Scapix generates bindings (scapix/bridge/js/bind.h):
	constructors and functions convert parameters and return values,
	JavaScript implements C++ virtual functions through scapix::bridge::js::wrapper.
*/

#include <catch2/catch_test_macros.hpp>

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include <scapix/bridge/js/init.h>
#include "js.h"

namespace {

using emscripten::val;
using scapix::bridge::js::convert_cpp;

int registry_alive = 0;

struct point
{
	int x = 0;
	int y = 0;
};

class shape
{
public:

	virtual ~shape() = default;
	virtual std::string name() const = 0;
	virtual std::vector<int> scale(const std::vector<int>& v, int k) const = 0;

	std::string describe() const { return "shape " + name(); }
};

class shape_scapix : public scapix::bridge::js::wrapper<shape>
{
public:

	EMSCRIPTEN_WRAPPER(shape_scapix);

	std::string name() const override { return call<std::string>("name"); }
	std::vector<int> scale(const std::vector<int>& v, int k) const override { return call<std::vector<int>>("scale", v, k); }
};

class registry
{
public:

	registry() { ++registry_alive; }
	registry(std::vector<std::string> names, int n) : names_(std::move(names)), n_(n) { ++registry_alive; }
	~registry() { --registry_alive; }

	const std::vector<std::string>& names() const { return names_; }
	void add(const std::string& name) { names_.push_back(name); }
	point move(point p, int dx) const { return {p.x + dx, p.y}; }
	std::string visit(std::function<std::string(int)> f) const { return f(n_); }

	std::shared_ptr<shape> last() const { return last_; }
	void last(std::shared_ptr<shape> s) { last_ = std::move(s); }

	static std::map<std::string, int> count(std::vector<std::string> words)
	{
		std::map<std::string, int> m;

		for (const auto& w : words)
			++m[w];

		return m;
	}

private:

	std::vector<std::string> names_;
	int n_ = 0;
	std::shared_ptr<shape> last_;
};

} // namespace

template <>
struct scapix::bridge::js::struct_<point>
{
	using fields = std::tuple
	<
		scapix::bridge::js::field<"x", &point::x>,
		scapix::bridge::js::field<"y", &point::y>
	>;
};

EMSCRIPTEN_BINDINGS(scapix_tests_bind)
{
	emscripten::class_<shape>("Shape")
		.smart_ptr<std::shared_ptr<shape>>("shared_ptr<shape>")
		.allow_subclass<shape_scapix, std::shared_ptr<shape_scapix>>("shape_scapix", "shared_ptr<shape_scapix>")
		.function("name", scapix::bridge::js::function<std::string (shape::*)() const, &shape::name>, emscripten::pure_virtual())
		.function("scale", scapix::bridge::js::function<std::vector<int> (shape::*)(const std::vector<int>&, int) const, &shape::scale>, emscripten::pure_virtual())
		.function("describe", scapix::bridge::js::function<std::string (shape::*)() const, &shape::describe>)
	;

	emscripten::class_<registry>("Registry")
		.smart_ptr<std::shared_ptr<registry>>("shared_ptr<registry>")
		.constructor(scapix::bridge::js::constructor<registry>)
		.constructor(scapix::bridge::js::constructor<registry, std::vector<std::string>, int>)
		.function("names", scapix::bridge::js::function<const std::vector<std::string>& (registry::*)() const, &registry::names>)
		.function("add", scapix::bridge::js::function<void (registry::*)(const std::string&), &registry::add>)
		.function("move", scapix::bridge::js::function<point (registry::*)(point, int) const, &registry::move>)
		.function("visit", scapix::bridge::js::function<std::string (registry::*)(std::function<std::string(int)>) const, &registry::visit>)
		.function("last", scapix::bridge::js::function<std::shared_ptr<shape> (registry::*)() const, &registry::last>)
		.function("last", scapix::bridge::js::function<void (registry::*)(std::shared_ptr<shape>), &registry::last>)
		.class_function("count", scapix::bridge::js::function<std::map<std::string, int> (std::vector<std::string>), &registry::count>)
	;
}

TEST_CASE("JavaScript object owns C++ object until delete()", "[js][bind]")
{
	REQUIRE(registry_alive == 0);

	auto r = val::module_property("Registry").new_();
	CHECK(registry_alive == 1);

	auto cpp = convert_cpp<std::shared_ptr<registry>>(r);
	r.call<void>("delete");
	CHECK(registry_alive == 1);

	cpp.reset();
	CHECK(registry_alive == 0);
}

TEST_CASE("constructor and functions convert parameters and return values", "[js][bind]")
{
	auto r = val::module_property("Registry").new_(js("['a', 'b']"), val(3));

	r.call<void>("add", val("c"));
	auto names = r.call<val>("names");
	CHECK(names.isArray());
	CHECK(convert_cpp<std::vector<std::string>>(names) == std::vector<std::string>{"a", "b", "c"});

	auto p = r.call<val>("move", js("({x: 1, y: 2})"), val(10));
	CHECK(p["x"].strictlyEquals(val(11)));
	CHECK(p["y"].strictlyEquals(val(2)));

	CHECK(r.call<std::string>("visit", js("(n) => 'n=' + n")) == "n=3");

	r.call<void>("delete");
}

TEST_CASE("static function", "[js][bind]")
{
	auto m = val::module_property("Registry").call<val>("count", js("['a', 'b', 'a']"));
	CHECK(m.instanceof(val::global("Map")));
	CHECK(m.call<val>("get", val("a")).strictlyEquals(val(2)));
	CHECK(m.call<val>("get", val("b")).strictlyEquals(val(1)));
}

TEST_CASE("JavaScript implements C++ virtual functions", "[js][bind]")
{
	auto s = val::module_property("Shape").call<val>("implement", js("({ name() { return 'js'; }, scale(v, k) { return v.map(x => x * k); } })"));
	CHECK(s.call<std::string>("describe") == "shape js");

	auto r = val::module_property("Registry").new_();
	r.call<void>("last", s);
	s.call<void>("delete");

	auto cpp = convert_cpp<std::shared_ptr<registry>>(r)->last();
	REQUIRE(cpp);
	CHECK(cpp->name() == "js");
	CHECK(cpp->scale({1, 2, 3}, 2) == std::vector<int>{2, 4, 6});

	r.call<void>("delete");
}
