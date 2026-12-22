//Tests of the graphs (no window): litegraph_cpp --test, or make test
#include "../src/litegraph.h"
#include "../src/libs/cJSON.h"
#include <iostream>
#include <cmath>

using namespace LiteGraph;

static int fails = 0;
static int checks = 0;
#define CHECK(c, msg) do { checks++; if (c) std::cout << "ok   " << msg << std::endl; else { std::cout << "FAIL " << msg << std::endl; fails++; } } while (0)

static double out(LGraph& g, const char* name) { LData* d = g.getOutput(name); return d ? toNumber(d) : -999; }

static LGraphNode* findIO(LGraph* g, const char* type, const char* name)
{
	for (auto n : g->findNodesByType(type))
		if (toString(&n->getProperty("name")->value) == name)
			return n;
	return nullptr;
}

static void testData()
{
	LData a;
	a.assign(true);
	CHECK(a.type == eDataType::BOOL && a.boolean, "LData bool");
	a.assign("hello");
	CHECK(a.type == eDataType::STRING && a.getString() == "hello" && a.getString().size() == 5, "LData string");
	LData b = a;
	a.assign(3.0);
	CHECK(b.getString() == "hello" && a.number == 3.0, "LData copy owns its string");
	LEvent e("tick", "data");
	e.num = 4;
	a.assign(e);
	CHECK(a.type == eDataType::EVENT && std::string(a.getEvent().type) == "tick" && a.getEvent().num == 4, "LData event");
	b = a;
	CHECK(std::string(b.getEvent().data) == "data", "LData copies an event");
	std::vector<LData*> list = { &a, &b };
	LData arr;
	arr.assign(list);
	LData arr2;
	arr2 = arr;
	CHECK(arr2.getArray().size() == 2 && arr2.getArray()[1]->type == eDataType::EVENT, "LData array copy");
}

static void testBasics()
{
	LGraph g;
	LGraphNode* time = g.add("basic/time", vec2(0, 0));
	LGraphNode* trig = g.add("math/trigonometry", vec2(200, 0));
	LGraphNode* out_node = g.add("graph/output", vec2(400, 0));
	out_node->setProperty("name", "wave");
	CHECK(g.connect(time, 1, trig, 0) != nullptr, "time -> trigonometry");
	CHECK(g.connect(trig, 0, out_node, 0) != nullptr, "trigonometry -> output");
	LGraphNode* str = g.add("basic/string", vec2(0, 200));
	LGraphNode* timer = g.add("events/timer", vec2(0, 300));
	CHECK(g.connect(str, 0, trig, 0) == nullptr, "a string can not go into a number");
	CHECK(g.connect(timer, 0, trig, 0) == nullptr, "an event can not go into a number");
	for (int i = 0; i < 10; ++i)
		g.runStep(0.1f);
	CHECK(std::fabs(g.time - 1.0) < 1e-6, "time is the sum of the steps");
	CHECK(std::fabs(out(g, "wave") - sin(g.time)) < 1e-4, "wave = sin(time)");
	CHECK(time->order < trig->order && trig->order < out_node->order, "execution order follows the links");

	//events: a timer every 100 ms into a counter
	LGraphNode* counter = g.add("events/counter", vec2(200, 300));
	g.connect(timer, 0, counter, 0);
	timer->setProperty("interval", 100.0);
	LGraphNode* count = g.add("graph/output", vec2(400, 300));
	count->setProperty("name", "count");
	g.connect(counter, 0, count, 0);
	for (int i = 0; i < 100; ++i)
		g.runStep(0.01f);
	CHECK(out(g, "count") >= 9 && out(g, "count") <= 11, "a timer every 100 ms counts about 10 in 1 s");

	//inputs from the host
	LGraphNode* in = g.add("graph/input", vec2(0, 500));
	in->setProperty("name", "speed");
	LGraphNode* op = g.add("math/operation", vec2(200, 500));
	op->setProperty("OP", "*");
	op->setProperty("B", 3.0);
	g.connect(in, 0, op, 0);
	LGraphNode* res = g.add("graph/output", vec2(400, 500));
	res->setProperty("name", "result");
	g.connect(op, 0, res, 0);
	g.setInput("speed", 2.0);
	g.runStep(0.01f);
	CHECK(out(g, "result") == 6, "setInput speed 2 * 3 = 6");

	//JSON round trip
	std::string s1 = g.toString();
	LGraph g2;
	CHECK(g2.fromString(s1), "load what was saved");
	CHECK(g2.toString() == s1, "JSON round trip identical");
	g2.setInput("speed", 4.0);
	g2.runStep(0.01f);
	CHECK(out(g2, "result") == 12, "the loaded graph runs");

	//copy and paste
	size_t nodes = g.nodes.size(), links = g.links.size();
	std::string clip = g.serializeNodes({ in, op });
	auto pasted = g.pasteNodes(clip, vec2(0, 800));
	CHECK(pasted.size() == 2 && g.nodes.size() == nodes + 2 && g.links.size() == links + 1, "paste: 2 nodes and the link between them");
	g.remove(op);
	CHECK(res->inputs[0]->link == nullptr && in->outputs[0]->links.empty(), "removing a node removes its links");

	//link ids with gaps (a link deleted before saving) are all loaded
	LGraph a;
	LGraphNode* n1 = a.add("basic/const");
	LGraphNode* n2 = a.add("math/operation");
	LGraphNode* n3 = a.add("math/operation");
	LLink* first = a.connect(n1, 0, n2, 0);
	a.connect(n1, 0, n2, 1);
	a.connect(n2, 0, n3, 0);
	a.connect(n1, 0, n3, 1);
	a.removeLink(first);
	LGraph b;
	b.fromString(a.toString());
	CHECK(b.links.size() == 3 && b.toString() == a.toString(), "link ids with gaps load");
}

static void testJSONNodes()
{
	LGraph g;
	LGraphNode* data = g.add("basic/data", vec2(0, 0));
	data->setProperty("value", "{\"a\": 5, \"b\": \"text\", \"c\": true}");
	LGraphNode* pa = g.add("basic/object_property", vec2(200, 0));
	pa->setProperty("name", "a");
	LGraphNode* pb = g.add("basic/object_property", vec2(200, 100));
	pb->setProperty("name", "b");
	CHECK(g.connect(data, 0, pa, 0) && g.connect(data, 0, pb, 0), "data -> object_property");
	LGraphNode* num = g.add("basic/const", vec2(0, 200));
	CHECK(g.connect(num, 0, pa, 0) == nullptr, "a number can not go into a json input");
	g.runStep(0.01f);
	CHECK(toNumber(pa->getOutputData(0)) == 5, "object_property a = 5");
	CHECK(toString(pb->getOutputData(0)) == "text", "object_property b = text");
	LGraph g2;
	g2.fromString(g.toString());
	CHECK(g2.links.size() == 2 && g2.toString() == g.toString(), "json slots round trip");
}

static void testSubgraphs()
{
	LGraph g;
	LGraphNode* c = g.add("basic/const", vec2(0, 0));
	c->setProperty("value", 3.0);
	SubgraphNode* sub = (SubgraphNode*)g.add("graph/subgraph", vec2(200, 0));
	CHECK(sub && dynamic_cast<SubgraphNode*>(sub), "graph/subgraph created");
	CHECK(sub->inputs.size() == 1 && sub->inputs[0]->name == "in" && sub->outputs.size() == 1 && sub->outputs[0]->name == "out", "default slots in/out");
	LGraphNode* o = g.add("graph/output", vec2(400, 0));
	o->setProperty("name", "res");
	g.connect(c, 0, sub, 0);
	g.connect(sub, 0, o, 0);
	g.runStep(0.1f);
	CHECK(out(g, "res") == 3, "pass through 3");

	//inside: in -> op(*2) -> out
	LGraph* s = sub->subgraph;
	CHECK(s->parent_node == sub, "parent_node");
	LGraphNode* in = findIO(s, "graph/input", "in");
	LGraphNode* so = findIO(s, "graph/output", "out");
	LGraphNode* op = s->add("math/operation", vec2(150, 60));
	op->setProperty("OP", "*");
	op->setProperty("B", 2.0);
	s->connect(in, 0, op, 0);
	s->connect(op, 0, so, 0);
	g.runStep(0.1f);
	CHECK(out(g, "res") == 6, "3 * 2 inside = 6");
	CHECK(std::fabs(s->time - g.time) < 1e-9, "the subgraph has the time of the parent");

	//a new input k used as B
	LGraphNode* k = s->add("graph/input", vec2(40, 200));
	k->setProperty("name", "k");
	k->setProperty("type", "number");
	s->connect(k, 0, op, 1);
	sub->syncSlots();
	CHECK(sub->inputs.size() == 2 && sub->inputs[1]->name == "k" && sub->inputs[1]->type == eDataType::NUMBER, "new input k (number)");
	LGraphNode* c5 = g.add("basic/const", vec2(0, 100));
	c5->setProperty("value", 5.0);
	g.connect(c5, 0, sub, 1);
	g.runStep(0.1f);
	CHECK(out(g, "res") == 15, "3 * k(5) = 15");
	sub->disconnectInput(1);
	g.runStep(0.1f);
	CHECK(out(g, "res") == 0, "an unlinked input uses the default of the graph/input");
	g.connect(c5, 0, sub, 1);
	CHECK(g.connect(g.add("basic/string"), 0, sub, 1) == nullptr, "a string is refused by the number input k");

	//events in and out
	LGraphNode* go = s->add("graph/input", vec2(40, 300));
	go->setProperty("name", "go");
	go->setProperty("type", "event");
	LGraphNode* counter = s->add("events/counter", vec2(200, 300));
	s->connect(go, 0, counter, 0);
	LGraphNode* cnt = s->add("graph/output", vec2(400, 300));
	cnt->setProperty("name", "count");
	cnt->setProperty("type", "number");
	s->connect(counter, 0, cnt, 0);
	LGraphNode* changed = s->add("graph/output", vec2(400, 360));
	changed->setProperty("name", "changed");
	changed->setProperty("type", "event");
	s->connect(counter, 1, changed, 0);
	sub->syncSlots();
	CHECK(sub->inputs.size() == 3 && sub->inputs[2]->isEvent() && sub->outputs.size() == 3 && sub->outputs[2]->isEvent(), "event input and output");
	LGraphNode* timer = g.add("events/timer", vec2(0, 400));
	timer->setProperty("interval", 100.0);
	g.connect(timer, 0, sub, 2);
	LGraphNode* outer_counter = g.add("events/counter", vec2(400, 400));
	g.connect(sub, 2, outer_counter, 0);
	LGraphNode* oc = g.add("graph/output", vec2(600, 300));
	oc->setProperty("name", "inner_count");
	g.connect(sub, 1, oc, 0);
	LGraphNode* oc2 = g.add("graph/output", vec2(600, 400));
	oc2->setProperty("name", "outer_count");
	g.connect(outer_counter, 0, oc2, 0);
	for (int i = 0; i < 100; ++i)
		g.runStep(0.01f);
	CHECK(out(g, "inner_count") >= 9 && out(g, "inner_count") <= 11, "events into the subgraph");
	CHECK(out(g, "outer_count") == out(g, "inner_count"), "events out of the subgraph");
	int seen = 0;
	s->on_output_event = [&](const std::string& name, const LEvent& e) { if (name == "changed") seen++; };
	sub->triggerAction(2, LEvent("manual"));
	CHECK(seen == 1, "on_output_event");
	s->on_output_event = nullptr;

	//JSON
	std::string s1 = g.toString();
	LGraph g2;
	CHECK(g2.fromString(s1) && g2.toString() == s1, "subgraph JSON round trip identical");
	SubgraphNode* sub2 = dynamic_cast<SubgraphNode*>(g2.getNodeById(sub->id));
	CHECK(sub2 && sub2->subgraph->links.size() == s->links.size() && sub2->inputs[1]->link, "inner links and outer links loaded");
	g2.runStep(0.1f);
	CHECK(out(g2, "res") == 15, "the loaded subgraph runs");

	//rename and retype
	so->setProperty("name", "result");
	sub->syncSlots();
	CHECK(sub->findOutputSlot("out") < 0 && sub->findOutputSlot("result") == 2 && o->inputs[0]->link == nullptr, "a renamed output takes its links");
	k->setProperty("type", "string");
	sub->syncSlots();
	CHECK(sub->inputs[1]->type == eDataType::STRING && sub->inputs[1]->link == nullptr, "a new type removes the links that do not fit");

	//nested
	k->setProperty("type", "number");
	s->connect(k, 0, op, 1);
	SubgraphNode* inner = (SubgraphNode*)s->add("graph/subgraph", vec2(100, 0));
	s->connect(in, 0, inner, 0);
	s->connect(inner, 0, op, 0);
	sub->syncSlots();
	g.connect(sub, 2, o, 0);
	g.connect(c5, 0, sub, 1);
	g.runStep(0.1f);
	CHECK(out(g, "res") == 15, "a subgraph inside a subgraph");

	//copies are independent
	auto pasted = g.pasteNodes(g.serializeNodes({ sub }), vec2(0, 800));
	SubgraphNode* copy = pasted.size() ? dynamic_cast<SubgraphNode*>(pasted[0]) : nullptr;
	CHECK(copy && copy->subgraph != sub->subgraph && copy->subgraph->nodes.size() == s->nodes.size() && copy->subgraph->parent_node == copy, "a pasted subgraph has its own graph");
	g.remove(copy);
	g.remove(sub);
	g.runStep(0.1f);
	CHECK(true, "runs after removing subgraphs");

	//as litegraph.js writes it
	const char* lg = R"({"last_node_id":3,"nodes":[{"id":1,"type":"graph/subgraph","pos":[0,0],"inputs":[{"name":"x","type":"number","link":null}],"outputs":[{"name":"y","type":"number","links":[1]}],"properties":{},
		"subgraph":{"last_node_id":3,"nodes":[{"id":1,"type":"graph/input","pos":[0,0],"outputs":[{"name":"","type":"number","links":[1]}],"properties":{"name":"x","type":"number","value":7}},
		{"id":2,"type":"graph/output","pos":[200,0],"inputs":[{"name":"","type":"number","link":1}],"properties":{"name":"y","type":"number"}}],"links":[[1,1,0,2,0,"number"]]}},
		{"id":2,"type":"graph/output","pos":[300,0],"inputs":[{"name":"value","type":0,"link":1}],"properties":{"name":"final"}}],"links":[[1,1,0,2,0,"number"]]})";
	LGraph g3;
	CHECK(g3.fromString(lg), "a litegraph.js subgraph loads");
	g3.runStep(0.1f);
	CHECK(out(g3, "final") == 7, "its default value comes out");
}

static void testSamples(const std::string& folder)
{
	struct sSample { const char* file; size_t nodes, links; };
	sSample samples[] = { { "graph.JSON", 6, 7 }, { "events.JSON", 2, 1 }, { "events2.JSON", 4, 3 }, { "subgraph.json", 8, 7 } };
	for (auto& s : samples)
	{
		LGraph g;
		std::string name = s.file;
		bool ok = g.load(folder + "/" + name);
		CHECK(ok && g.nodes.size() == s.nodes && g.links.size() == s.links, "sample " + name + " loads (" + std::to_string(g.nodes.size()) + " nodes, " + std::to_string(g.links.size()) + " links)");
		for (int i = 0; i < 50; ++i)
			g.runStep(0.02f);
		LGraph g2;
		CHECK(g2.fromString(g.toString()) && g2.toString() == g.toString(), "sample " + name + " runs and round trips");
	}
}

int runTests(const std::string& data_folder)
{
	testData();
	testBasics();
	testJSONNodes();
	testSubgraphs();
	testSamples(data_folder);
	std::cout << (fails ? "FAILED " : "ALL OK ") << (checks - fails) << "/" << checks << std::endl;
	return fails;
}
