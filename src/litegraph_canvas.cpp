#include "litegraph_canvas.h"
#include "imgui.h"
#include <cmath>
#include <cfloat>
#include <algorithm>
#include <set>

using namespace LiteGraph;

std::map<std::string, GraphCanvas::NodeDrawer> GraphCanvas::node_drawers;
static std::vector<ImFont*> sized_fonts; //ascending FontSize

void GraphCanvas::bakeFonts(ImFontAtlas* atlas)
{
	if (!atlas)
		atlas = ImGui::GetIO().Fonts;
	if (sized_fonts.size() || atlas->IsBuilt())
		return;
	//13 px first: with an empty atlas the first font is the one of the UI
	const float sizes[] = { 13, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16, 18, 20, 22, 24, 26, 29, 32, 36, 39 };
	for (float s : sizes)
	{
		ImFontConfig cfg;
		cfg.SizePixels = s;
		sized_fonts.push_back(atlas->AddFontDefault(&cfg));
	}
	std::sort(sized_fonts.begin(), sized_fonts.end(), [](ImFont* a, ImFont* b) { return a->FontSize < b->FontSize; });
}

ImFont* GraphCanvas::getSizedFont(float size_px)
{
	if (sized_fonts.empty())
		return ImGui::GetFont();
	ImFont* best = sized_fonts[0];
	for (ImFont* f : sized_fonts)
		if (fabsf(f->FontSize - size_px) < fabsf(best->FontSize - size_px))
			best = f;
	return best;
}
std::string GraphCanvas::clipboard;

//canvas units
static const float TITLE_HEIGHT = 22.0f;
static const float SLOT_HEIGHT = 20.0f;
static const float SLOT_RADIUS = 5.0f;
static const float MIN_NODE_WIDTH = 120.0f;
static const float NODE_ROUNDING = 5.0f;

static inline ImVec2 IV(const vec2& v) { return ImVec2(v.x, v.y); }
static inline vec2 V2(const ImVec2& v) { return vec2(v.x, v.y); }

static ImU32 typeColor(eDataType type, float alpha = 1.0f)
{
	int a = (int)(alpha * 255);
	switch (type)
	{
	case eDataType::EVENT: return IM_COL32(230, 150, 70, a);
	case eDataType::NUMBER: return IM_COL32(140, 210, 140, a);
	case eDataType::BOOL: return IM_COL32(220, 110, 110, a);
	case eDataType::STRING: return IM_COL32(220, 200, 110, a);
	case eDataType::VEC2: case eDataType::VEC3: case eDataType::VEC4: case eDataType::QUAT: return IM_COL32(120, 170, 240, a);
	case eDataType::MAT4: return IM_COL32(170, 130, 230, a);
	default: return IM_COL32(170, 170, 170, a);
	}
}

static ImU32 categoryColor(const std::string& type)
{
	if (type.rfind("math/", 0) == 0) return IM_COL32(50, 80, 60, 255);
	if (type.rfind("events/", 0) == 0) return IM_COL32(95, 70, 45, 255);
	if (type.rfind("graph/", 0) == 0) return IM_COL32(50, 65, 100, 255);
	return IM_COL32(60, 60, 64, 255);
}

static bool containsNoCase(const std::string& text, const char* search)
{
	std::string a = text, b = search;
	std::transform(a.begin(), a.end(), a.begin(), [](unsigned char c) { return (char)tolower(c); });
	std::transform(b.begin(), b.end(), b.begin(), [](unsigned char c) { return (char)tolower(c); });
	return a.find(b) != std::string::npos;
}

static void bezierPoints(vec2 a, vec2 b, vec2& c1, vec2& c2)
{
	float d = (std::max)(fabsf(b.x - a.x) * 0.5f, 40.0f);
	c1 = vec2(a.x + d, a.y);
	c2 = vec2(b.x - d, b.y);
}

static vec2 bezierCenter(vec2 a, vec2 b)
{
	vec2 c1, c2;
	bezierPoints(a, b, c1, c2);
	return a * 0.125f + c1 * 0.375f + c2 * 0.375f + b * 0.125f;
}

//the input and output types of every node type, made once, to filter the add menu for a dropped link
struct sTypeSlots { std::vector<std::pair<eDataType, std::string>> inputs, outputs; };
static std::map<std::string, sTypeSlots> type_slots;

static const sTypeSlots& getTypeSlots(const std::string& type)
{
	auto it = type_slots.find(type);
	if (it != type_slots.end())
		return it->second;
	sTypeSlots& s = type_slots[type];
	LGraphNode* node = createNode(type.c_str());
	if (node)
	{
		for (auto slot : node->inputs)
			s.inputs.push_back({ slot->type, slot->type_name });
		for (auto slot : node->outputs)
			s.outputs.push_back({ slot->type, slot->type_name });
		delete node;
	}
	return s;
}

// ******************************************************

GraphCanvas::GraphCanvas(LGraph* graph)
{
	setGraph(graph);
}

void GraphCanvas::setGraph(LGraph* graph)
{
	levels.clear();
	crumbs.clear();
	showGraph(graph);
}

void GraphCanvas::showGraph(LGraph* graph)
{
	this->graph = graph;
	selected.clear();
	action = NONE;
	link_node = nullptr;
	menu_node = nullptr;
	menu_link = nullptr;
	pending_node = nullptr;
	graph_version = graph ? graph->version : -1;
}

static float textWidth(const char* text);

// SUBGRAPHS *************************************************

void GraphCanvas::openSubgraph(SubgraphNode* node)
{
	if (!node || !graph || node->graph != graph || !node->subgraph)
		return;
	levels.push_back({ graph, node->id, offset, scale, node->title });
	showGraph(node->subgraph);
	if (area_size.x > 0)
		fitView();
}

void GraphCanvas::closeSubgraph()
{
	if (levels.size())
		goToLevel((int)levels.size() - 1);
}

//shows the graph of levels[level] with the view it had
void GraphCanvas::goToLevel(int level)
{
	if (level < 0 || level >= (int)levels.size())
		return;
	sLevel l = levels[level];
	levels.resize(level);
	showGraph(l.graph);
	offset = l.offset;
	scale = l.scale;
}

//a subgraph node above was removed (by code) or holds another graph: back to the last level that is right
void GraphCanvas::validateLevels()
{
	for (int i = 0; i < (int)levels.size(); ++i)
	{
		SubgraphNode* node = dynamic_cast<SubgraphNode*>(levels[i].graph->getNodeById(levels[i].node_id));
		LGraph* next = i + 1 < (int)levels.size() ? levels[i + 1].graph : graph;
		if (!node || node->subgraph != next)
		{
			goToLevel(i);
			return;
		}
		levels[i].title = node->title;
	}
}

void GraphCanvas::updateCrumbs()
{
	crumbs.clear();
	if (levels.empty())
		return;
	vec2 pos = area_min + vec2(8, 8);
	for (int i = 0; i <= (int)levels.size(); ++i)
	{
		sCrumb c;
		c.level = i;
		c.text = i == 0 ? "graph" : levels[i - 1].title;
		vec2 size(textWidth(c.text.c_str()) + 12, ImGui::GetFontSize() + 8);
		c.min = pos;
		c.max = pos + size;
		crumbs.push_back(c);
		pos.x += size.x + 14; //room for the ">"
	}
}

void GraphCanvas::drawCrumbs(ImDrawList* dl)
{
	ImGuiIO& io = ImGui::GetIO();
	vec2 mouse = V2(io.MousePos);
	for (size_t i = 0; i < crumbs.size(); ++i)
	{
		sCrumb& c = crumbs[i];
		bool current = i + 1 == crumbs.size();
		bool over = !current && mouse.x >= c.min.x && mouse.y >= c.min.y && mouse.x < c.max.x && mouse.y < c.max.y;
		dl->AddRectFilled(IV(c.min), IV(c.max), current ? IM_COL32(60, 80, 110, 230) : over ? IM_COL32(80, 80, 90, 230) : IM_COL32(45, 45, 50, 230), 3.0f);
		dl->AddText(ImVec2(c.min.x + 6, c.min.y + 4), current ? IM_COL32(255, 255, 255, 255) : IM_COL32(190, 190, 190, 255), c.text.c_str());
		if (!current)
			dl->AddText(ImVec2(c.max.x + 4, c.min.y + 4), IM_COL32(130, 130, 130, 255), ">");
	}
}

bool GraphCanvas::isSelected(LGraphNode* node) const
{
	return std::find(selected.begin(), selected.end(), node) != selected.end();
}

void GraphCanvas::select(LGraphNode* node, bool add)
{
	if (!add)
		selected.clear();
	if (node && !isSelected(node))
		selected.push_back(node);
	if (on_node_selected)
		on_node_selected(node);
}

void GraphCanvas::deselect(LGraphNode* node)
{
	selected.erase(std::remove(selected.begin(), selected.end(), node), selected.end());
}

void GraphCanvas::deselectAll()
{
	selected.clear();
	if (on_node_selected)
		on_node_selected(nullptr);
}

void GraphCanvas::selectAll()
{
	if (graph)
		selected = graph->nodes;
}

void GraphCanvas::deleteSelected()
{
	if (!graph || read_only || selected.empty())
		return;
	std::vector<LGraphNode*> list = selected;
	selected.clear();
	for (auto n : list)
		graph->remove(n);
	menu_node = nullptr;
	markChanged();
}

void GraphCanvas::copySelected()
{
	if (graph && selected.size())
		clipboard = graph->serializeNodes(selected);
}

void GraphCanvas::paste(vec2 canvas_pos)
{
	if (!graph || read_only || clipboard.empty())
		return;
	std::vector<LGraphNode*> nodes = graph->pasteNodes(clipboard, canvas_pos);
	if (nodes.empty())
		return;
	selected = nodes;
	markChanged();
}

// LAYOUT *************************************************

static float textWidth(const char* text)
{
	return ImGui::GetFont()->CalcTextSizeA(ImGui::GetFontSize(), FLT_MAX, 0.0f, text).x;
}

vec2 GraphCanvas::computeNodeSize(LGraphNode* node)
{
	float width = (std::max)(MIN_NODE_WIDTH, textWidth(node->title.c_str()) + TITLE_HEIGHT + 16);
	size_t rows = (std::max)(node->inputs.size(), node->outputs.size());
	for (size_t i = 0; i < rows; ++i)
	{
		float w = 46; //the slots and a gap between the two labels
		if (i < node->inputs.size())
			w += textWidth(node->inputs[i]->getLabel());
		if (i < node->outputs.size())
			w += textWidth(node->outputs[i]->getLabel());
		width = (std::max)(width, w);
	}
	if (node->getInfo().size())
		rows++;
	return vec2(width, (std::max)((float)rows, 1.0f) * SLOT_HEIGHT + 6.0f);
}

void GraphCanvas::getNodeBounds(LGraphNode* node, vec2& min, vec2& max)
{
	min = vec2(node->pos.x, node->pos.y - TITLE_HEIGHT);
	if (node->collapsed)
		max = vec2(node->pos.x + (std::max)(80.0f, textWidth(node->title.c_str()) + TITLE_HEIGHT + 12), node->pos.y);
	else
		max = node->pos + node->size;
}

vec2 GraphCanvas::getSlotPos(LGraphNode* node, bool input, int slot)
{
	if (node->collapsed)
	{
		vec2 min, max;
		getNodeBounds(node, min, max);
		return vec2(input ? min.x : max.x, min.y + TITLE_HEIGHT * 0.5f);
	}
	return vec2(input ? node->pos.x : node->pos.x + node->size.x, node->pos.y + SLOT_HEIGHT * (slot + 0.5f) + 3.0f);
}

LGraphNode* GraphCanvas::getNodeAt(vec2 p)
{
	if (!graph)
		return nullptr;
	for (int i = (int)graph->nodes.size() - 1; i >= 0; --i) //the last drawn is on top
	{
		LGraphNode* n = graph->nodes[i];
		vec2 min, max;
		getNodeBounds(n, min, max);
		if (p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y)
			return n;
	}
	return nullptr;
}

bool GraphCanvas::getSlotAt(vec2 p, LGraphNode*& node, int& slot, bool& is_input)
{
	if (!graph)
		return false;
	const float radius = 10.0f;
	for (int i = (int)graph->nodes.size() - 1; i >= 0; --i)
	{
		LGraphNode* n = graph->nodes[i];
		vec2 min, max;
		getNodeBounds(n, min, max);
		if (p.x < min.x - radius || p.x > max.x + radius || p.y < min.y - radius || p.y > max.y + radius)
			continue;
		for (int k = 0; k < 2; ++k)
		{
			auto& list = k == 0 ? n->inputs : n->outputs;
			for (int j = 0; j < (int)list.size(); ++j)
			{
				vec2 sp = getSlotPos(n, k == 0, j);
				//the label too, not only the dot
				float label = n->collapsed ? 0.0f : 40.0f;
				float x0 = k == 0 ? sp.x - radius : sp.x - label;
				float x1 = k == 0 ? sp.x + label : sp.x + radius;
				if (p.x >= x0 && p.x <= x1 && fabsf(p.y - sp.y) <= SLOT_HEIGHT * 0.5f)
				{
					node = n;
					slot = j;
					is_input = k == 0;
					return true;
				}
				if (n->collapsed) //every slot in the same place: the first one
					break;
			}
		}
	}
	return false;
}

LLink* GraphCanvas::getLinkAt(vec2 p)
{
	if (!graph)
		return nullptr;
	float radius = 8.0f / (std::min)(scale, 1.0f);
	for (auto& it : graph->links)
	{
		LLink* l = it.second;
		vec2 c = bezierCenter(getSlotPos(l->origin, false, l->origin_slot), getSlotPos(l->target, true, l->target_slot));
		if ((c - p).length() < radius)
			return l;
	}
	return nullptr;
}

void GraphCanvas::fitView()
{
	if (!graph || graph->nodes.empty() || area_size.x <= 0)
	{
		offset = vec2();
		scale = 1;
		return;
	}
	vec2 lo(1e9f, 1e9f), hi(-1e9f, -1e9f);
	for (auto n : graph->nodes)
	{
		vec2 a, b;
		getNodeBounds(n, a, b);
		lo.setMin(a);
		hi.setMax(b);
	}
	vec2 size = hi - lo + vec2(80, 80);
	scale = LiteGraph::clamp((std::min)(area_size.x / size.x, area_size.y / size.y), 0.2f, 1.5f);
	vec2 center = (lo + hi) * 0.5f;
	offset = area_size * (0.5f / scale) - center;
}

// LINKS *************************************************

//links the slot (node, slot, from_input) to target: to target_slot or the first compatible one
bool GraphCanvas::connectToNode(LGraphNode* node, int slot, bool from_input, LGraphNode* target, int target_slot)
{
	if (!graph || !node || !target || node == target)
		return false;
	if (from_input)
	{
		LSlot* input = node->inputs[slot];
		if (target_slot < 0)
			for (int i = 0; i < (int)target->outputs.size() && target_slot < 0; ++i)
				if (isTypeCompatible(target->outputs[i]->type, target->outputs[i]->type_name, input->type, input->type_name))
					target_slot = i;
		return target_slot >= 0 && graph->connect(target, target_slot, node, slot) != nullptr;
	}
	LSlot* output = node->outputs[slot];
	if (target_slot < 0)
	{
		//a free input first
		for (int pass = 0; pass < 2 && target_slot < 0; ++pass)
			for (int i = 0; i < (int)target->inputs.size() && target_slot < 0; ++i)
				if ((pass == 1 || !target->inputs[i]->link) && isTypeCompatible(output->type, output->type_name, target->inputs[i]->type, target->inputs[i]->type_name))
					target_slot = i;
	}
	return target_slot >= 0 && graph->connect(node, slot, target, target_slot) != nullptr;
}

// INPUT *************************************************

void GraphCanvas::processInput(bool hovered)
{
	ImGuiIO& io = ImGui::GetIO();
	vec2 mouse = toCanvas(V2(io.MousePos));

	if (hovered)
	{
		//zoom around the mouse
		if (io.MouseWheel != 0)
		{
			float new_scale = LiteGraph::clamp(scale * (io.MouseWheel > 0 ? 1.1f : 1.0f / 1.1f), 0.1f, 3.0f);
			vec2 local = V2(io.MousePos) - area_min;
			scale = new_scale;
			offset = local * (1.0f / scale) - mouse;
		}

		if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
		{
			LGraphNode* slot_node = nullptr;
			int slot = 0;
			bool is_input = false;
			LGraphNode* node = getNodeAt(mouse);
			LLink* link = getLinkAt(mouse);
			action_start = mouse;
			action_moved = false;
			if (!read_only && getSlotAt(mouse, slot_node, slot, is_input))
			{
				LSlot* s = is_input ? slot_node->inputs[slot] : slot_node->outputs[slot];
				if (is_input && s->link) //take the link: it is dragged again from its output
				{
					link_node = s->link->origin;
					link_slot = s->link->origin_slot;
					link_from_input = false;
					graph->removeLink(s->link);
					markChanged();
				}
				else
				{
					link_node = slot_node;
					link_slot = slot;
					link_from_input = is_input;
				}
				action = LINK;
			}
			else if (node)
			{
				vec2 min, max;
				getNodeBounds(node, min, max);
				//the dot of the title collapses it
				vec2 dot(min.x + TITLE_HEIGHT * 0.5f, min.y + TITLE_HEIGHT * 0.5f);
				if ((mouse - dot).length() < 7.0f && !read_only)
				{
					node->collapsed = !node->collapsed;
					markChanged();
				}
				else
				{
					if (io.KeyCtrl && isSelected(node))
						deselect(node);
					else if (!isSelected(node))
						select(node, io.KeyCtrl || io.KeyShift);
					else if (on_node_selected)
						on_node_selected(node);
					//on top
					graph->nodes.erase(std::remove(graph->nodes.begin(), graph->nodes.end(), node), graph->nodes.end());
					graph->nodes.push_back(node);
					action = read_only ? NONE : MOVE;
				}
			}
			else if (link && !read_only)
			{
				menu_link = link;
				ImGui::OpenPopup("link_menu");
			}
			else
				action = io.KeyCtrl ? BOX : PAN;
		}
		else if (ImGui::IsMouseClicked(ImGuiMouseButton_Middle))
		{
			action = PAN;
			action_moved = true; //never deselects
		}

		if (ImGui::IsMouseClicked(ImGuiMouseButton_Right))
		{
			menu_pos = mouse;
			LGraphNode* node = getNodeAt(mouse);
			LLink* link = getLinkAt(mouse);
			if (node)
			{
				menu_node = node;
				if (!isSelected(node))
					select(node);
				ImGui::OpenPopup("node_menu");
			}
			else if (link && !read_only)
			{
				menu_link = link;
				ImGui::OpenPopup("link_menu");
			}
			else
			{
				search[0] = 0;
				pending_node = nullptr;
				ImGui::OpenPopup("canvas_menu");
			}
		}

		if (ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left))
		{
			LGraphNode* node = getNodeAt(mouse);
			if (SubgraphNode* sub = dynamic_cast<SubgraphNode*>(node))
			{
				action = NONE;
				openSubgraph(sub);
				return;
			}
			if (!node && !read_only)
			{
				action = NONE;
				menu_pos = mouse;
				search[0] = 0;
				focus_search = true;
				pending_node = nullptr;
				ImGui::OpenPopup("add_menu");
			}
		}
	}

	//dragging (it goes on outside the area)
	vec2 delta = V2(io.MouseDelta) * (1.0f / scale);
	if (delta.x != 0 || delta.y != 0)
	{
		if ((mouse - action_start).length() > 2.0f / scale)
			action_moved = true;
		if (action == PAN)
			offset += delta;
		else if (action == MOVE && action_moved)
		{
			for (auto n : selected)
				n->pos += delta;
		}
	}

	bool released = ImGui::IsMouseReleased(ImGuiMouseButton_Left) || (action == PAN && ImGui::IsMouseReleased(ImGuiMouseButton_Middle));
	if (released && action != NONE)
	{
		if (action == PAN && !action_moved)
			deselectAll();
		else if (action == MOVE && action_moved)
			markChanged();
		else if (action == BOX)
		{
			vec2 a((std::min)(action_start.x, mouse.x), (std::min)(action_start.y, mouse.y));
			vec2 b((std::max)(action_start.x, mouse.x), (std::max)(action_start.y, mouse.y));
			if (!io.KeyShift)
				selected.clear();
			for (auto n : graph->nodes)
			{
				vec2 min, max;
				getNodeBounds(n, min, max);
				if (min.x < b.x && max.x > a.x && min.y < b.y && max.y > a.y && !isSelected(n))
					selected.push_back(n);
			}
		}
		else if (action == LINK && link_node)
		{
			LGraphNode* node = nullptr;
			int slot = 0;
			bool is_input = false;
			if (getSlotAt(mouse, node, slot, is_input))
			{
				if (is_input != link_from_input && connectToNode(link_node, link_slot, link_from_input, node, slot))
					markChanged();
			}
			else if ((node = getNodeAt(mouse)))
			{
				if (connectToNode(link_node, link_slot, link_from_input, node))
					markChanged();
			}
			else if (action_moved) //on empty space: a new node linked to it
			{
				pending_node = link_node;
				pending_slot = link_slot;
				pending_from_input = link_from_input;
				menu_pos = mouse;
				search[0] = 0;
				focus_search = true;
				ImGui::OpenPopup("add_menu");
			}
		}
		action = NONE;
		link_node = nullptr;
	}

	//keys
	bool focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
	if ((focused || hovered) && !io.WantTextInput && !ImGui::IsPopupOpen("", ImGuiPopupFlags_AnyPopupId))
	{
		if (!read_only && (ImGui::IsKeyPressed(ImGuiKey_Delete, false)))
			deleteSelected();
		if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_C, false))
			copySelected();
		if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_V, false))
			paste(mouse);
		if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_D, false) && selected.size())
		{
			std::string old = clipboard;
			copySelected();
			vec2 corner(1e9f, 1e9f);
			for (auto n : selected)
				corner.setMin(n->pos);
			paste(corner + vec2(30, 30));
			clipboard = old;
		}
		if (io.KeyCtrl && ImGui::IsKeyPressed(ImGuiKey_A, false))
			selectAll();
		if (ImGui::IsKeyPressed(ImGuiKey_Home, false))
			fitView();
	}
}

// DRAW *************************************************

void GraphCanvas::drawBackground(ImDrawList* dl)
{
	vec2 max = area_min + area_size;
	dl->AddRectFilled(IV(area_min), IV(max), IM_COL32(28, 28, 30, 255));
	if (!show_grid)
		return;
	float step = 64.0f * scale;
	while (step < 16.0f)
		step *= 4.0f;
	float x0 = fmodf(offset.x * scale, step);
	float y0 = fmodf(offset.y * scale, step);
	if (x0 < 0) x0 += step;
	if (y0 < 0) y0 += step;
	ImU32 color = IM_COL32(40, 40, 44, 255);
	for (float x = area_min.x + x0; x < max.x; x += step)
		dl->AddLine(ImVec2(x, area_min.y), ImVec2(x, max.y), color);
	for (float y = area_min.y + y0; y < max.y; y += step)
		dl->AddLine(ImVec2(area_min.x, y), ImVec2(max.x, y), color);
}

static void drawLink(ImDrawList* dl, vec2 a, vec2 b, ImU32 color, float thickness, float scale, bool center_dot)
{
	//as bezierPoints, in screen units
	float d = (std::max)(fabsf(b.x - a.x) * 0.5f, 40.0f * scale);
	vec2 c1(a.x + d, a.y), c2(b.x - d, b.y);
	dl->AddBezierCubic(IV(a), IV(c1), IV(c2), IV(b), color, thickness);
	if (center_dot)
	{
		vec2 c = a * 0.125f + c1 * 0.375f + c2 * 0.375f + b * 0.125f;
		dl->AddCircleFilled(IV(c), (std::max)(2.0f, 4.0f * scale), color);
	}
}

void GraphCanvas::drawLinks(ImDrawList* dl)
{
	for (auto& it : graph->links)
	{
		LLink* l = it.second;
		if (!l->origin || !l->target)
			continue;
		vec2 a = toScreen(getSlotPos(l->origin, false, l->origin_slot));
		vec2 b = toScreen(getSlotPos(l->target, true, l->target_slot));
		bool highlight = isSelected(l->origin) || isSelected(l->target);
		//events flash when they pass
		bool fired = l->type == eDataType::EVENT && l->target->action_time >= 0 && graph->time - l->target->action_time < 0.25;
		float thickness = (highlight || fired ? 3.5f : 2.5f) * (std::max)(scale, 0.4f);
		drawLink(dl, a, b, fired ? IM_COL32(255, 220, 120, 255) : typeColor(l->type, highlight ? 1.0f : 0.8f), thickness, scale, scale > 0.4f);
	}
}

void GraphCanvas::drawNode(ImDrawList* dl, LGraphNode* node)
{
	vec2 cmin, cmax;
	getNodeBounds(node, cmin, cmax);
	vec2 min = toScreen(cmin);
	vec2 max = toScreen(cmax);
	if (max.x < area_min.x || max.y < area_min.y || min.x > area_min.x + area_size.x || min.y > area_min.y + area_size.y)
		return; //out of the view

	float alpha = node->mode == MODE_NEVER ? 0.4f : 1.0f;
	float rounding = NODE_ROUNDING * scale;
	float title_h = TITLE_HEIGHT * scale;
	//text: the default font baked at the size closest to the zoom, drawn 1:1 at whole pixels (crisp).
	//Without a baked size close to it (none baked, or out of the range) the font is scaled
	float wanted_size = ImGui::GetFontSize() * scale;
	ImFont* font = GraphCanvas::getSizedFont(wanted_size);
	float font_size = fabsf(font->FontSize - wanted_size) > wanted_size * 0.1f ? wanted_size : font->FontSize;
	bool draw_text = wanted_size >= 5.0f;
	auto snap = [](float x, float y) { return ImVec2(floorf(x + 0.5f), floorf(y + 0.5f)); };
	ImU32 text_color = IM_COL32(220, 220, 220, (int)(255 * alpha));
	ImU32 label_color = IM_COL32(180, 180, 180, (int)(255 * alpha));

	//shadow, body, title
	dl->AddRectFilled(IV(min + vec2(3, 4) * scale), IV(max + vec2(3, 4) * scale), IM_COL32(0, 0, 0, (int)(80 * alpha)), rounding);
	dl->AddRectFilled(IV(min), IV(max), IM_COL32(48, 48, 52, (int)(240 * alpha)), rounding);
	ImU32 title_color = categoryColor(node->type);
	if (node->color.x >= 0)
		title_color = IM_COL32((int)(node->color.x * 255), (int)(node->color.y * 255), (int)(node->color.z * 255), 255);
	ImVec4 tc = ImGui::ColorConvertU32ToFloat4(title_color);
	tc.w *= alpha;
	dl->AddRectFilled(IV(min), ImVec2(max.x, min.y + title_h), ImGui::ColorConvertFloat4ToU32(tc), rounding, node->collapsed ? ImDrawFlags_RoundCornersAll : ImDrawFlags_RoundCornersTop);

	//the dot that collapses it
	vec2 dot(min.x + title_h * 0.5f, min.y + title_h * 0.5f);
	if (node->collapsed)
		dl->AddCircle(IV(dot), 4.0f * scale, text_color);
	else
		dl->AddCircleFilled(IV(dot), 4.0f * scale, text_color);
	if (draw_text)
	{
		dl->PushClipRect(IV(min), ImVec2(max.x - 4 * scale, min.y + title_h), true);
		dl->AddText(font, font_size, snap(min.x + title_h, min.y + (title_h - font_size) * 0.5f), text_color, node->title.c_str());
		dl->PopClipRect();
	}

	//slot labels (the shapes go after the outline, on top of it)
	for (int k = 0; k < 2 && draw_text && !node->collapsed; ++k)
	{
		bool is_input = k == 0;
		auto& list = is_input ? node->inputs : node->outputs;
		for (int i = 0; i < (int)list.size(); ++i)
		{
			vec2 p = toScreen(getSlotPos(node, is_input, i));
			float r = SLOT_RADIUS * scale;
			const char* label = list[i]->getLabel();
			float w = font->CalcTextSizeA(font_size, FLT_MAX, 0, label).x;
			float x = is_input ? p.x + r + 4 * scale : p.x - r - 4 * scale - w;
			dl->AddText(font, font_size, snap(x, p.y - font_size * 0.5f), label_color, label);
		}
	}

	//a line of info (values...)
	if (!node->collapsed && draw_text)
	{
		std::string info = node->getInfo();
		if (info.size())
		{
			size_t rows = (std::max)(node->inputs.size(), node->outputs.size());
			float y = toScreen(vec2(0, node->pos.y + SLOT_HEIGHT * (rows + 0.5f) + 3.0f)).y;
			float w = font->CalcTextSizeA(font_size, FLT_MAX, 0, info.c_str()).x;
			float x = (std::max)(min.x + 6 * scale, (min.x + max.x) * 0.5f - w * 0.5f);
			dl->PushClipRect(IV(min), IV(max), true);
			dl->AddText(font, font_size, snap(x, y - font_size * 0.5f), IM_COL32(150, 200, 255, (int)(255 * alpha)), info.c_str());
			dl->PopClipRect();
		}
	}

	auto drawer = node_drawers.find(node->type);
	if (drawer != node_drawers.end() && !node->collapsed)
		drawer->second(this, node, dl, min, max);

	//outline: selected, or an action just arrived
	bool fired = node->action_time >= 0 && graph->time - node->action_time < 0.25;
	if (isSelected(node))
		dl->AddRect(IV(min), IV(max), IM_COL32(255, 255, 255, 200), rounding, 0, 2.0f);
	else if (fired)
		dl->AddRect(IV(min), IV(max), IM_COL32(255, 200, 100, 220), rounding, 0, 2.0f);
	else
		dl->AddRect(IV(min), IV(max), IM_COL32(0, 0, 0, 120), rounding);

	//slot shapes: balls, squares for events
	for (int k = 0; k < 2; ++k)
	{
		bool is_input = k == 0;
		auto& list = is_input ? node->inputs : node->outputs;
		for (int i = 0; i < (int)list.size(); ++i)
		{
			LSlot* s = list[i];
			vec2 p = toScreen(getSlotPos(node, is_input, i));
			ImU32 color = typeColor(s->type, alpha);
			float r = SLOT_RADIUS * scale;
			if (node->collapsed)
			{
				dl->AddCircleFilled(IV(p), r * 0.8f, color);
				break;
			}
			if (s->isEvent())
			{
				if (s->isConnected())
					dl->AddRectFilled(ImVec2(p.x - r, p.y - r), ImVec2(p.x + r, p.y + r), color);
				else
					dl->AddRect(ImVec2(p.x - r, p.y - r), ImVec2(p.x + r, p.y + r), color, 0, 0, 1.5f);
			}
			else if (s->isConnected())
				dl->AddCircleFilled(IV(p), r, color);
			else
				dl->AddCircle(IV(p), r, color, 0, 1.5f);
		}
	}
}

bool GraphCanvas::render(const char* id, vec2 size)
{
	changed = false;
	ImGui::PushID(id);
	ImVec2 avail = ImGui::GetContentRegionAvail();
	if (size.x <= 0) size.x = avail.x;
	if (size.y <= 0) size.y = avail.y;
	size.x = (std::max)(size.x, 50.0f);
	size.y = (std::max)(size.y, 50.0f);
	area_min = V2(ImGui::GetCursorScreenPos());
	area_size = size;

	ImGui::InvisibleButton("canvas", IV(size), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight | ImGuiButtonFlags_MouseButtonMiddle);
	bool hovered = ImGui::IsItemHovered();

	ImDrawList* dl = ImGui::GetWindowDrawList();
	dl->PushClipRect(IV(area_min), IV(area_min + area_size), true);
	drawBackground(dl);

	if (!graph)
	{
		dl->AddText(IV(area_min + vec2(10, 10)), IM_COL32(150, 150, 150, 255), "no graph");
		dl->PopClipRect();
		ImGui::PopID();
		return false;
	}

	//subgraphs: the path above is still right, and the slots of the subgraph nodes follow their graphs
	validateLevels();
	for (auto n : graph->nodes)
		if (SubgraphNode* sub = dynamic_cast<SubgraphNode*>(n))
			sub->syncSlots();

	//the path at the top left: a click goes to that graph, and it hides the canvas below it
	updateCrumbs();
	ImGuiIO& io = ImGui::GetIO();
	for (auto& c : crumbs)
		if (hovered && io.MousePos.x >= c.min.x && io.MousePos.y >= c.min.y && io.MousePos.x < c.max.x && io.MousePos.y < c.max.y)
		{
			hovered = false;
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left) && c.level < (int)levels.size())
			{
				goToLevel(c.level);
				updateCrumbs();
				break;
			}
		}

	//the graph changed outside (loaded, nodes removed by code): drop what may be gone
	if (graph->version != graph_version)
	{
		std::set<LGraphNode*> alive(graph->nodes.begin(), graph->nodes.end());
		selected.erase(std::remove_if(selected.begin(), selected.end(), [&](LGraphNode* n) { return !alive.count(n); }), selected.end());
		if (menu_node && !alive.count(menu_node)) menu_node = nullptr;
		if (pending_node && !alive.count(pending_node)) pending_node = nullptr;
		if (link_node && !alive.count(link_node)) { link_node = nullptr; action = NONE; }
		bool link_alive = false;
		for (auto& it : graph->links)
			if (it.second == menu_link)
				link_alive = true;
		if (!link_alive)
			menu_link = nullptr;
	}

	for (auto n : graph->nodes)
		if (!n->collapsed)
			n->size = computeNodeSize(n);

	processInput(hovered);

	drawLinks(dl);
	for (auto n : graph->nodes)
		drawNode(dl, n);

	if (action == LINK && link_node)
	{
		vec2 a = toScreen(getSlotPos(link_node, link_from_input, link_slot));
		vec2 b = V2(io.MousePos);
		LSlot* s = link_from_input ? link_node->inputs[link_slot] : link_node->outputs[link_slot];
		if (link_from_input)
			std::swap(a, b);
		drawLink(dl, a, b, typeColor(s->type), 2.5f * (std::max)(scale, 0.4f), scale, false);
	}
	else if (action == BOX)
	{
		vec2 a = toScreen(action_start);
		dl->AddRectFilled(IV(a), io.MousePos, IM_COL32(120, 160, 255, 30));
		dl->AddRect(IV(a), io.MousePos, IM_COL32(120, 160, 255, 200));
	}

	//zoom and counts in a corner
	char str[128];
	snprintf(str, sizeof(str), "%d nodes  %d links  %.0f%%", (int)graph->nodes.size(), (int)graph->links.size(), scale * 100.0f);
	dl->AddText(IV(area_min + vec2(8, area_size.y - 20)), IM_COL32(130, 130, 130, 255), str);
	drawCrumbs(dl);

	dl->PopClipRect();

	drawMenus();

	graph_version = graph->version;
	ImGui::PopID();
	return changed;
}

// MENUS *************************************************

LGraphNode* GraphCanvas::addNodeFromMenu(const std::string& type)
{
	LGraphNode* node = graph->add(type.c_str(), menu_pos + vec2(0, TITLE_HEIGHT));
	if (!node)
		return nullptr;
	if (pending_node)
	{
		//the new node goes on the side of the link
		node->size = computeNodeSize(node);
		if (pending_from_input)
			node->pos.x -= node->size.x;
		connectToNode(pending_node, pending_slot, pending_from_input, node);
		pending_node = nullptr;
	}
	select(node);
	markChanged();
	return node;
}

void GraphCanvas::drawAddNodeMenu()
{
	if (focus_search)
	{
		ImGui::SetKeyboardFocusHere();
		focus_search = false;
	}
	ImGui::SetNextItemWidth(200);
	bool enter = ImGui::InputTextWithHint("##search", "search", search, sizeof(search), ImGuiInputTextFlags_EnterReturnsTrue);

	//with a dropped link, only the types that can take it
	auto accepts = [&](const std::string& type) -> bool
	{
		if (!pending_node)
			return true;
		const sTypeSlots& s = getTypeSlots(type);
		LSlot* slot = pending_from_input ? pending_node->inputs[pending_slot] : pending_node->outputs[pending_slot];
		auto& list = pending_from_input ? s.outputs : s.inputs;
		for (auto& t : list)
		{
			bool ok = pending_from_input ? isTypeCompatible(t.first, t.second, slot->type, slot->type_name) : isTypeCompatible(slot->type, slot->type_name, t.first, t.second);
			if (ok)
				return true;
		}
		return false;
	};

	if (search[0])
	{
		std::string first;
		for (auto& it : node_types)
		{
			if (!accepts(it.first) || (!containsNoCase(it.second.title, search) && !containsNoCase(it.first, search)))
				continue;
			if (first.empty())
				first = it.first;
			if (ImGui::MenuItem(it.second.title.c_str(), it.first.c_str()))
			{
				addNodeFromMenu(it.first);
				ImGui::CloseCurrentPopup();
			}
		}
		if (enter && first.size())
		{
			addNodeFromMenu(first);
			ImGui::CloseCurrentPopup();
		}
		return;
	}

	for (auto& category : getCategories())
	{
		bool any = false;
		for (auto& it : node_types)
			if (it.second.category == category && accepts(it.first))
				any = true;
		if (!any)
			continue;
		if (ImGui::BeginMenu(category.size() ? category.c_str() : "other"))
		{
			for (auto& it : node_types)
			{
				if (it.second.category != category || !accepts(it.first))
					continue;
				if (ImGui::MenuItem(it.second.title.c_str()))
					addNodeFromMenu(it.first);
			}
			ImGui::EndMenu();
		}
	}
}

//Escape closes the menus (ImGui only does it with keyboard navigation on)
static void closeOnEscape()
{
	if (ImGui::IsKeyPressed(ImGuiKey_Escape, false))
		ImGui::CloseCurrentPopup();
}

void GraphCanvas::drawMenus()
{
	//the host window may have no padding (the Graphs section): the menus have their own
	ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10, 8));
	ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 6));
	if (ImGui::BeginPopup("add_menu"))
	{
		drawAddNodeMenu();
		closeOnEscape();
		ImGui::EndPopup();
	}
	else if (pending_node && !ImGui::IsPopupOpen("add_menu"))
		pending_node = nullptr;

	if (ImGui::BeginPopup("canvas_menu"))
	{
		if (!read_only && ImGui::BeginMenu("Add node"))
		{
			drawAddNodeMenu();
			ImGui::EndMenu();
		}
		if (!read_only && ImGui::MenuItem("Paste", "Ctrl+V", false, clipboard.size() > 0))
			paste(menu_pos);
		if (levels.size() && ImGui::MenuItem("Back to the graph above"))
			closeSubgraph();
		ImGui::Separator();
		if (ImGui::MenuItem("Select all", "Ctrl+A"))
			selectAll();
		if (ImGui::MenuItem("Fit view", "Home"))
			fitView();
		ImGui::MenuItem("Grid", nullptr, &show_grid);
		closeOnEscape();
		ImGui::EndPopup();
	}

	if (ImGui::BeginPopup("node_menu"))
	{
		LGraphNode* node = menu_node;
		if (!node)
			ImGui::CloseCurrentPopup();
		else
		{
			ImGui::TextDisabled("%s  (id %d)", node->type.c_str(), node->id);
			if (SubgraphNode* sub = dynamic_cast<SubgraphNode*>(node))
				if (ImGui::MenuItem("Open subgraph", "double click"))
				{
					openSubgraph(sub);
					ImGui::CloseCurrentPopup();
				}
			if (!read_only)
			{
				char title[128];
				snprintf(title, sizeof(title), "%s", node->title.c_str());
				ImGui::SetNextItemWidth(180);
				if (ImGui::InputText("title", title, sizeof(title)))
				{
					node->title = title;
					markChanged();
				}
				const char* modes[] = { "Always", "On event", "Never", "On trigger" };
				if (ImGui::BeginMenu("Mode"))
				{
					for (int i = 0; i < 4; ++i)
						if (ImGui::MenuItem(modes[i], nullptr, node->mode == i))
						{
							node->mode = i;
							markChanged();
						}
					ImGui::EndMenu();
				}
				if (ImGui::MenuItem(node->collapsed ? "Expand" : "Collapse"))
				{
					node->collapsed = !node->collapsed;
					markChanged();
				}
				if (ImGui::MenuItem("Disconnect"))
				{
					for (int i = 0; i < (int)node->inputs.size(); ++i)
						node->disconnectInput(i);
					for (int i = 0; i < (int)node->outputs.size(); ++i)
						node->disconnectOutput(i);
					markChanged();
				}
				ImGui::Separator();
				if (ImGui::MenuItem("Copy", "Ctrl+C"))
					copySelected();
				if (ImGui::MenuItem("Clone", "Ctrl+D"))
				{
					std::string old = clipboard;
					clipboard = graph->serializeNodes({ node });
					paste(node->pos + vec2(30, 30));
					clipboard = old;
				}
				if (ImGui::MenuItem("Remove", "Delete"))
				{
					if (!isSelected(node))
						select(node);
					deleteSelected();
					ImGui::CloseCurrentPopup();
				}
			}
		}
		closeOnEscape();
		ImGui::EndPopup();
	}

	if (ImGui::BeginPopup("link_menu"))
	{
		if (!menu_link)
			ImGui::CloseCurrentPopup();
		else
		{
			ImGui::TextDisabled("%s", typeToName(menu_link->type)[0] ? typeToName(menu_link->type) : "any");
			if (ImGui::MenuItem("Delete link"))
			{
				graph->removeLink(menu_link);
				menu_link = nullptr;
				markChanged();
			}
		}
		closeOnEscape();
		ImGui::EndPopup();
	}
	ImGui::PopStyleVar(2);
}

// INSPECTOR *************************************************

static bool inspectString(const char* label, std::string& value)
{
	char buffer[512];
	snprintf(buffer, sizeof(buffer), "%s", value.c_str());
	if (!ImGui::InputText(label, buffer, sizeof(buffer)))
		return false;
	value = buffer;
	return true;
}

bool GraphCanvas::inspectNode(LGraphNode* node)
{
	if (!node)
		return false;
	bool changed = false;
	ImGui::PushID(node);
	ImGui::TextDisabled("%s  (id %d, order %d)", node->type.c_str(), node->id, node->order);
	changed |= inspectString("title", node->title);
	const char* modes[] = { "Always", "On event", "Never", "On trigger" };
	int mode = (std::min)((std::max)(node->mode, 0), 3);
	if (ImGui::Combo("mode", &mode, modes, 4))
	{
		node->mode = mode;
		changed = true;
	}

	if (node->properties.size())
	{
		ImGui::SeparatorText("Properties");
		for (auto& p : node->properties)
		{
			bool c = false;
			LData& v = p.value;
			const char* name = p.name.c_str();
			switch (v.type)
			{
			case eDataType::NUMBER:
			{
				double min = p.min, max = p.max;
				bool limited = p.max > p.min;
				c = ImGui::DragScalar(name, ImGuiDataType_Double, &v.number, p.step, limited ? &min : nullptr, limited ? &max : nullptr, "%.3f");
				if (limited)
					v.number = (std::min)((std::max)(v.number, min), max);
				break;
			}
			case eDataType::BOOL:
				c = ImGui::Checkbox(name, &v.boolean);
				break;
			case eDataType::STRING:
			{
				std::string s = v.getString();
				if (p.values.size())
				{
					if (ImGui::BeginCombo(name, s.c_str()))
					{
						for (auto& option : p.values)
							if (ImGui::Selectable(option.c_str(), option == s))
							{
								s = option;
								c = true;
							}
						ImGui::EndCombo();
					}
				}
				else
					c = inspectString(name, s);
				if (c)
					v.assign(s);
				break;
			}
			case eDataType::VEC2:
				c = ImGui::DragFloat2(name, &v.vector2.x, p.step);
				break;
			case eDataType::VEC3:
				if (p.name.find("color") != std::string::npos)
					c = ImGui::ColorEdit3(name, &v.vector3.x);
				else
					c = ImGui::DragFloat3(name, &v.vector3.x, p.step);
				break;
			case eDataType::VEC4: case eDataType::QUAT:
				if (p.name.find("color") != std::string::npos)
					c = ImGui::ColorEdit4(name, &v.vector4.x);
				else
					c = ImGui::DragFloat4(name, &v.vector4.x, p.step);
				break;
			default:
				ImGui::Text("%s: %s", name, LiteGraph::toString(&v).c_str());
			}
			if (c)
			{
				node->onPropertyChanged(p.name);
				changed = true;
			}
		}
	}

	//what goes through it now
	if (node->inputs.size() || node->outputs.size())
	{
		ImGui::SeparatorText("Slots");
		for (auto s : node->inputs)
		{
			LData* d = node->getInputData(s->index);
			ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(typeColor(s->type)), "in  %s", s->getLabel());
			ImGui::SameLine(140);
			ImGui::TextDisabled("%s", d ? LiteGraph::toString(d).c_str() : (s->link ? "-" : "(not linked)"));
		}
		for (auto s : node->outputs)
		{
			ImGui::TextColored(ImGui::ColorConvertU32ToFloat4(typeColor(s->type)), "out %s", s->getLabel());
			ImGui::SameLine(140);
			ImGui::TextDisabled("%s", s->data.type == eDataType::NONE ? "-" : LiteGraph::toString(&s->data).c_str());
		}
	}
	ImGui::PopID();
	return changed;
}

bool GraphCanvas::inspectSelected()
{
	if (selected.size() != 1)
	{
		ImGui::TextDisabled(selected.empty() ? "No node selected" : "%d nodes selected", (int)selected.size());
		return false;
	}
	bool c = inspectNode(selected[0]);
	if (c)
		changes++;
	return c;
}
