/*
	Conversions between C++ types and JavaScript values (scapix/bridge/js/convert.h).
*/

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_template_test_macros.hpp>

#include <array>
#include <cstdint>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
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
using scapix::bridge::js::error;

enum class color { red, green, blue };

struct item {};

struct point
{
	double x = 0;
	double y = 0;
	std::vector<int> tags;
};

struct handler
{
	int id = 0;
	std::function<std::string(int)> callback;
};

template <typename Cpp>
Cpp round_trip(const Cpp& value)
{
	return convert_cpp<Cpp>(convert_js(value));
}

// JavaScript TypeError thrown by conversion of value to Cpp.

template <typename Cpp>
bool throws_type_error(const val& value)
{
	try
	{
		convert_cpp<Cpp>(value);
	}
	catch (const error& e)
	{
		return e.value().instanceof(val::global("TypeError"));
	}

	return false;
}

// Callable counting its copies, larger than std::function small buffer: moving std::function doesn't copy it.

struct copy_counter
{
	explicit copy_counter(int& copies) : copies(&copies) {}
	copy_counter(const copy_counter& other) : copies(other.copies) { ++*copies; }
	copy_counter(copy_counter&&) noexcept = default;

	std::string operator()(int i) const { return std::to_string(i); }

	int* copies;
	std::array<char, 64> large{};
};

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

template <>
struct scapix::bridge::js::struct_<handler>
{
	using fields = std::tuple
	<
		scapix::bridge::js::field<"id", &handler::id>,
		scapix::bridge::js::field<"callback", &handler::callback>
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
	CHECK(convert_js(42).strictlyEquals(val(42)));
	CHECK(convert_js(true).strictlyEquals(val(true)));
	CHECK(convert_js(4000000000u).strictlyEquals(js("4000000000")));
	CHECK(convert_js(std::int64_t(-1)).strictlyEquals(js("-1n")));

	CHECK(convert_cpp<int>(js("-7")) == -7);
	CHECK(convert_cpp<double>(js("0.5")) == 0.5);
	CHECK(convert_cpp<bool>(js("false")) == false);
	CHECK(convert_cpp<std::int64_t>(js("-(2n ** 40n)")) == -(std::int64_t(1) << 40));
}

TEST_CASE("string", "[js][convert]")
{
	CHECK(convert_js(std::string("abc")).strictlyEquals(val("abc")));
	CHECK(convert_cpp<std::string>(js("'\\u00e9\\u4e2d'")) == "\xC3\xA9\xE4\xB8\xAD");
	CHECK(round_trip(std::string()).empty());

	SECTION("embedded null")
	{
		const std::string s("a\0b", 3);
		CHECK(convert_js(s)["length"].as<int>() == 3);
		CHECK(round_trip(s) == s);
	}
}

TEST_CASE("enum", "[js][convert]")
{
	auto green = convert_js(color::green);
	CHECK(green.strictlyEquals(val::module_property("Color")["green"]));
	CHECK(convert_cpp<color>(green) == color::green);
}

TEST_CASE("shared_ptr to bound class", "[js][convert]")
{
	auto p = std::make_shared<item>();
	auto v = convert_js(p);
	CHECK(v.instanceof(val::module_property("Item")));
	CHECK(p.use_count() == 2);
	CHECK(convert_cpp<std::shared_ptr<item>>(v) == p);

	v.call<void>("delete");
	CHECK(p.use_count() == 1);

	SECTION("null")
	{
		CHECK(convert_js(std::shared_ptr<item>()).isNull());
		CHECK(convert_cpp<std::shared_ptr<item>>(val::null()) == nullptr);
	}
}

TEMPLATE_TEST_CASE("vector of numbers", "[js][convert][vector]",
	char, signed char, unsigned char, short, unsigned short, int, unsigned int,
	long, unsigned long, long long, unsigned long long, float, double)
{
	using limits = std::numeric_limits<TestType>;
	const std::vector<TestType> v = {TestType(0), TestType(1), limits::lowest(), limits::max()};

	val a = convert_js(v);
	CHECK(a.isArray());
	CHECK(a["length"].as<int>() == 4);
	CHECK(a[1].strictlyEquals(convert_js(TestType(1))));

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
	CHECK(convert_js(bools)[0].strictlyEquals(val(true)));
	CHECK(round_trip(bools) == bools);

	const std::vector<std::string> strings = {"a", "", "b"};
	CHECK(round_trip(strings) == strings);

	const std::vector<color> colors = {color::blue, color::red};
	CHECK(round_trip(colors) == colors);

	const std::vector<std::vector<int>> nested = {{1, 2}, {}, {3}};
	CHECK(convert_js(nested)[0].isArray());
	CHECK(round_trip(nested) == nested);
}

TEST_CASE("vector from any iterable", "[js][convert][vector]")
{
	CHECK(convert_cpp<std::vector<int>>(js("new Set([3, 1])")) == std::vector<int>{3, 1});
	CHECK(convert_cpp<std::vector<int>>(js("(function* () { yield 4; yield 5; })()")) == std::vector<int>{4, 5});
	CHECK(convert_cpp<std::vector<int>>(js("new Int16Array([-1, 2])")) == std::vector<int>{-1, 2});
	CHECK(convert_cpp<std::vector<std::string>>(js("new Map([['a', 1], ['b', 2]]).keys()")) == std::vector<std::string>{"a", "b"});
	CHECK(convert_cpp<std::vector<std::vector<int>>>(js("[new Set([1]), [2, 3]]")) == std::vector<std::vector<int>>{{1}, {2, 3}});
}

TEST_CASE("vector from non-iterable throws TypeError", "[js][convert][vector]")
{
	CHECK(throws_type_error<std::vector<int>>(js("5")));
	CHECK(throws_type_error<std::vector<int>>(js("'abc'")));
	CHECK(throws_type_error<std::vector<std::string>>(js("({length: 1})")));
	CHECK(throws_type_error<std::vector<std::string>>(val::null()));
	CHECK(throws_type_error<std::vector<std::string>>(val::undefined()));
}

TEST_CASE("map", "[js][convert]")
{
	const std::map<std::string, int> m = {{"a", 1}, {"b", 2}};
	auto v = convert_js(m);
	CHECK(v.instanceof(val::global("Map")));
	CHECK(v["size"].as<int>() == 2);
	CHECK(v.call<val>("get", val("b")).strictlyEquals(val(2)));
	CHECK(convert_cpp<std::map<std::string, int>>(v) == m);

	CHECK(convert_cpp<std::map<int, std::string>>(js("new Map([[2, 'y'], [1, 'x']])")) == std::map<int, std::string>{{1, "x"}, {2, "y"}});
	CHECK(round_trip(std::map<int, int>()).empty());
}

TEST_CASE("map from iterable of pairs or object", "[js][convert]")
{
	CHECK(convert_cpp<std::map<int, std::string>>(js("[[2, 'y'], [1, 'x']]")) == std::map<int, std::string>{{1, "x"}, {2, "y"}});
	CHECK(convert_cpp<std::map<std::string, int>>(js("({a: 1, b: 2})")) == std::map<std::string, int>{{"a", 1}, {"b", 2}});
	CHECK(convert_cpp<std::unordered_map<std::string, std::vector<int>>>(js("({a: [1], b: []})")) == std::unordered_map<std::string, std::vector<int>>{{"a", {1}}, {"b", {}}});
	CHECK(convert_cpp<std::map<std::string, int>>(js("({})")).empty());

	CHECK(throws_type_error<std::map<std::string, int>>(js("42")));
	CHECK(throws_type_error<std::map<std::string, int>>(val::null()));
}

TEST_CASE("unordered_map", "[js][convert]")
{
	const std::unordered_map<int, std::vector<std::string>> m = {{1, {"a"}}, {2, {"b", "c"}}};
	auto v = convert_js(m);
	CHECK(v.instanceof(val::global("Map")));
	CHECK(convert_cpp<std::unordered_map<int, std::vector<std::string>>>(v) == m);
}

TEST_CASE("set", "[js][convert]")
{
	const std::set<int> s = {3, 1, 2};
	auto v = convert_js(s);
	CHECK(v.instanceof(val::global("Set")));
	CHECK(v["size"].as<int>() == 3);
	CHECK(v.call<bool>("has", val(2)));
	CHECK(convert_cpp<std::set<int>>(v) == s);

	CHECK(convert_cpp<std::set<std::string>>(js("new Set(['b', 'a'])")) == std::set<std::string>{"a", "b"});
	CHECK(round_trip(std::set<int>()).empty());

	CHECK(convert_cpp<std::set<int>>(js("[3, 1, 3]")) == std::set<int>{1, 3});
	CHECK(throws_type_error<std::set<int>>(js("({})")));
}

TEST_CASE("unordered_set", "[js][convert]")
{
	const std::unordered_set<std::string> s = {"x", "y"};
	auto v = convert_js(s);
	CHECK(v.instanceof(val::global("Set")));
	CHECK(convert_cpp<std::unordered_set<std::string>>(v) == s);
}

TEST_CASE("struct", "[js][convert]")
{
	auto v = convert_js(point{1.5, -2, {7, 8}});
	CHECK(v["x"].strictlyEquals(val(1.5)));
	CHECK(v["y"].strictlyEquals(val(-2)));
	CHECK(convert_cpp<std::vector<int>>(v["tags"]) == std::vector<int>{7, 8});

	auto p = convert_cpp<point>(js("({x: 3, y: 4, tags: [5]})"));
	CHECK(p.x == 3);
	CHECK(p.y == 4);
	CHECK(p.tags == std::vector<int>{5});

	CHECK(throws_type_error<point>(val::null()));
	CHECK(throws_type_error<point>(js("({x: 1, y: 2, tags: 3})")));
}

TEST_CASE("struct with std::function field", "[js][convert]")
{
	auto v = convert_js(handler{7, [](int n) { return "n=" + std::to_string(n); }});
	CHECK(v["id"].strictlyEquals(val(7)));
	CHECK(v["callback"].typeOf().as<std::string>() == "function");
	CHECK(v["callback"](val(3)).as<std::string>() == "n=3");

	auto h = convert_cpp<handler>(js("({id: 1, callback: (n) => 'js ' + n})"));
	CHECK(h.id == 1);
	CHECK(h.callback(2) == "js 2");

	CHECK(!convert_cpp<handler>(js("({id: 1, callback: null})")).callback);
	CHECK(convert_js(handler{})["callback"].isNull());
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

	SECTION("null and undefined: empty std::function")
	{
		CHECK(!convert_cpp<std::function<void()>>(val::null()));
		CHECK(!convert_cpp<std::function<void()>>(val::undefined()));
		CHECK(throws_type_error<std::function<void()>>(js("42")));
	}

	SECTION("converted back: original JavaScript function")
	{
		auto f = js("(x) => x + 1");
		CHECK(convert_js(convert_cpp<std::function<int(int)>>(f)).strictlyEquals(f));
	}
}

TEST_CASE("JavaScript exception in std::function from JavaScript function", "[js][convert][exception]")
{
	auto f = convert_cpp<std::function<void()>>(js("() => { throw new RangeError('bad'); }"));

	try
	{
		f();
		FAIL("no exception");
	}
	catch (const error& e)
	{
		CHECK(e.value().instanceof(val::global("RangeError")));
		CHECK(e.value()["message"].as<std::string>() == "bad");
		CHECK(std::string(e.what()) == "RangeError: bad");
	}

	SECTION("any thrown value")
	{
		auto g = convert_cpp<std::function<int()>>(js("() => { throw 'oops'; }"));

		try
		{
			g();
			FAIL("no exception");
		}
		catch (const error& e)
		{
			CHECK(e.value().strictlyEquals(val("oops")));
			CHECK(std::string(e.what()) == "oops");
		}
	}

	SECTION("result conversion error")
	{
		auto g = convert_cpp<std::function<std::vector<int>()>>(js("() => 5"));
		CHECK_THROWS_AS(g(), error);
	}
}

TEST_CASE("std::function to JavaScript function", "[js][convert]")
{
	auto add = convert_js(std::function<int(int, int)>([](int a, int b) { return a + b; }));
	CHECK(add.typeOf().as<std::string>() == "function");
	CHECK(add(val(2), val(3)).strictlyEquals(val(5)));

	auto words = convert_js(std::function<std::vector<std::string>(std::map<std::string, int>)>([](const std::map<std::string, int>& m)
	{
		std::vector<std::string> v;

		for (const auto& [key, n] : m)
			v.insert(v.end(), n, key);

		return v;
	}));
	CHECK(convert_cpp<std::vector<std::string>>(words(js("({a: 2, b: 1})"))) == std::vector<std::string>{"a", "a", "b"});

	int called = 0;
	auto increment = convert_js(std::function<void()>([&] { ++called; }));
	CHECK(increment().isUndefined());
	increment();
	CHECK(called == 2);

	CHECK(convert_js(std::function<void()>()).isNull());

	SECTION("C++ exception: JavaScript Error")
	{
		auto fail = convert_js(std::function<void(std::string)>([](std::string message) { throw std::invalid_argument(message); }));
		auto e = js_thrown(fail, val("bad argument"));
		CHECK(e.instanceof(val::global("Error")));
		CHECK(e["message"].as<std::string>() == "bad argument");
	}

	SECTION("argument conversion error: JavaScript TypeError")
	{
		auto sum = convert_js(std::function<int(std::vector<int>)>([](const std::vector<int>& v) { return int(v.size()); }));
		CHECK(js_thrown(sum, val(5)).instanceof(val::global("TypeError")));
		CHECK(js_thrown(sum).instanceof(val::global("TypeError")));
	}

	SECTION("JavaScript exception thrown through C++: original value")
	{
		auto call = convert_js(std::function<void(std::function<void()>)>([](std::function<void()> f) { f(); }));
		auto thrown = js("new SyntaxError('from JavaScript')");
		CHECK(js_thrown(call, js("(e) => () => { throw e; }")(thrown)).strictlyEquals(thrown));
	}
}

TEST_CASE("std::function moved from rvalue, copied from lvalue", "[js][convert]")
{
	using function = std::function<std::string(int)>;

	int copies = 0;
	function f{copy_counter(copies)};
	REQUIRE(copies == 0);

	SECTION("std::function")
	{
		auto copied = convert_js(f);
		CHECK(copies == 1);

		auto moved = convert_js(std::move(f));
		CHECK(copies == 1);
		CHECK(moved(val(1)).as<std::string>() == "1");
	}

	SECTION("struct field")
	{
		handler h{1, f};
		copies = 0;

		convert_js(h);
		CHECK(copies == 1);

		auto moved = convert_js(std::move(h));
		CHECK(copies == 1);
		CHECK(moved["callback"](val(2)).as<std::string>() == "2");
	}

	SECTION("vector element, map value")
	{
		std::vector<function> v(1, f);
		std::map<std::string, function> m;
		m.emplace("a", f);
		copies = 0;

		convert_js(v);
		convert_js(m);
		CHECK(copies == 2);

		auto moved_v = convert_js(std::move(v));
		auto moved_m = convert_js(std::move(m));
		CHECK(copies == 2);
		CHECK(moved_v[0](val(3)).as<std::string>() == "3");
		CHECK(moved_m.call<val>("get", val("a"))(val(4)).as<std::string>() == "4");
	}

	SECTION("argument of JavaScript function")
	{
		CHECK(scapix::bridge::js::call_js<std::string>(js("(f) => f(5)"), nullptr, std::move(f)) == "5");
		CHECK(copies == 0);
	}

	SECTION("result of C++ function called from JavaScript")
	{
		auto make = convert_js(std::function<function()>([&] { return function{copy_counter(copies)}; }));
		CHECK(make()(val(6)).as<std::string>() == "6");
		CHECK(copies == 0);
	}
}

TEST_CASE("std::function returning reference from JavaScript function", "[js][convert]")
{
	// result is stored in std::function target: reference is valid until the function is called again

	auto f = convert_cpp<std::function<const std::vector<int>&(int)>>(js("(n) => [n, n]"));

	const auto& r1 = f(1);
	CHECK(r1 == std::vector<int>{1, 1});

	const auto& r2 = f(2);
	CHECK(&r1 == &r2);
	CHECK(r1 == std::vector<int>{2, 2});

	// copy stores its own result

	auto g = f;
	const auto& r3 = g(3);
	CHECK(&r3 != &r1);
	CHECK(r3 == std::vector<int>{3, 3});
	CHECK(r1 == std::vector<int>{2, 2});
}

// Converted type without default constructor: reference result is stored in std::optional.

struct no_default
{
	explicit no_default(int v) : value(v) {}
	int value;
};

template <>
struct scapix::bridge::js::convert<no_default>
{
	static val js(const no_default& v) { return val(v.value); }
	static no_default cpp(const val& v) { return no_default(v.as<int>()); }
};

TEST_CASE("reference result storage", "[js][convert]")
{
	using scapix::bridge::js::reference_result;

	// default constructible: stored directly; no default constructor: std::optional; bridged object: std::shared_ptr

	STATIC_CHECK(sizeof(reference_result<const std::string&>) == sizeof(std::string));
	STATIC_CHECK(sizeof(reference_result<const std::vector<int>&>) == sizeof(std::vector<int>));
	STATIC_CHECK(sizeof(reference_result<const no_default&>) == sizeof(std::optional<no_default>));

	auto f = convert_cpp<std::function<const no_default&(int)>>(js("(n) => n * 2"));

	const auto& r1 = f(1);
	CHECK(r1.value == 2);

	const auto& r2 = f(2);
	CHECK(&r1 == &r2);
	CHECK(r1.value == 4);
}
