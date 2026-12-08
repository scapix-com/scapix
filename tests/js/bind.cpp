/*
	C++ classes bound to JavaScript the way Scapix generates bindings (scapix/bridge/js/bind.h):
	constructors and functions take and return C++ types, C++ exceptions are thrown to JavaScript,
	JavaScript implements C++ virtual functions through scapix::bridge::js::wrapper.
*/

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>

#include <emscripten/stack.h>
#include <scapix/bridge/js/init.h>
#include "js.h"

namespace {

using emscripten::val;
using scapix::bridge::js::convert_cpp;
using scapix::bridge::js::error;

int registry_alive = 0;

enum class state
{
	empty,
	filled
};

struct point
{
	int x = 0;
	int y = 0;
};

class shape : public scapix::bridge::js::object<shape>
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

	using scapix::bridge::js::wrapper<shape>::wrapper;

	std::string name() const override { return call<std::string, "name">(); }
	std::vector<int> scale(const std::vector<int>& p1, int p2) const override { return call<std::vector<int>, "scale">(std::forward<const std::vector<int>&>(p1), std::forward<int>(p2)); }
};

class producer
{
public:

	virtual ~producer() = default;
	virtual void produce(std::function<void(int)> sink) const = 0;

	std::vector<int> collect() const
	{
		std::vector<int> v;
		produce([&](int i) { v.push_back(i); });
		return v;
	}
};

class producer_scapix : public scapix::bridge::js::wrapper<producer>
{
public:

	using scapix::bridge::js::wrapper<producer>::wrapper;

	void produce(std::function<void(int)> p1) const override { return call<void, "produce">(std::forward<std::function<void(int)>>(p1)); }
};

// Non-pure virtual functions: JavaScript may implement them, otherwise C++ implementation is called.

class widget : public scapix::bridge::js::object<widget>
{
public:

	virtual ~widget() = default;
	virtual std::string label() const { return "widget"; }
	virtual int size(int scale) const { return 10 * scale; }
	virtual const std::string& title() const { return title_; }

	std::string render() const { return label() + ":" + std::to_string(size(2)); }

private:

	std::string title_ = "untitled";
};

class widget_scapix : public scapix::bridge::js::wrapper<widget>
{
public:

	using scapix::bridge::js::wrapper<widget>::wrapper;

	std::string label() const override { return implemented<"label">() ? call<std::string, "label">() : widget::label(); }
	int size(int p1) const override { return implemented<"size">() ? call<int, "size">(std::forward<int>(p1)) : widget::size(std::forward<int>(p1)); }
	const std::string & title() const override { return implemented<"title">() ? call<const std::string &, "title">(scapix_title_result) : widget::title(); }

private:

	mutable scapix::bridge::js::reference_result<const std::string &> scapix_title_result;
};

// Virtual functions returning bridged objects by reference: abstract class, class implemented in JavaScript.

class frame : public scapix::bridge::js::object<frame>
{
public:

	virtual ~frame() = default;
	virtual const shape& outline() const = 0;
	virtual widget& content() { return content_; }

	std::string describe() { return outline().name() + "/" + content().label(); }

private:

	widget content_;
};

class frame_scapix : public scapix::bridge::js::wrapper<frame>
{
public:

	using scapix::bridge::js::wrapper<frame>::wrapper;

	const shape & outline() const override { return call<const shape &, "outline">(scapix_outline_result); }
	widget & content() override { return implemented<"content">() ? call<widget &, "content">(scapix_content_result) : frame::content(); }

private:

	mutable scapix::bridge::js::reference_result<const shape &> scapix_outline_result;
	mutable scapix::bridge::js::reference_result<widget &> scapix_content_result;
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
	std::function<int(int)> adder() const { return [n = n_](int x) { return x + n; }; }
	void fail(const std::string& message) const { throw std::invalid_argument(message); }
	bool contains(const std::string& name) const { return std::find(names_.begin(), names_.end(), name) != names_.end(); }
	int index(const std::string& name) const
	{
		auto i = std::find(names_.begin(), names_.end(), name);

		if (i == names_.end())
			throw std::out_of_range(name);

		return int(i - names_.begin());
	}
	std::string at(int i) const { return names_.at(i); }

	state status(bool strict) const
	{
		if (strict && names_.empty())
			throw std::logic_error("empty");

		return names_.empty() ? state::empty : state::filled;
	}

	double ratio(double a, double b) const
	{
		if (b == 0)
			throw std::domain_error("division by zero");

		return a / b;
	}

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

class account
{
public:

	explicit account(int balance) : balance_(balance)
	{
		if (balance < 0)
			throw std::out_of_range("negative balance");
	}

	int balance() const { return balance_; }

private:

	int balance_;
};

// Bound without scapix::bridge::js::function: C++ exception propagates to JavaScript as WebAssembly.Exception.

void throw_out_of_range()
{
	throw std::out_of_range("raw");
}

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

	emscripten::class_<producer>("Producer")
		.smart_ptr<std::shared_ptr<producer>>("shared_ptr<producer>")
		.allow_subclass<producer_scapix, std::shared_ptr<producer_scapix>>("producer_scapix", "shared_ptr<producer_scapix>")
		.function("produce", scapix::bridge::js::function<void (producer::*)(std::function<void(int)>) const, &producer::produce>, emscripten::pure_virtual())
		.function("collect", scapix::bridge::js::function<std::vector<int> (producer::*)() const, &producer::collect>)
	;

	emscripten::class_<widget>("Widget")
		.smart_ptr<std::shared_ptr<widget>>("shared_ptr<widget>")
		.allow_subclass<widget_scapix, std::shared_ptr<widget_scapix>>("widget_scapix", "shared_ptr<widget_scapix>")
		.function("label", scapix::bridge::js::function<std::string (widget::*)() const, &widget::label>)
		.function("size", scapix::bridge::js::function<int (widget::*)(int) const, &widget::size>)
		.function("title", scapix::bridge::js::function<const std::string & (widget::*)() const, &widget::title>)
		.function("render", scapix::bridge::js::function<std::string (widget::*)() const, &widget::render>)
	;

	emscripten::class_<frame>("Frame")
		.smart_ptr<std::shared_ptr<frame>>("shared_ptr<frame>")
		.allow_subclass<frame_scapix, std::shared_ptr<frame_scapix>>("frame_scapix", "shared_ptr<frame_scapix>")
		.function("describe", scapix::bridge::js::function<std::string (frame::*)(), &frame::describe>)
	;

	emscripten::enum_<state>("State")
		.value("empty", state::empty)
		.value("filled", state::filled)
	;

	emscripten::class_<registry>("Registry")
		.smart_ptr<std::shared_ptr<registry>>("shared_ptr<registry>")
		.constructor(scapix::bridge::js::constructor<registry>)
		.constructor(scapix::bridge::js::constructor<registry, std::vector<std::string>, int>)
		.function("names", scapix::bridge::js::function<const std::vector<std::string>& (registry::*)() const, &registry::names>)
		.function("add", scapix::bridge::js::function<void (registry::*)(const std::string&), &registry::add>)
		.function("move", scapix::bridge::js::function<point (registry::*)(point, int) const, &registry::move>)
		.function("visit", scapix::bridge::js::function<std::string (registry::*)(std::function<std::string(int)>) const, &registry::visit>)
		.function("adder", scapix::bridge::js::function<std::function<int(int)> (registry::*)() const, &registry::adder>)
		.function("fail", scapix::bridge::js::function<void (registry::*)(const std::string&) const, &registry::fail>)
		.function("contains", scapix::bridge::js::function<bool (registry::*)(const std::string&) const, &registry::contains>)
		.function("index", scapix::bridge::js::function<int (registry::*)(const std::string&) const, &registry::index>)
		.function("at", scapix::bridge::js::function<std::string (registry::*)(int) const, &registry::at>)
		.function("status", scapix::bridge::js::function<state (registry::*)(bool) const, &registry::status>)
		.function("ratio", scapix::bridge::js::function<double (registry::*)(double, double) const, &registry::ratio>)
		.function("last", scapix::bridge::js::function<std::shared_ptr<shape> (registry::*)() const, &registry::last>)
		.function("last", scapix::bridge::js::function<void (registry::*)(std::shared_ptr<shape>), &registry::last>)
		.class_function("count", scapix::bridge::js::function<std::map<std::string, int> (std::vector<std::string>), &registry::count>)
	;

	emscripten::class_<account>("Account")
		.smart_ptr<std::shared_ptr<account>>("shared_ptr<account>")
		.constructor(scapix::bridge::js::constructor<account, int>)
		.function("balance", scapix::bridge::js::function<int (account::*)() const, &account::balance>)
	;

	emscripten::function("throwOutOfRange", &throw_out_of_range);
	emscripten::function("stackPointer", &emscripten_stack_get_current);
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

	auto adder = r.call<val>("adder");
	CHECK(adder.typeOf().as<std::string>() == "function");
	CHECK(adder(val(4)).strictlyEquals(val(7)));

	r.call<void>("delete");
}

TEST_CASE("functions accept any iterable", "[js][bind]")
{
	auto r = val::module_property("Registry").new_(js("new Set(['x'])"), val(0));
	CHECK(r.call<val>("names")[0].as<std::string>() == "x");
	r.call<void>("delete");

	auto m = val::module_property("Registry").call<val>("count", js("(function* () { yield 'a'; yield 'a'; })()"));
	CHECK(m.call<val>("get", val("a")).strictlyEquals(val(2)));
}

TEST_CASE("static function", "[js][bind]")
{
	auto m = val::module_property("Registry").call<val>("count", js("['a', 'b', 'a']"));
	CHECK(m.instanceof(val::global("Map")));
	CHECK(m.call<val>("get", val("a")).strictlyEquals(val(2)));
	CHECK(m.call<val>("get", val("b")).strictlyEquals(val(1)));
}

TEST_CASE("C++ exception is thrown to JavaScript as Error", "[js][bind][exception]")
{
	auto r = val::module_property("Registry").new_();

	auto e = js_thrown(js("(r) => r.fail('bad input')"), r);
	CHECK(e.instanceof(val::global("Error")));
	CHECK(e["message"].as<std::string>() == "bad input");

	SECTION("from constructor")
	{
		auto account = val::module_property("Account");
		CHECK(js_thrown(js("(A) => new A(-1)"), account)["message"].as<std::string>() == "negative balance");

		auto a = account.new_(val(5));
		CHECK(a.call<int>("balance") == 5);
		a.call<void>("delete");
	}

	r.call<void>("delete");
}

TEST_CASE("bool, number, string and enum results", "[js][bind]")
{
	auto r = val::module_property("Registry").new_(js("['a', 'b']"), val(0));

	CHECK(r.call<val>("contains", val("b")).strictlyEquals(val(true)));
	CHECK(r.call<val>("contains", val("c")).strictlyEquals(val(false)));
	CHECK(r.call<val>("index", val("b")).strictlyEquals(val(1)));
	CHECK(r.call<val>("ratio", val(1), val(4)).strictlyEquals(val(0.25)));
	CHECK(val::global("Number").call<bool>("isNaN", r.call<val>("ratio", js("NaN"), val(1))));

	auto index = js_thrown(js("(r) => r.index('c')"), r);
	CHECK(index.instanceof(val::global("Error")));
	CHECK(index["message"].as<std::string>() == "c");
	CHECK(js_thrown(js("(r) => r.ratio(1, 0)"), r)["message"].as<std::string>() == "division by zero");

	CHECK(r.call<val>("at", val(1)).strictlyEquals(val("b")));
	CHECK(js_thrown(js("(r) => r.at(2)"), r).instanceof(val::global("Error")));

	auto State = val::module_property("State");
	CHECK(r.call<val>("status", val(true)).strictlyEquals(State["filled"]));

	auto empty = val::module_property("Registry").new_();
	CHECK(empty.call<val>("status", val(false)).strictlyEquals(State["empty"]));
	CHECK(js_thrown(js("(r) => r.status(true)"), empty)["message"].as<std::string>() == "empty");
	empty.call<void>("delete");

	r.call<void>("delete");
}

TEST_CASE("exception thrown to JavaScript does not leak Wasm stack", "[js][bind][exception]")
{
	// Exception unwinding Wasm frames to JavaScript would not restore Wasm stack pointer.

	auto leaked = js(R"((R, A, sp, f) => {
		const r = new R(['a'], 1);
		const empty = new R();
		const before = sp();
		for (let i = 0; i < 1000; i++) {
			try { r.fail('x'); } catch (e) {}
			try { r.index('x'); } catch (e) {}
			try { r.ratio(1, 0); } catch (e) {}
			try { r.at(5); } catch (e) {}
			try { empty.status(true); } catch (e) {}
			try { r.move(null, 1); } catch (e) {}
			try { R.count(5); } catch (e) {}
			try { new A(-1); } catch (e) {}
			try { f(); } catch (e) {}
		}
		const after = sp();
		r.delete();
		empty.delete();
		return before - after;
	})")(
		val::module_property("Registry"),
		val::module_property("Account"),
		val::module_property("stackPointer"),
		scapix::bridge::js::convert_js(std::function<void()>([] { throw std::runtime_error("std::function"); })));

	CHECK(leaked.as<int>() == 0);
}

TEST_CASE("argument conversion error is thrown to JavaScript as TypeError", "[js][bind][exception]")
{
	auto r = val::module_property("Registry").new_();

	CHECK(js_thrown(js("(r) => r.move(null, 1)"), r).instanceof(val::global("TypeError")));
	CHECK(js_thrown(js("(r) => r.visit(5)"), r).instanceof(val::global("TypeError")));
	CHECK(js_thrown(js("(R) => R.count(5)"), val::module_property("Registry")).instanceof(val::global("TypeError")));

	r.call<void>("delete");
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

TEST_CASE("JavaScript implements C++ virtual function taking callback", "[js][bind]")
{
	auto p = val::module_property("Producer").call<val>("implement", js("({ produce(sink) { sink(1); sink(2); } })"));
	CHECK(convert_cpp<std::vector<int>>(p.call<val>("collect")) == std::vector<int>{1, 2});
	p.call<void>("delete");
}

TEST_CASE("JavaScript exception in JavaScript implementation of C++ virtual function", "[js][bind][exception]")
{
	auto thrown = js("new RangeError('no name')");
	auto s = val::module_property("Shape").call<val>("implement", js("(e) => ({ name() { throw e; }, scale(v, k) { return 'not array'; } })")(thrown));
	auto cpp = convert_cpp<std::shared_ptr<shape>>(s);

	SECTION("C++ catches scapix::bridge::js::error")
	{
		try
		{
			cpp->name();
			FAIL("no exception");
		}
		catch (const error& e)
		{
			CHECK(e.value().strictlyEquals(thrown));
			CHECK(std::string(e.what()) == "RangeError: no name");
		}

		CHECK_THROWS_AS(cpp->scale({1}, 1), error);
	}

	SECTION("JavaScript catches original value thrown through C++")
	{
		CHECK(js_thrown(js("(s) => s.describe()"), s).strictlyEquals(thrown));
	}

	s.call<void>("delete");
}

TEST_CASE("C++ exception thrown through JavaScript keeps its C++ type", "[js][bind][exception]")
{
	auto f = convert_cpp<std::function<void()>>(js("(f) => () => f()")(val::module_property("throwOutOfRange")));
	CHECK_THROWS_AS(f(), std::out_of_range);
}

TEST_CASE("JavaScript implements C++ non-pure virtual functions", "[js][bind]")
{
	auto Widget = val::module_property("Widget");
	auto render = [](val w) { return convert_cpp<std::shared_ptr<widget>>(w)->render(); };

	SECTION("implement(): all, some or none")
	{
		auto all = Widget.call<val>("implement", js("({ label() { return 'js'; }, size(k) { return k; } })"));
		CHECK(render(all) == "js:2");
		CHECK(all.call<std::string>("render") == "js:2");
		CHECK(all.call<std::string>("label") == "js");
		all.call<void>("delete");

		auto some = Widget.call<val>("implement", js("({ label() { return 'js'; } })"));
		CHECK(render(some) == "js:20");
		CHECK(some.call<int>("size", val(3)) == 30);
		some.call<void>("delete");

		auto none = Widget.call<val>("implement", js("({})"));
		CHECK(render(none) == "widget:20");
		CHECK(none.call<std::string>("label") == "widget");
		none.call<void>("delete");
	}

	SECTION("extend(): inherited C++ function is not JavaScript implementation")
	{
		auto results = js(R"((Widget) => {
			const Plain = Widget.extend("Plain", {});
			const Labeled = Widget.extend("Labeled", { label() { return 'ext'; } });
			const plain = new Plain();
			const labeled = new Labeled();
			const r = [plain.render(), plain.label(), plain.size(1), labeled.render(), labeled.label(), labeled.size(1)];
			plain.delete();
			labeled.delete();
			return r.join(' ');
		})")(Widget);

		CHECK(results.as<std::string>() == "widget:20 widget 10 ext:20 ext 10");
	}

	SECTION("JavaScript exception")
	{
		auto thrown = js("new RangeError('no label')");
		auto w = Widget.call<val>("implement", js("(e) => ({ label() { throw e; } })")(thrown));
		CHECK(js_thrown(js("(w) => w.render()"), w).strictlyEquals(thrown));
		w.call<void>("delete");
	}
}

TEST_CASE("JavaScript implements C++ virtual function returning reference", "[js][bind]")
{
	auto Widget = val::module_property("Widget");

	// result is stored in wrapper: reference is valid until the function is called again

	auto w = Widget.call<val>("implement", js("({ n: 0, title() { return 'title ' + ++this.n; } })"));
	auto cpp = convert_cpp<std::shared_ptr<widget>>(w);

	const std::string& t1 = cpp->title();
	CHECK(t1 == "title 1");

	const std::string& t2 = cpp->title();
	CHECK(&t1 == &t2);
	CHECK(t1 == "title 2");

	CHECK(w.call<std::string>("title") == "title 3");
	w.call<void>("delete");

	auto none = Widget.call<val>("implement", js("({})"));
	CHECK(convert_cpp<std::shared_ptr<widget>>(none)->title() == "untitled");
	none.call<void>("delete");
}

TEST_CASE("JavaScript implements C++ virtual function returning bridged object by reference", "[js][bind]")
{
	auto Frame = val::module_property("Frame");

	// abstract class and class implemented in JavaScript: C++ object is shared, not copied (sliced)

	auto s = val::module_property("Shape").call<val>("implement", js("({ name() { return 'js shape'; }, scale(v) { return v; } })"));
	auto w = val::module_property("Widget").call<val>("implement", js("({ label() { return 'js widget'; } })"));
	auto f = Frame.call<val>("implement", js("(s, w) => ({ outline() { return s; }, content() { return w; } })")(s, w));
	auto cpp = convert_cpp<std::shared_ptr<frame>>(f);

	CHECK(&cpp->outline() == convert_cpp<std::shared_ptr<shape>>(s).get());
	CHECK(&cpp->content() == convert_cpp<std::shared_ptr<widget>>(w).get());
	CHECK(cpp->describe() == "js shape/js widget");
	CHECK(f.call<std::string>("describe") == "js shape/js widget");

	// content() not implemented in JavaScript: C++ implementation

	auto g = Frame.call<val>("implement", js("(s) => ({ outline() { return s; } })")(s));
	CHECK(convert_cpp<std::shared_ptr<frame>>(g)->describe() == "js shape/widget");

	// null: TypeError

	auto n = Frame.call<val>("implement", js("({ outline() { return null; } })"));
	CHECK(js_thrown(n["describe"].call<val>("bind", n))["name"].as<std::string>() == "TypeError");

	for (auto& o : {s, w, f, g, n})
		o.call<void>("delete");
}
