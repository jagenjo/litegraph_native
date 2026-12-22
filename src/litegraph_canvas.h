#pragma once
/*	GraphCanvas: draws a LiteGraph::LGraph with ImGui and lets the user edit it (like LGraphCanvas of LiteGraph).
	It draws inside the current ImGui window, so it can go in any panel:

		ImGui::Begin("My graph");
		canvas.render("canvas");		//the whole free area of the window
		ImGui::End();

	Mouse: drag the background to pan (or the middle button), wheel to zoom, drag a node to move it (and the selected
	ones), Ctrl+drag to select with a box, drag from a slot to link it (release on empty space to add a node linked to
	it), drag a linked input to take its link, click the dot of a link to delete it, right click for the menus,
	double click on the background to search a node. Keys: Delete, Ctrl+C, Ctrl+V, Ctrl+D, Ctrl+A, Home (fit).
	Double click a subgraph node (or "Open subgraph" in its menu) to edit the graph inside: a path at the top left
	goes back to the graphs above it. `graph` is the graph shown; the one given to setGraph is getRootGraph().
	The properties of a node are edited with inspectNode (an inspector panel), not inside the node.
*/

#include "litegraph.h"

struct ImDrawList;
struct ImFont;
struct ImFontAtlas;

namespace LiteGraph {

	class GraphCanvas {
	public:
		typedef std::function<void(GraphCanvas* canvas, LGraphNode* node, ImDrawList* draw_list, vec2 min, vec2 max)> NodeDrawer;

		LGraph* graph = nullptr;
		vec2 offset;		//screen = (canvas + offset) * scale, from the top left of the area
		float scale = 1.0f;
		std::vector<LGraphNode*> selected;
		bool show_grid = true;
		bool read_only = false;
		int changes = 0;	//edits made by the user (moves, links, nodes, properties)

		std::function<void(LGraphNode*)> on_node_selected;

		//draws more in a node of a type, after the node (a preview, a curve...)
		static std::map<std::string, NodeDrawer> node_drawers;

		GraphCanvas(LGraph* graph = nullptr);
		void setGraph(LGraph* graph); //the root graph: closes the subgraphs that were open

		//subgraphs: shows the graph of a subgraph node of the graph shown, and goes back up
		void openSubgraph(SubgraphNode* node);
		void closeSubgraph();				//to the graph above
		LGraph* getRootGraph() const { return levels.empty() ? graph : levels[0].graph; }
		int getDepth() const { return (int)levels.size(); } //0: the root graph is shown

		//draws and edits the graph in the free area of the current ImGui window (or size); true if the user changed it
		bool render(const char* id, vec2 size = vec2());

		//crisp text at any zoom: bakes the default font of ImGui at sizes from 5 to 39 px. Call it once before the
		//font atlas is built (before the first ImGui::NewFrame), else the text is the default font scaled (blurry)
		static void bakeFonts(ImFontAtlas* atlas = nullptr); //null: the one of ImGui::GetIO()
		static ImFont* getSizedFont(float size_px); //the baked size closest to size_px, or the current font

		//ImGui widgets for the title, mode and properties of a node; true if something changed
		static bool inspectNode(LGraphNode* node);
		bool inspectSelected();

		void fitView();
		vec2 toScreen(vec2 canvas_pos) const { return area_min + (canvas_pos + offset) * scale; }
		vec2 toCanvas(vec2 screen_pos) const { return (screen_pos - area_min) * (1.0f / scale) - offset; }

		bool isSelected(LGraphNode* node) const;
		void select(LGraphNode* node, bool add = false);
		void deselect(LGraphNode* node);
		void deselectAll();
		void selectAll();
		void deleteSelected();
		void copySelected();
		void paste(vec2 canvas_pos);

		vec2 computeNodeSize(LGraphNode* node);
		void getNodeBounds(LGraphNode* node, vec2& min, vec2& max); //canvas units, with the title
		vec2 getSlotPos(LGraphNode* node, bool input, int slot);	//canvas units
		LGraphNode* getNodeAt(vec2 canvas_pos);
		bool getSlotAt(vec2 canvas_pos, LGraphNode*& node, int& slot, bool& is_input);
		LLink* getLinkAt(vec2 canvas_pos);

	private:
		enum eAction { NONE, PAN, MOVE, LINK, BOX };
		eAction action = NONE;
		bool action_moved = false;
		vec2 action_start;			//canvas
		LGraphNode* link_node = nullptr;
		int link_slot = 0;
		bool link_from_input = false;

		vec2 area_min, area_size;	//screen
		int graph_version = -1;

		//the graphs above the one shown: graph holds the subgraph node node_id, whose subgraph is the next one
		struct sLevel { LGraph* graph; int node_id; vec2 offset; float scale; std::string title; };
		std::vector<sLevel> levels;
		struct sCrumb { vec2 min, max; int level; std::string text; };
		std::vector<sCrumb> crumbs;	//the path drawn at the top left (screen)
		void showGraph(LGraph* graph);
		void goToLevel(int level);
		void validateLevels();
		void updateCrumbs();
		void drawCrumbs(ImDrawList* dl);

		//menus
		vec2 menu_pos;				//canvas
		LGraphNode* menu_node = nullptr;
		LLink* menu_link = nullptr;
		char search[128] = { 0 };
		bool focus_search = false;
		LGraphNode* pending_node = nullptr; //a link dropped on empty space: the node of the new node's link
		int pending_slot = 0;
		bool pending_from_input = false;

		bool changed = false;
		static std::string clipboard;

		void processInput(bool hovered);
		void drawBackground(ImDrawList* dl);
		void drawLinks(ImDrawList* dl);
		void drawNode(ImDrawList* dl, LGraphNode* node);
		void drawMenus();
		void drawAddNodeMenu();
		LGraphNode* addNodeFromMenu(const std::string& type);
		bool connectToNode(LGraphNode* node, int slot, bool from_input, LGraphNode* target, int target_slot = -1);
		void markChanged() { changed = true; changes++; }
	};

}; //namespace LiteGraph
