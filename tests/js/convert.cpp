/*
	Conversions between C++ types and JavaScript values (scapix/bridge/js/convert.h).
*/

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_template_test_macros.hpp>

#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <emscripten/bind.h>
#include <scapix/bridge/js/convert.h>
#include "js.h"

namespace {

using emscripten::val;
using scapix::bridge::js::convert_cpp;
using scapix::bridge::js::convert_js;

enum class color { red, green, blue };

struct item {};

struct point
{
	double x = 0;
	double y = 0;
	std::vector<int> tags;
};

template <typename Cpp>
Cpp round_trip(const Cpp& value)
{
	return convert_cpp<Cpp>(convert_js<val>(value));
}

} // namespace

template <>
struct scapix::bridge::js::struct_<point>
{
	using fields = std::tuple
	<
		scapix::bridge::js::field<"x", &point::x>,
		scapix::bridge::js::field<"y", &point::y>,
		scapix::bridge::js::field<"tags", &point::tags>
	>;
};

EMSCRIPTEN_BINDINGS(scapix_tests_convert)
{
	emscripten::enum_<color>("Color")
		.value("red", color::red)
		.value("green", color::green)
		.value("blue", color::blue)
	;

	emscripten::class_<item>("Item")
		.smart_ptr<std::shared_ptr<item>>("shared_ptr<item>")
	;
}

TEST_CASE("arithmetic types", "[js][convert]")
{
	CHECK(convert_js<val>(42).strictlyEquals(val(42)));
	CHECK(convert_js<val>(true).strictlyEquals(val(true)));
	CHECK(convert_js<val>(4000000000u).strictlyEquals(js("4000000000")));
	CHECK(convert_js<val>(std::int64_t(-1)).strictlyEquals(js("-1n")));

	CHECK(convert_cpp<int>(js("-7")) == -7);
	CHECK(convert_cpp<double>(js("0.5")) == 0.5);
	CHECK(convert_cpp<bool>(js("false")) == false);
	CHECK(convert_cpp<std::int64_t>(js("-(2n ** 40n)")) == -(std::int64_t(1) << 40));
}

TEST_CASE("string", "[js][convert]")
{
	CHECK(convert_js<val>(std::string("abc")).strictlyEquals(val("abc")));
	CHECK(convert_cpp<std::string>(js("'\\u00e9\\u4e2d'")) == "\xC3\xA9\xE4\xB8\xAD");
	CHECK(round_trip(std::string()).empty());

	SECTION("embedded null")
	{
		const std::string s("a\0b", 3);
		CHECK(convert_js<val>(s)["length"].as<int>() == 3);
		CHECK(round_trip(s) == s);
	}
}

TEST_CASE("enum", "[js][convert]")
{
	auto green = convert_js<val>(color::green);
	CHECK(green.strictlyEquals(val::module_property("Color")["green"]));
	CHECK(convert_cpp<color>(green) == color::green);
}

TEST_CASE("shared_ptr to bound class", "[js][convert]")
{
	auto p = std::make_shared<item>();
	auto v = convert_js<val>(p);
	CHECK(v.instanceof(val::module_property("Item")));
	CHECK(p.use_count() == 2);
	CHECK(convert_cpp<std::shared_ptr<item>>(v) == p);

	v.call<void>("delete");
	CHECK(p.use_count() == 1);

	SECTION("null")
	{
		CHECK(convert_js<val>(std::shared_ptr<item>()).isNull());
		CHECK(convert_cpp<std::shared_ptr<item>>(val::null()) == nullptr);
	}
}

TEMPLATE_TEST_CASE("vector of numbers", "[js][convert][vector]",
	char, signed char, unsigned char, short, unsigned short, int, unsigned int,
	long, unsigned long, long long, unsigned long long, float, double)
{
	using limits = std::numeric_limits<TestType>;
	const std::vector<TestType> v = {TestType(0), TestType(1), limits::lowest(), limits::max()};

	val a = convert_js<val>(v);
	CHECK(a.isArray());
	CHECK(a["length"].as<int>() == 4);
	CHECK(a[1].strictlyEquals(convert_js<val>(TestType(1))));

	CHECK(convert_cpp<std::vector<TestType>>(a) == v);
	CHECK(round_trip(std::vector<TestType>()).empty());
}

TEST_CASE("vector of numbers from JavaScript", "[js][convert][vector]")
{
	CHECK(convert_cpp<std::vector<double>>(js("[1.5, -2, 3e10]")) == std::vector<double>{1.5, -2, 3e10});
	CHECK(convert_cpp<std::vector<double>>(js("new Float64Array([0.25, 4])")) == std::vector<double>{0.25, 4});
	CHECK(convert_cpp<std::vector<int>>(js("new Int32Array([1, -2])")) == std::vector<int>{1, -2});
	CHECK(convert_cpp<std::vector<std::uint8_t>>(js("new Uint8Array([7, 255])")) == std::vector<std::uint8_t>{7, 255});

	SECTION("64-bit integers from numbers or BigInts")
	{
		CHECK(convert_cpp<std::vector<std::int64_t>>(js("[1, -2]")) == std::vector<std::int64_t>{1, -2});
		CHECK(convert_cpp<std::vector<std::int64_t>>(js("[1n, -2n]")) == std::vector<std::int64_t>{1, -2});
	}
}

TEST_CASE("vector of non-numbers", "[js][convert][vector]")
{
	const std::vector<bool> bools = {true, false, true};
	CHECK(convert_js<val>(bools)[0].strictlyEquals(val(true)));
	CHECK(round_trip(bools) == bools);

	const std::vector<std::string> strings = {"a", "", "b"};
	CHECK(round_trip(strings) == strings);

	const std::vector<color> colors = {color::blue, color::red};
	CHECK(round_trip(colors) == colors);

	const std::vector<std::vector<int>> nested = {{1, 2}, {}, {3}};
	CHECK(convert_js<val>(nested)[0].isArray());
	CHECK(round_trip(nested) == nested);
}

TEST_CASE("map", "[js][convert]")
{
	const std::map<std::string, int> m = {{"a", 1}, {"b", 2}};
	auto v = convert_js<val>(m);
	CHECK(v.instanceof(val::global("Map")));
	CHECK(v["size"].as<int>() == 2);
	CHECK(v.call<val>("get", val("b")).strictlyEquals(val(2)));
	CHECK(convert_cpp<std::map<std::string, int>>(v) == m);

	CHECK(convert_cpp<std::map<int, std::string>>(js("new Map([[2, 'y'], [1, 'x']])")) == std::map<int, std::string>{{1, "x"}, {2, "y"}});
	CHECK(round_trip(std::map<int, int>()).empty());
}

TEST_CASE("unordered_map", "[js][convert]")
{
	const std::unordered_map<int, std::vector<std::string>> m = {{1, {"a"}}, {2, {"b", "c"}}};
	auto v = convert_js<val>(m);
	CHECK(v.instanceof(val::global("Map")));
	CHECK(convert_cpp<std::unordered_map<int, std::vector<std::string>>>(v) == m);
}

TEST_CASE("set", "[js][convert]")
{
	const std::set<int> s = {3, 1, 2};
	auto v = convert_js<val>(s);
	CHECK(v.instanceof(val::global("Set")));
	CHECK(v["size"].as<int>() == 3);
	CHECK(v.call<bool>("has", val(2)));
	CHECK(convert_cpp<std::set<int>>(v) == s);

	CHECK(convert_cpp<std::set<std::string>>(js("new Set(['b', 'a'])")) == std::set<std::string>{"a", "b"});
	CHECK(round_trip(std::set<int>()).empty());
}

TEST_CASE("unordered_set", "[js][convert]")
{
	const std::unordered_set<std::string> s = {"x", "y"};
	auto v = convert_js<val>(s);
	CHECK(v.instanceof(val::global("Set")));
	CHECK(convert_cpp<std::unordered_set<std::string>>(v) == s);
}

TEST_CASE("struct", "[js][convert]")
{
	auto v = convert_js<val>(point{1.5, -2, {7, 8}});
	CHECK(v["x"].strictlyEquals(val(1.5)));
	CHECK(v["y"].strictlyEquals(val(-2)));
	CHECK(convert_cpp<std::vector<int>>(v["tags"]) == std::vector<int>{7, 8});

	auto p = convert_cpp<point>(js("({x: 3, y: 4, tags: [5]})"));
	CHECK(p.x == 3);
	CHECK(p.y == 4);
	CHECK(p.tags == std::vector<int>{5});
}

TEST_CASE("std::function from JavaScript function", "[js][convert]")
{
	auto repeat = convert_cpp<std::function<std::string(int, const std::string&)>>(js("(n, s) => s.repeat(n)"));
	CHECK(repeat(3, "ab") == "ababab");

	auto sum = convert_cpp<std::function<double(std::vector<double>)>>(js("(a) => a.reduce((x, y) => x + y, 0)"));
	CHECK(sum({1, 2, 3.5}) == 6.5);

	auto log = js("[]");
	auto push = convert_cpp<std::function<void(int)>>(log["push"].call<val>("bind", log));
	push(5);
	push(6);
	CHECK(convert_cpp<std::vector<int>>(log) == std::vector<int>{5, 6});
}
