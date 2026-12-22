#pragma once
/*	Graphs of nodes (like LiteGraph, https://github.com/jagenjo/litegraph.js) to code behaviours, materials, FX...

	This header is the graph only: nodes, slots, links, execution and JSON. It has no ImGui or OpenGL, so it can
	be used anywhere (a game, a tool, a thread). To draw and edit a graph include litegraph_canvas.h (LiteGraph::GraphCanvas).

	- The data between nodes is LData (litegraph_data.h): every output slot owns one, and an input reads the LData
	  of the output it is linked to (a pointer, nothing is copied).
	- Events go through EVENT slots: trigger(output, event) calls onAction of the nodes linked to it at once.
	- runStep(dt) executes the nodes in order (topological, from the links).
	- The JSON is the one of LiteGraph (litegraph.js serialize/configure), so graphs can go both ways.
	- Hosts talk to a graph with its inputs and outputs by name (nodes graph/input and graph/output).
	- A graph/subgraph node (SubgraphNode) holds a graph: its slots are the graph/input and graph/output nodes inside.

	New node types: derive from LGraphNode, add slots and properties in the constructor, override onExecute
	(and onAction for events) and register it: LiteGraph::registerNodeType<MyNode>("category/name", "Title");
*/

#include <string>
#include <vector>
#include <map>
#include <functional>
#include "litegraph_data.h"

struct cJSON;

namespace LiteGraph {


	class LGraph;
	class LGraphNode;

	//the same values as LiteGraph's node modes
	enum eNodeMode {
		MODE_ALWAYS = 0,	//executed every step
		MODE_ON_EVENT = 1,	//only reacts to actions (onAction)
		MODE_NEVER = 2,		//muted: nothing
		MODE_ON_TRIGGER = 3	//executed when an action arrives (onAction + onExecute)
	};

	//a link from an output of a node to an input of another
	class LLink {
	public:
		int id = -1;
		eDataType type = eDataType::ANY;
		LGraphNode* origin = nullptr;
		int origin_slot = 0;
		LGraphNode* target = nullptr;
		int target_slot = 0;
	};

	class LSlot {
	public:
		std::string name;
		std::string label;		//shown instead of the name if not empty
		eDataType type = eDataType::ANY;
		std::string type_name;	//the type as written in the JSON when it is not one of the engine (CUSTOM)
		LGraphNode* node = nullptr;
		int index = 0;
		bool is_input = true;

		LData data;				//outputs: the value sent through the links
		LLink* link = nullptr;	//inputs: the link that feeds it (one at most)
		std::vector<LLink*> links; //outputs: every link that leaves it

		bool isConnected() const { return is_input ? link != nullptr : !links.empty(); }
		bool isEvent() const { return type == eDataType::EVENT; }
		const char* getLabel() const { return label.size() ? label.c_str() : name.c_str(); }
	};

	//a value of a node that is saved and edited (LiteGraph's node.properties)
	struct sProperty {
		std::string name;
		LData value;
		std::vector<std::string> values; //a STRING property with values is an enum (a combo in the canvas)
		float step = 0.01f;
		float min = 0, max = 0; //for numbers, max > min limits them
	};

	class LGraphNode {
	public:
		int id = -1;
		std::string type;	//the registered name, "math/operation"
		std::string title;
		vec2 pos;			//top left of the body (the title is above it), like LiteGraph
		vec2 size;			//body only
		vec3 color = vec3(-1, -1, -1); //title color, x < 0: the default
		int mode = MODE_ALWAYS;
		int order = 0;		//in the execution
		bool collapsed = false;
		LGraph* graph = nullptr;
		void* custom_data = nullptr;
		double action_time = -1; //graph time of the last action, the canvas highlights it

		std::vector<LSlot*> inputs;
		std::vector<LSlot*> outputs;
		std::vector<sProperty> properties;

		LGraphNode();
		virtual ~LGraphNode();

		//override these
		virtual void onExecute() {}
		virtual void onAction(int slot, const LEvent& event) {}
		virtual void onAdded() {}		//to a graph
		virtual void onRemoved() {}		//from a graph, before it is deleted
		virtual void onPropertyChanged(const std::string& name) {}
		virtual void onConnectionsChange(bool is_input, int slot, bool connected) {}
		virtual void onConfigure(cJSON* json) {}	//after the base configure
		virtual void onSerialize(cJSON* json) {}	//after the base serialize
		virtual std::string getInfo() { return ""; } //a line of text the canvas shows in the node (a value...)

		//slots
		LSlot* addInput(const char* name, eDataType type = eDataType::ANY);
		LSlot* addOutput(const char* name, eDataType type = eDataType::ANY);
		void removeInput(int slot);
		void removeOutput(int slot);
		int findInputSlot(const std::string& name) const;
		int findOutputSlot(const std::string& name) const;

		//properties
		sProperty* addProperty(const char* name, double value, float step = 0.01f);
		sProperty* addProperty(const char* name, bool value);
		sProperty* addProperty(const char* name, const char* value, std::vector<std::string> enum_values = {});
		sProperty* addProperty(const char* name, const vec3& value, float step = 0.01f);
		sProperty* addProperty(const char* name, const vec4& value, float step = 0.01f);
		sProperty* getProperty(const std::string& name);
		double getPropertyNumber(int index) { return properties[index].value.number; }
		void setProperty(const std::string& name, const LData& value);
		void setProperty(const std::string& name, double value);
		void setProperty(const std::string& name, const char* value);

		//data
		bool isInputConnected(int slot) const;
		bool isOutputConnected(int slot) const;
		LData* getInputData(int slot);		//null if not connected
		double getInputNumber(int slot, double default_value = 0);
		bool getInputBool(int slot, bool default_value = false);
		std::string getInputString(int slot, const char* default_value = "");
		vec3 getInputVec3(int slot, vec3 default_value = vec3());
		LGraphNode* getInputNode(int slot);
		std::vector<LGraphNode*> getOutputNodes(int slot);
		LData* getOutputData(int slot) { return slot >= 0 && slot < (int)outputs.size() ? &outputs[slot]->data : nullptr; }
		template<typename T> void setOutputData(int slot, const T& value) { if (slot >= 0 && slot < (int)outputs.size()) outputs[slot]->data.assign(value); }
		void setOutputData(int slot, const LData& value) { if (slot >= 0 && slot < (int)outputs.size()) outputs[slot]->data = value; }

		//events: calls onAction of the nodes linked to that output
		void trigger(int slot, const LEvent& event = LEvent("trigger"));
		void triggerAction(int slot, const LEvent& event); //receives an action (input slot), respecting the mode

		//links
		LLink* connect(int output_slot, LGraphNode* target, int input_slot);
		void disconnectInput(int input_slot);
		void disconnectOutput(int output_slot);

		void configure(cJSON* json);
		void serialize(cJSON* json);
	};

	//every node type that can be created by name
	struct sNodeType {
		std::string type;	//"category/name"
		std::string title;
		std::string category;
		std::function<LGraphNode*()> create;
	};

	extern std::map<std::string, sNodeType> node_types;
	void registerNodeType(const char* type, const char* title, std::function<LGraphNode*()> create);
	template<class T> void registerNodeType(const char* type, const char* title) { registerNodeType(type, title, []() -> LGraphNode* { return new T(); }); }
	LGraphNode* createNode(const char* type); //null if not registered
	std::vector<std::string> getCategories();
	void registerBaseNodes(); //litegraph_nodes.cpp, called once by the LGraph constructor

	//types as LiteGraph writes them: "number", "boolean", "vec3", -1 (event)...
	const char* typeToName(eDataType type);
	eDataType nameToType(const char* name);
	bool isTypeCompatible(eDataType output, const std::string& output_name, eDataType input, const std::string& input_name);

	//conversions of any LData
	double toNumber(const LData* data, double default_value = 0);
	bool toBool(const LData* data, bool default_value = false);
	vec3 toVec3(const LData* data, vec3 default_value = vec3());
	std::string toString(const LData* data);

	class LGraph {
	public:
		std::vector<LGraphNode*> nodes;
		std::map<int, LGraphNode*> nodes_by_id;
		std::map<int, LLink*> links;
		std::vector<LGraphNode*> execution_order;

		int last_node_id = 0;
		int last_link_id = 0;

		double time = 0;		//seconds, advanced by runStep
		float last_dt = 0;
		int iteration = 0;
		double execution_ms = 0; //of the last runStep
		int version = 0;		//changes when nodes or links change (the canvas watches it)

		//the values the host gives and takes (nodes graph/input and graph/output)
		std::map<std::string, LData> inputs;
		std::map<std::string, LData> outputs;
		//an event that reaches a graph/output of type event (the subgraph node passes it on by itself)
		std::function<void(const std::string& name, const LEvent& event)> on_output_event;

		LGraphNode* parent_node = nullptr; //the SubgraphNode that holds this graph, null for a root graph

		cJSON* extra = nullptr; //the "config" and "extra" of the JSON, kept as they were
		void* custom_data = nullptr;

		LGraph();
		virtual ~LGraph();
		void clear();

		LGraphNode* add(LGraphNode* node, bool keep_id = false);
		LGraphNode* add(const char* type, vec2 pos = vec2()); //creates it
		void remove(LGraphNode* node); //and deletes it
		LGraphNode* getNodeById(int id);
		LGraphNode* findNodeByTitle(const std::string& title);
		std::vector<LGraphNode*> findNodesByType(const std::string& type);

		LLink* connect(LGraphNode* origin, int origin_slot, LGraphNode* target, int target_slot);
		void removeLink(LLink* link);
		LLink* getLink(int id);

		void runStep(float dt = 0);
		void updateExecutionOrder();
		void setDirty() { order_dirty = true; version++; }

		void setInput(const std::string& name, const LData& value) { inputs[name] = value; }
		template<typename T> void setInput(const std::string& name, const T& value) { inputs[name].assign(value); }
		LData* getOutput(const std::string& name);
		void triggerInput(const std::string& name, const LEvent& event); //the graph/input nodes of that name (type event) trigger it

		//JSON in the LiteGraph format
		bool configure(cJSON* json);
		void serialize(cJSON* json);
		bool fromString(const std::string& str);
		std::string toString(bool formatted = true);
		bool load(const std::string& filename);
		bool save(const std::string& filename);

		//copy and paste: the nodes and the links between them, as JSON
		std::string serializeNodes(const std::vector<LGraphNode*>& nodes);
		std::vector<LGraphNode*> pasteNodes(const std::string& str, vec2 pos); //new ids, placed at pos

	private:
		bool order_dirty = true;
	};

	//"graph/subgraph": a node that holds a graph (LiteGraph's Subgraph). Every graph/input node inside is an input
	//of the node and every graph/output node an output (by name, with the type of their "type" property); each step
	//it gives its inputs to the graph, runs it with the time of the parent and takes its outputs. Events go through
	//inputs and outputs of type event. The graph is saved in the JSON of the node ("subgraph", as LiteGraph does)
	class SubgraphNode : public LGraphNode {
	public:
		LGraph* subgraph = nullptr; //owned

		SubgraphNode(); //an input "in" linked to an output "out"
		~SubgraphNode();

		//makes the slots match the graph/input and graph/output nodes of the subgraph: removes the ones that are gone,
		//adds the new ones at the end and updates the types (the links that do not fit are removed). The canvas and
		//onExecute call it, call it after editing the subgraph by code
		void syncSlots();

		void onExecute() override;
		void onAction(int slot, const LEvent& event) override;
		void onConfigure(cJSON* json) override;
		void onSerialize(cJSON* json) override;
		std::string getInfo() override;
	};

}; //namespace LiteGraph
