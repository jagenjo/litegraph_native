# litegraph_native

A C++ implementation of [LiteGraph](https://github.com/jagenjo/litegraph.js): graphs of nodes to code behaviours, materials, FX or anything else with boxes and links, that read and write the JSON of litegraph.js, plus an optional ImGui editor of them. C++14, no dependency but cJSON (included) and, for the editor, [Dear ImGui](https://github.com/ocornut/imgui).

| Files | What | Needs |
|---|---|---|
| `src/litegraph_data.h/.cpp` | `LData` (the data of a link), `LEvent`, minimal `vec2`/`vec3`/`vec4`/`mat4`, file and JSON helpers | cJSON |
| `src/litegraph.h/.cpp`, `src/litegraph_nodes.cpp` | the graph: nodes, slots, links, execution, JSON, the node types | the above |
| `src/litegraph_canvas.h/.cpp` | `LiteGraph::GraphCanvas`, draws and edits a graph with ImGui | the above, ImGui (1.89 or newer) |
| `src/libs/cJSON.c/.h` | [cJSON](https://github.com/DaveGamble/cJSON) 1.7.12 | |

To use it, add `src/litegraph.cpp`, `src/litegraph_data.cpp`, `src/litegraph_nodes.cpp` and `src/libs/cJSON.c` to your project (and `src/litegraph_canvas.cpp` for the editor, with ImGui in the include path). Everything is in the namespace `LiteGraph`. It is the graph of [litengine](https://github.com/jagenjo/litengine) (`src/graph`), without the engine.

## Building the examples

- Windows: `visualstudio/litegraph_native.sln` (console app).
- Linux/macOS: `make`, then `make test`.
- `litegraph_cpp [file.json] [seconds]` runs a graph and prints its outputs (`data/events2.JSON` by default), `litegraph_cpp --test [data folder]` runs the tests (`tests/tests.cpp`), `make canvas IMGUI_DIR=path/to/imgui` checks that the canvas compiles.

## The data

The data between nodes is `LData` (`litegraph_data.h`): every output slot owns one, and an input reads the `LData` of the output it is linked to through a pointer, so nothing is copied. Events go through slots of type `EVENT`: `trigger(slot, event)` calls `onAction` of the linked nodes at once.

`toNumber`, `toBool`, `toVec3` and `toString` read any `LData` (a number from a bool, a vec3 from a number...).

## Using a graph

```cpp
#include "litegraph.h"
using namespace LiteGraph;

LGraph graph;
graph.load("data/graph.JSON");

//every frame
graph.setInput("speed", 2.0);          //read by the "graph/input" nodes named speed
graph.runStep(dt);                     //executes the nodes in order
LData* wave = graph.getOutput("wave"); //written by the "graph/output" nodes
float v = (float)toNumber(wave);
```

Or build it by code:

```cpp
LGraphNode* time = graph.add("basic/time", vec2(0, 0));
LGraphNode* sin = graph.add("math/trigonometry", vec2(200, 0));
LGraphNode* out = graph.add("graph/output", vec2(400, 0));
out->setProperty("name", "wave");
graph.connect(time, 1, sin, 0);        //output 1 (in sec) to input 0
graph.connect(sin, 0, out, 0);
std::string json = graph.toString();
```

- `runStep(dt)` runs the nodes in `MODE_ALWAYS` in a topological order of their data links (a loop goes last); `MODE_ON_EVENT` nodes only react to actions, `MODE_ON_TRIGGER` ones also execute when an action arrives, `MODE_NEVER` is muted. `graph.time` is the sum of the `dt`.
- A link checks the types: `ANY` takes everything, events only go to events, `CUSTOM` types (a name in the JSON the library does not know) only to the same name. An input has one link: a new one replaces it.
- `serializeNodes(list)` and `pasteNodes(json, pos)` copy nodes with the links between them (new ids).

## JSON

The files are the ones of LiteGraph (`LGraph.serialize()` in litegraph.js), so graphs can go both ways: `nodes` with `id`, `type`, `title`, `pos`, `size`, `flags.collapsed`, `mode`, `inputs`/`outputs` (type `"number"`, `"boolean"`, `"vec3"`..., `0` any, `-1` event), `properties`, and `links` as `[id, origin_id, origin_slot, target_id, target_slot, type]`. `groups`, `config` and `extra` are kept as they were. The `pos` of a node is the top left of its body: the title is above it.

## Node types

| Category | Types |
|---|---|
| basic | `const` (number), `boolean`, `string`, `vec3`, `time` (ms, s, delta), `watch` (shows its input), `console` (prints on an action), `data` (a JSON value), `object_property` (a member of a JSON object) |
| math | `operation` (+ - * / % ^ max min), `condition` (== != > < >= <= \|\| &&), `trigonometry`, `gate` (A or B by a bool), `compose_vec3`, `split_vec3` |
| events | `timer` (every interval ms), `on_change` (a bool that changes), `counter` |
| graph | `input`, `output` (the values of the host, by name, with a `type`: `*` any, number, boolean, string, vec3, vec4, event), `subgraph` (a graph inside a node, below) |

A new type derives from `LGraphNode`, adds its slots and properties in the constructor and is registered once with its name and title:

```cpp
class ScaleNode : public LGraphNode {
public:
	ScaleNode()
	{
		addInput("v", eDataType::NUMBER);
		addOutput("out", eDataType::NUMBER);
		addProperty("factor", 2.0);    //saved in the JSON, edited in the inspector
	}
	void onExecute() override { setOutputData(0, getInputNumber(0) * properties[0].value.number); }
	std::string getInfo() override { return "x" + toString(&properties[0].value); } //shown in the node
};

registerNodeType<ScaleNode>("math/scale", "Scale");
```

Other hooks: `onAction(slot, event)` for event inputs, `trigger(slot, event)` to send one, `onPropertyChanged`, `onConnectionsChange`, `onAdded`, `onRemoved`, `onConfigure(cJSON*)` and `onSerialize(cJSON*)` for extra data. A property with a list of values (`addProperty("OP", "+", {"+", "-"})`) is a combo.

## Subgraphs

A `graph/subgraph` node (`SubgraphNode`, like LiteGraph's Subgraph) holds a graph, `node->subgraph`. Its slots are the `graph/input` and `graph/output` nodes inside, by their `name`, with the type of their `type` property; a new one goes at the end, a removed or renamed one takes its links with it, and a link that no longer fits a new type is removed. Each step the node gives the values of its inputs to the subgraph (an input not linked uses the `default` of the `graph/input`), runs it with the time of the parent graph and takes its outputs. An event that reaches an input of the node triggers the `graph/input` of that name (`LGraph::triggerInput(name, event)`), and an event that reaches a `graph/output` of type event triggers that output of the node (and `LGraph::on_output_event`, for a host). Subgraphs can hold subgraphs, and `subgraph->parent_node` is the node that holds one.

A new subgraph node passes `in` to `out`. By code:

```cpp
SubgraphNode* sub = (SubgraphNode*)graph.add("graph/subgraph", vec2(200, 0));
LGraph* inner = sub->subgraph;
LGraphNode* k = inner->add("graph/input", vec2(0, 200));
k->setProperty("name", "k");
k->setProperty("type", "number");
//... nodes and links of inner
sub->syncSlots(); //the slots follow the graph/input and graph/output nodes (the canvas and onExecute call it too)
graph.connect(some_node, 0, sub, sub->findInputSlot("k"));
```

The JSON of the node has the graph in `"subgraph"`, as LiteGraph writes it (LiteGraph's `value` of a `graph/input` is read as its `default`). `data/subgraph.json` is an example: a "Wave" subgraph with number inputs, an event input and an event output.

## The canvas

```cpp
#include "litegraph_canvas.h"

GraphCanvas canvas(&graph);

ImGui::Begin("My graph");
canvas.render("canvas");               //fills the free area of the window; true if the user changed the graph
ImGui::End();

ImGui::Begin("Inspector");
canvas.inspectSelected();              //title, mode and properties of the selected node
ImGui::End();
```

Mouse: drag the background to pan (also the middle button), wheel to zoom, drag a node to move it with the selected ones, Ctrl+drag for a box selection, drag from a slot to link it, drag a linked input to take its link, drop a link on a node to link its first compatible slot, or on empty space to add a node linked to it (the menu only lists the types that can take it), click the dot of a link to delete it, click the dot of a title to collapse the node, right click for the menus, double click the background to search a type, double click a subgraph node (or "Open subgraph" in its menu) to edit the graph inside it: a path at the top left (`graph > Wave`) goes back to the graphs above, and so does "Back to the graph above" in the menu of the background. `canvas.graph` is the graph shown and `canvas.getRootGraph()` the one given to `setGraph`, which closes the open subgraphs; `openSubgraph(node)`, `closeSubgraph()` and `getDepth()` do it by code. Keys: Delete, Ctrl+C, Ctrl+V, Ctrl+D, Ctrl+A, Home (fit the view), Escape closes a menu. `canvas.changes` counts the edits (for an unsaved mark). `GraphCanvas::node_drawers[type]` draws more inside the nodes of a type (a preview).

**Crisp text:** call `GraphCanvas::bakeFonts()` once after `ImGui::CreateContext()` and before the font atlas is built (the first `NewFrame`, or your backend's font upload). It bakes the default font of ImGui at sizes from 5 to 39 px (13 px first, which stays the font of the UI if the atlas was empty), and the canvas draws the text of the nodes with the one closest to the zoom, at its own size and on whole pixels, so it stays crisp at any zoom. Without it the text is the current font scaled. To bake your own font instead, fill the atlas yourself: `getSizedFont(px)` then picks among those.

## Changes from the first version

This is a rewrite: the old classes are gone. The JSON files are the same (the samples in `data/` load and run), and so are `basic/data` and `basic/object_property`. In code:

- `LiteGraph::init()` is not needed: the first `LGraph` registers the base node types (`registerBaseNodes`).
- `graph.configure(string)` is `graph.fromString(string)` (or `graph.load(filename)`; `configure(cJSON*)` takes a parsed one). `getFileContent` is `readFile(filename, content)`.
- `DataType` is `eDataType`, and the nodes register with `registerNodeType<T>("category/name", "Title")` instead of `REGISTERNODE`/`CTOR_NODE`.
- A node's `configure(void*)` and `serialize()` are `onConfigure(cJSON*)` and `onSerialize(cJSON*)`, and its values are `properties` (`addProperty`, `setProperty`), saved and edited for you.

## License

MIT, see `LICENSE`.
