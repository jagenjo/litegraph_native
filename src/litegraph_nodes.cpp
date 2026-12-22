//The base nodes of the graphs: constants, time, watch, console, math, events and the inputs/outputs of the graph.
//Types of other systems (materials, FX, behaviours) go in their own files with LiteGraph::registerNodeType.
#include "litegraph.h"
#include <cmath>
#include <iostream>
#include <algorithm>
#include "libs/cJSON.h"

using namespace LiteGraph;

namespace {

	// BASIC *******************************************

	class ConstNumberNode : public LGraphNode {
	public:
		ConstNumberNode() { addOutput("value", eDataType::NUMBER); addProperty("value", 1.0); }
		void onExecute() override { setOutputData(0, properties[0].value.number); }
		std::string getInfo() override { return LiteGraph::toString(&properties[0].value); }
	};

	class ConstBooleanNode : public LGraphNode {
	public:
		ConstBooleanNode() { addOutput("bool", eDataType::BOOL); addProperty("value", true); }
		void onExecute() override { setOutputData(0, properties[0].value.boolean); }
		std::string getInfo() override { return properties[0].value.boolean ? "true" : "false"; }
	};

	class ConstStringNode : public LGraphNode {
	public:
		ConstStringNode() { addOutput("string", eDataType::STRING); addProperty("value", ""); }
		void onExecute() override { setOutputData(0, properties[0].value); }
		std::string getInfo() override { return LiteGraph::toString(&properties[0].value); }
	};

	class ConstVec3Node : public LGraphNode {
	public:
		ConstVec3Node() { addOutput("vec3", eDataType::VEC3); addProperty("value", vec3(0, 0, 0)); }
		void onExecute() override { setOutputData(0, properties[0].value.vector3); }
		std::string getInfo() override { return LiteGraph::toString(&properties[0].value); }
	};

	class TimeNode : public LGraphNode {
	public:
		TimeNode() { addOutput("in ms", eDataType::NUMBER); addOutput("in sec", eDataType::NUMBER); addOutput("delta", eDataType::NUMBER); }
		void onExecute() override
		{
			setOutputData(0, graph->time * 1000.0);
			setOutputData(1, graph->time);
			setOutputData(2, (double)graph->last_dt);
		}
	};

	//shows the value it gets
	class WatchNode : public LGraphNode {
	public:
		std::string text;
		WatchNode() { addInput("value"); }
		void onExecute() override { LData* d = getInputData(0); text = d ? LiteGraph::toString(d) : "-"; }
		std::string getInfo() override { return text.size() ? text : "-"; }
	};

	//prints the value or the event when an action arrives
	class ConsoleNode : public LGraphNode {
	public:
		int count = 0;
		ConsoleNode()
		{
			mode = MODE_ON_EVENT;
			addInput("log", eDataType::EVENT);
			addInput("msg");
			addProperty("msg", "");
		}
		void onAction(int slot, const LEvent& event) override
		{
			std::string msg = LiteGraph::toString(&properties[0].value);
			LData* data = getInputData(1);
			std::cout << "[GRAPH] " << msg << (msg.size() ? " " : "") << (data ? LiteGraph::toString(data) : std::string(event.type)) << std::endl;
			count++;
		}
		std::string getInfo() override { return "printed " + std::to_string(count); }
	};

	//a JSON value (its property "value" is the JSON text), to read with object_property. The data is a cJSON*
	//owned by the node: valid while the node lives
	class ConstDataNode : public LGraphNode {
	public:
		cJSON* json = nullptr;
		ConstDataNode()
		{
			addOutput("out", eDataType::JSON_OBJECT);
			addProperty("value", "{}");
			parse();
		}
		~ConstDataNode() { if (json) cJSON_Delete(json); }
		void parse()
		{
			if (json)
				cJSON_Delete(json);
			json = cJSON_Parse(LiteGraph::toString(&properties[0].value).c_str());
		}
		void onPropertyChanged(const std::string& name) override { if (name == "value") parse(); }
		void onExecute() override { outputs[0]->data.assignJSON(json); }
		std::string getInfo() override { return json ? "" : "invalid JSON"; }
	};

	//a member of a JSON object (from basic/data, or any node that outputs a cJSON*): a number, bool or string,
	//or the cJSON* of an object or an array
	class ObjectPropertyNode : public LGraphNode {
	public:
		ObjectPropertyNode()
		{
			addInput("in", eDataType::JSON_OBJECT);
			addOutput("out");
			addProperty("name", "");
		}
		void onExecute() override
		{
			LData* d = getInputData(0);
			cJSON* obj = d ? d->getJSON() : nullptr;
			cJSON* item = obj ? cJSON_GetObjectItem(obj, LiteGraph::toString(&properties[0].value).c_str()) : nullptr;
			if (!item)
				return;
			if (cJSON_IsBool(item))
				setOutputData(0, cJSON_IsTrue(item) != 0);
			else if (cJSON_IsNumber(item))
				setOutputData(0, item->valuedouble);
			else if (cJSON_IsString(item))
				setOutputData(0, std::string(item->valuestring));
			else
				outputs[0]->data.assignJSON(item);
		}
		std::string getInfo() override { return LiteGraph::toString(&properties[0].value); }
	};

	// MATH *******************************************

	class OperationNode : public LGraphNode {
	public:
		OperationNode()
		{
			addInput("A", eDataType::NUMBER);
			addInput("B", eDataType::NUMBER);
			addOutput("=", eDataType::NUMBER);
			addProperty("A", 1.0);
			addProperty("B", 1.0);
			addProperty("OP", "+", { "+", "-", "*", "/", "%", "^", "max", "min" });
		}
		void onExecute() override
		{
			double a = getInputNumber(0, properties[0].value.number);
			double b = getInputNumber(1, properties[1].value.number);
			std::string op = LiteGraph::toString(&properties[2].value);
			double r = 0;
			if (op == "+") r = a + b;
			else if (op == "-") r = a - b;
			else if (op == "*") r = a * b;
			else if (op == "/") r = b != 0 ? a / b : 0;
			else if (op == "%") r = b != 0 ? fmod(a, b) : 0;
			else if (op == "^") r = pow(a, b);
			else if (op == "max") r = (std::max)(a, b);
			else if (op == "min") r = (std::min)(a, b);
			setOutputData(0, r);
		}
		std::string getInfo() override { return "A " + LiteGraph::toString(&properties[2].value) + " B"; }
	};

	class ConditionNode : public LGraphNode {
	public:
		ConditionNode()
		{
			addInput("A", eDataType::NUMBER);
			addInput("B", eDataType::NUMBER);
			addOutput("true", eDataType::BOOL);
			addOutput("false", eDataType::BOOL);
			addProperty("A", 1.0);
			addProperty("B", 1.0);
			addProperty("OP", "==", { "==", "!=", ">", "<", ">=", "<=", "||", "&&" });
		}
		void onExecute() override
		{
			double a = getInputNumber(0, properties[0].value.number);
			double b = getInputNumber(1, properties[1].value.number);
			std::string op = LiteGraph::toString(&properties[2].value);
			bool r = false;
			if (op == "==") r = a == b;
			else if (op == "!=") r = a != b;
			else if (op == ">") r = a > b;
			else if (op == "<") r = a < b;
			else if (op == ">=") r = a >= b;
			else if (op == "<=") r = a <= b;
			else if (op == "||") r = a != 0 || b != 0;
			else if (op == "&&") r = a != 0 && b != 0;
			setOutputData(0, r);
			setOutputData(1, !r);
		}
		std::string getInfo() override { return "A " + LiteGraph::toString(&properties[2].value) + " B"; }
	};

	class TrigonometryNode : public LGraphNode {
	public:
		TrigonometryNode()
		{
			addInput("v", eDataType::NUMBER);
			addOutput("out", eDataType::NUMBER);
			addProperty("func", "sin", { "sin", "cos", "tan", "asin", "acos", "atan" });
			addProperty("frequency", 1.0);
			addProperty("amplitude", 1.0);
			addProperty("offset", 0.0);
		}
		void onExecute() override
		{
			double v = getInputNumber(0, 0) * properties[1].value.number;
			std::string f = LiteGraph::toString(&properties[0].value);
			double r = 0;
			if (f == "sin") r = sin(v);
			else if (f == "cos") r = cos(v);
			else if (f == "tan") r = tan(v);
			else if (f == "asin") r = asin(v);
			else if (f == "acos") r = acos(v);
			else if (f == "atan") r = atan(v);
			setOutputData(0, r * properties[2].value.number + properties[3].value.number);
		}
		std::string getInfo() override { return LiteGraph::toString(&properties[0].value); }
	};

	//A if v is true, else B (any type)
	class GateNode : public LGraphNode {
	public:
		GateNode() { addInput("v", eDataType::BOOL); addInput("A"); addInput("B"); addOutput("out"); }
		void onExecute() override
		{
			LData* d = getInputData(getInputBool(0) ? 1 : 2);
			if (d)
				setOutputData(0, *d);
			else
			{
				outputs[0]->data.clear();
				outputs[0]->data.type = eDataType::NONE;
			}
		}
	};

	class ComposeVec3Node : public LGraphNode {
	public:
		ComposeVec3Node()
		{
			addInput("x", eDataType::NUMBER);
			addInput("y", eDataType::NUMBER);
			addInput("z", eDataType::NUMBER);
			addOutput("vec3", eDataType::VEC3);
		}
		void onExecute() override { setOutputData(0, vec3((float)getInputNumber(0), (float)getInputNumber(1), (float)getInputNumber(2))); }
	};

	class SplitVec3Node : public LGraphNode {
	public:
		SplitVec3Node()
		{
			addInput("vec3", eDataType::VEC3);
			addOutput("x", eDataType::NUMBER);
			addOutput("y", eDataType::NUMBER);
			addOutput("z", eDataType::NUMBER);
		}
		void onExecute() override
		{
			vec3 v = getInputVec3(0);
			setOutputData(0, (double)v.x);
			setOutputData(1, (double)v.y);
			setOutputData(2, (double)v.z);
		}
	};

	// EVENTS *******************************************

	class TimerNode : public LGraphNode {
	public:
		double last = 0;
		int ticks = 0;
		TimerNode()
		{
			addInput("interval", eDataType::NUMBER); //in ms, the property if not linked
			addOutput("on_tick", eDataType::EVENT);
			addProperty("interval", 1000.0, 10.0f)->min = 1; //in ms
			properties[0].max = 1e9f;
			addProperty("event", "tick");
		}
		void onExecute() override
		{
			double interval = (std::max)(1.0, getInputNumber(0, properties[0].value.number)) * 0.001;
			if (graph->time < last) //the time went back (reset)
				last = graph->time;
			if (graph->time - last >= interval)
			{
				last = graph->time;
				ticks++;
				LEvent e(properties[1].value.getString().c_str());
				e.num = (float)ticks;
				trigger(0, e);
			}
		}
		std::string getInfo() override { return "ticks " + std::to_string(ticks); }
	};

	//triggers when a value becomes true or false
	class OnChangeNode : public LGraphNode {
	public:
		int state = -1;
		OnChangeNode()
		{
			addInput("v", eDataType::BOOL);
			addOutput("on_true", eDataType::EVENT);
			addOutput("on_false", eDataType::EVENT);
		}
		void onExecute() override
		{
			LData* d = getInputData(0);
			if (!d)
				return;
			int v = toBool(d) ? 1 : 0;
			if (v != state && state != -1)
				trigger(v ? 0 : 1, LEvent(v ? "true" : "false"));
			state = v;
		}
	};

	class CounterNode : public LGraphNode {
	public:
		double count = 0;
		CounterNode()
		{
			mode = MODE_ON_EVENT;
			addInput("inc", eDataType::EVENT);
			addInput("reset", eDataType::EVENT);
			addOutput("count", eDataType::NUMBER);
			addOutput("on_change", eDataType::EVENT);
			addProperty("step", 1.0);
			setOutputData(0, 0.0);
		}
		void onAction(int slot, const LEvent& event) override
		{
			count = slot == 1 ? 0 : count + properties[0].value.number;
			setOutputData(0, count);
			LEvent e("change");
			e.num = (float)count;
			trigger(1, e);
		}
		std::string getInfo() override { return LiteGraph::toString(&outputs[0]->data); }
	};

	// GRAPH *******************************************

	//the types a graph/input or graph/output can have ("*" any)
	const std::vector<std::string> io_types = { "*", "number", "boolean", "string", "vec3", "vec4", "event" };

	//the type of the slot of a graph/input or graph/output changed: the links that do not fit go
	void setIOSlotType(LGraphNode* node, LSlot* slot, const LData& type_value)
	{
		std::string name = LiteGraph::toString(&type_value);
		eDataType type = nameToType(name.c_str());
		if (type == slot->type && (type != eDataType::CUSTOM || name == slot->type_name))
			return;
		slot->type = type;
		slot->type_name = type == eDataType::CUSTOM ? name : "";
		if (!node->graph)
			return;
		if (slot->is_input)
		{
			LLink* l = slot->link;
			if (l && !isTypeCompatible(l->origin->outputs[l->origin_slot]->type, l->origin->outputs[l->origin_slot]->type_name, slot->type, slot->type_name))
				node->disconnectInput(slot->index);
		}
		else
		{
			std::vector<LLink*> links = slot->links;
			for (auto l : links)
			{
				LSlot* target = l->target->inputs[l->target_slot];
				if (!isTypeCompatible(slot->type, slot->type_name, target->type, target->type_name))
					node->graph->removeLink(l);
			}
		}
		node->graph->setDirty();
	}

	//a value the host gives with LGraph::setInput(name, value), or an input of the subgraph node that holds the graph.
	//Of type event, LGraph::triggerInput(name) triggers it
	class GraphInputNode : public LGraphNode {
	public:
		GraphInputNode()
		{
			addOutput("value");
			addProperty("name", "input");
			addProperty("type", "*", io_types);
			addProperty("default", 0.0);
		}
		void onExecute() override
		{
			if (outputs[0]->isEvent())
				return;
			auto it = graph->inputs.find(LiteGraph::toString(&properties[0].value));
			if (it != graph->inputs.end())
				setOutputData(0, it->second);
			else
				setOutputData(0, properties[2].value);
		}
		void onPropertyChanged(const std::string& name) override
		{
			if (name == "type")
				setIOSlotType(this, outputs[0], properties[1].value);
			else if (name == "value") //LiteGraph calls the default "value"
				properties[2].value = getProperty("value")->value;
			else if (name == "name" && graph)
				graph->setDirty();
		}
		std::string getInfo() override { return LiteGraph::toString(&properties[0].value); }
	};

	//a value the host reads with LGraph::getOutput(name), or an output of the subgraph node that holds the graph.
	//Of type event, the events go to that output of the subgraph node (and to LGraph::on_output_event)
	class GraphOutputNode : public LGraphNode {
	public:
		std::string last_name = "output";
		GraphOutputNode()
		{
			addInput("value");
			addProperty("name", "output");
			addProperty("type", "*", io_types);
		}
		void onExecute() override
		{
			if (inputs[0]->isEvent())
				return;
			LData* d = getInputData(0);
			std::string name = LiteGraph::toString(&properties[0].value);
			if (d)
				graph->outputs[name] = *d;
		}
		void onAction(int slot, const LEvent& event) override
		{
			std::string name = LiteGraph::toString(&properties[0].value);
			if (graph->on_output_event)
				graph->on_output_event(name, event);
			LGraphNode* parent = graph->parent_node;
			if (parent)
				parent->trigger(parent->findOutputSlot(name), event);
		}
		void onPropertyChanged(const std::string& name) override
		{
			if (name == "type")
				setIOSlotType(this, inputs[0], properties[1].value);
			else if (name == "name")
			{
				if (graph && last_name.size())
					graph->outputs.erase(last_name);
				last_name = LiteGraph::toString(&properties[0].value);
				if (graph)
					graph->setDirty();
			}
		}
		void onRemoved() override { if (graph) graph->outputs.erase(LiteGraph::toString(&properties[0].value)); }
		std::string getInfo() override { return LiteGraph::toString(&properties[0].value); }
	};

}; //namespace

// SUBGRAPH *******************************************

SubgraphNode::SubgraphNode()
{
	subgraph = new LGraph();
	subgraph->parent_node = this;
	LGraphNode* in = subgraph->add("graph/input", vec2(40, 60));
	LGraphNode* out = subgraph->add("graph/output", vec2(300, 60));
	in->setProperty("name", "in");
	out->setProperty("name", "out");
	subgraph->connect(in, 0, out, 0);
	syncSlots();
}

SubgraphNode::~SubgraphNode()
{
	delete subgraph;
}

void SubgraphNode::syncSlots()
{
	struct sIO { std::string name; eDataType type; std::string type_name; float y; };
	std::vector<sIO> wanted[2]; //inputs, outputs
	for (auto n : subgraph->nodes)
	{
		int k = n->type == "graph/input" ? 0 : n->type == "graph/output" ? 1 : -1;
		sProperty* p = n->getProperty("name");
		if (k < 0 || !p)
			continue;
		LSlot* s = k == 0 ? n->outputs[0] : n->inputs[0];
		std::string name = LiteGraph::toString(&p->value);
		bool repeated = false;
		for (auto& w : wanted[k])
			if (w.name == name)
				repeated = true;
		if (!repeated && name.size())
			wanted[k].push_back({ name, s->type, s->type_name, n->pos.y });
	}

	for (int k = 0; k < 2; ++k)
	{
		std::vector<LSlot*>& list = k == 0 ? inputs : outputs;
		//the new ones are added from top to bottom
		std::stable_sort(wanted[k].begin(), wanted[k].end(), [](const sIO& a, const sIO& b) { return a.y < b.y; });
		for (int i = (int)list.size() - 1; i >= 0; --i)
		{
			bool found = false;
			for (auto& w : wanted[k])
				if (w.name == list[i]->name)
					found = true;
			if (found)
				continue;
			if (k == 0)
				removeInput(i);
			else
				removeOutput(i);
		}
		for (auto& w : wanted[k])
		{
			int index = k == 0 ? findInputSlot(w.name) : findOutputSlot(w.name);
			if (index < 0)
			{
				LSlot* s = k == 0 ? addInput(w.name.c_str(), w.type) : addOutput(w.name.c_str(), w.type);
				s->type_name = w.type_name;
				continue;
			}
			LSlot* s = list[index];
			if (s->type == w.type && s->type_name == w.type_name)
				continue;
			s->type = w.type;
			s->type_name = w.type_name;
			if (!graph)
				continue;
			//the links that do not fit the new type go
			if (k == 0)
			{
				LLink* l = s->link;
				if (l && !isTypeCompatible(l->origin->outputs[l->origin_slot]->type, l->origin->outputs[l->origin_slot]->type_name, s->type, s->type_name))
					disconnectInput(index);
			}
			else
			{
				std::vector<LLink*> links = s->links;
				for (auto l : links)
				{
					LSlot* target = l->target->inputs[l->target_slot];
					if (!isTypeCompatible(s->type, s->type_name, target->type, target->type_name))
						graph->removeLink(l);
				}
			}
			graph->setDirty();
		}
	}
}

void SubgraphNode::onExecute()
{
	syncSlots();
	for (int i = 0; i < (int)inputs.size(); ++i)
	{
		if (inputs[i]->isEvent())
			continue;
		LData* d = getInputData(i);
		if (d)
			subgraph->inputs[inputs[i]->name] = *d;
		else
			subgraph->inputs.erase(inputs[i]->name); //the default of the graph/input
	}
	float dt = graph ? graph->last_dt : 0.0f;
	if (graph)
		subgraph->time = graph->time - dt; //runStep adds dt: the time of the parent
	subgraph->runStep(dt);
	for (int i = 0; i < (int)outputs.size(); ++i)
	{
		if (outputs[i]->isEvent())
			continue;
		LData* d = subgraph->getOutput(outputs[i]->name);
		if (d)
			setOutputData(i, *d);
	}
}

void SubgraphNode::onAction(int slot, const LEvent& event)
{
	if (slot >= 0 && slot < (int)inputs.size())
		subgraph->triggerInput(inputs[slot]->name, event);
}

void SubgraphNode::onConfigure(cJSON* json)
{
	//the base configure kept the slots made by the constructor by index: they take the names of the file
	//(the links of the parent are by index), the ones the file does not have go
	cJSON* slots[2] = { cJSON_GetObjectItem(json, "inputs"), cJSON_GetObjectItem(json, "outputs") };
	for (int k = 0; k < 2; ++k)
	{
		std::vector<LSlot*>& list = k == 0 ? inputs : outputs;
		int count = slots[k] && cJSON_IsArray(slots[k]) ? cJSON_GetArraySize(slots[k]) : 0;
		for (int i = 0; i < count && i < (int)list.size(); ++i)
			list[i]->name = readJSONString(cJSON_GetArrayItem(slots[k], i), "name", list[i]->name.c_str());
		for (int i = (int)list.size() - 1; i >= count; --i)
		{
			if (k == 0)
				removeInput(i);
			else
				removeOutput(i);
		}
	}
	cJSON* js = cJSON_GetObjectItem(json, "subgraph");
	if (js && cJSON_IsObject(js))
	{
		subgraph->configure(js);
		subgraph->parent_node = this;
	}
	syncSlots();
}

void SubgraphNode::onSerialize(cJSON* json)
{
	cJSON* js = cJSON_CreateObject();
	subgraph->serialize(js);
	cJSON_AddItemToObject(json, "subgraph", js);
}

std::string SubgraphNode::getInfo()
{
	return std::to_string(subgraph->nodes.size()) + " nodes";
}

void LiteGraph::registerBaseNodes()
{
	registerNodeType<ConstNumberNode>("basic/const", "Const Number");
	registerNodeType<ConstBooleanNode>("basic/boolean", "Const Boolean");
	registerNodeType<ConstStringNode>("basic/string", "Const String");
	registerNodeType<ConstVec3Node>("basic/vec3", "Const Vec3");
	registerNodeType<TimeNode>("basic/time", "Time");
	registerNodeType<WatchNode>("basic/watch", "Watch");
	registerNodeType<ConsoleNode>("basic/console", "Console");
	registerNodeType<ConstDataNode>("basic/data", "Const Data");
	registerNodeType<ObjectPropertyNode>("basic/object_property", "Object Property");

	registerNodeType<OperationNode>("math/operation", "Operation");
	registerNodeType<ConditionNode>("math/condition", "Condition");
	registerNodeType<TrigonometryNode>("math/trigonometry", "Trigonometry");
	registerNodeType<GateNode>("math/gate", "Gate");
	registerNodeType<ComposeVec3Node>("math/compose_vec3", "Compose Vec3");
	registerNodeType<SplitVec3Node>("math/split_vec3", "Split Vec3");

	registerNodeType<TimerNode>("events/timer", "Timer");
	registerNodeType<OnChangeNode>("events/on_change", "On Change");
	registerNodeType<CounterNode>("events/counter", "Counter");

	registerNodeType<GraphInputNode>("graph/input", "Graph Input");
	registerNodeType<GraphOutputNode>("graph/output", "Graph Output");
	registerNodeType<SubgraphNode>("graph/subgraph", "Subgraph");
}
