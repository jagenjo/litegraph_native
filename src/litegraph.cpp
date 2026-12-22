#include "litegraph.h"
#include <cstring>
#include <cmath>
#include <chrono>
#include <iostream>
#include <algorithm>
#include <set>
#include "libs/cJSON.h"

using namespace LiteGraph;

std::map<std::string, LiteGraph::sNodeType> LiteGraph::node_types;

// TYPES **************************************************

const char* LiteGraph::typeToName(eDataType type)
{
	switch (type)
	{
	case eDataType::NUMBER: return "number";
	case eDataType::STRING: return "string";
	case eDataType::BOOL: return "boolean";
	case eDataType::VEC2: return "vec2";
	case eDataType::VEC3: return "vec3";
	case eDataType::VEC4: return "vec4";
	case eDataType::QUAT: return "quat";
	case eDataType::MAT4: return "mat4";
	case eDataType::ARRAY: return "array";
	case eDataType::OBJECT: return "object";
	case eDataType::POINTER: return "pointer";
	case eDataType::ENUM: return "enum";
	case eDataType::EVENT: return "event";
	case eDataType::JSON_OBJECT: return "json";
	default: return "";
	}
}

eDataType LiteGraph::nameToType(const char* name)
{
	if (!name || !name[0] || strcmp(name, "*") == 0 || strcmp(name, "0") == 0)
		return eDataType::ANY;
	std::string s = name;
	std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return (char)tolower(c); });
	if (s == "number" || s == "float" || s == "int") return eDataType::NUMBER;
	if (s == "string") return eDataType::STRING;
	if (s == "boolean" || s == "bool") return eDataType::BOOL;
	if (s == "vec2") return eDataType::VEC2;
	if (s == "vec3") return eDataType::VEC3;
	if (s == "vec4") return eDataType::VEC4;
	if (s == "quat") return eDataType::QUAT;
	if (s == "mat4") return eDataType::MAT4;
	if (s == "array") return eDataType::ARRAY;
	if (s == "object") return eDataType::OBJECT;
	if (s == "pointer") return eDataType::POINTER;
	if (s == "enum") return eDataType::ENUM;
	if (s == "event" || s == "action" || s == "-1") return eDataType::EVENT;
	if (s == "json") return eDataType::JSON_OBJECT;
	return eDataType::CUSTOM;
}

bool LiteGraph::isTypeCompatible(eDataType output, const std::string& output_name, eDataType input, const std::string& input_name)
{
	//events only with events
	if ((output == eDataType::EVENT) != (input == eDataType::EVENT))
		return false;
	if (output == eDataType::ANY || input == eDataType::ANY || output == eDataType::NONE || input == eDataType::NONE)
		return true;
	if (output == eDataType::CUSTOM || input == eDataType::CUSTOM)
		return output == input && output_name == input_name;
	if ((output == eDataType::VEC4 && input == eDataType::QUAT) || (output == eDataType::QUAT && input == eDataType::VEC4))
		return true;
	return output == input;
}

//cJSON writes the type of a slot as LiteGraph does: a string, 0 for any, -1 for events
static cJSON* typeToJSON(eDataType type, const std::string& type_name)
{
	if (type == eDataType::EVENT)
		return cJSON_CreateNumber(-1);
	if (type == eDataType::ANY || type == eDataType::NONE)
		return cJSON_CreateNumber(0);
	if (type == eDataType::CUSTOM)
		return cJSON_CreateString(type_name.c_str());
	return cJSON_CreateString(typeToName(type));
}

static eDataType typeFromJSON(cJSON* item, std::string& type_name)
{
	type_name.clear();
	if (!item)
		return eDataType::ANY;
	if (cJSON_IsNumber(item))
		return item->valuedouble < 0 ? eDataType::EVENT : eDataType::ANY;
	if (cJSON_IsString(item))
	{
		eDataType t = nameToType(item->valuestring);
		if (t == eDataType::CUSTOM)
			type_name = item->valuestring;
		return t;
	}
	return eDataType::ANY;
}

// CONVERSIONS **************************************************

double LiteGraph::toNumber(const LData* data, double default_value)
{
	if (!data)
		return default_value;
	switch (data->type)
	{
	case eDataType::NUMBER: return data->number;
	case eDataType::BOOL: return data->boolean ? 1.0 : 0.0;
	case eDataType::ENUM: return data->enumeration;
	case eDataType::VEC2: case eDataType::VEC3: case eDataType::VEC4: case eDataType::QUAT: return data->vector4.x;
	case eDataType::STRING: return data->custom_data ? atof((const char*)data->custom_data) : default_value;
	case eDataType::EVENT: return data->custom_data ? ((const LEvent*)data->custom_data)->num : default_value;
	default: return default_value;
	}
}

bool LiteGraph::toBool(const LData* data, bool default_value)
{
	if (!data)
		return default_value;
	switch (data->type)
	{
	case eDataType::BOOL: return data->boolean;
	case eDataType::NUMBER: return data->number != 0;
	case eDataType::ENUM: return data->enumeration != 0;
	case eDataType::STRING: return data->custom_data && ((const char*)data->custom_data)[0] != 0 && strcmp((const char*)data->custom_data, "false") != 0;
	case eDataType::POINTER: return data->pointer != nullptr;
	case eDataType::NONE: return default_value;
	default: return true;
	}
}

vec3 LiteGraph::toVec3(const LData* data, vec3 default_value)
{
	if (!data)
		return default_value;
	switch (data->type)
	{
	case eDataType::VEC2: return vec3(data->vector2.x, data->vector2.y, 0);
	case eDataType::VEC3: case eDataType::VEC4: case eDataType::QUAT: return data->vector3;
	case eDataType::NUMBER: { float v = (float)data->number; return vec3(v, v, v); }
	case eDataType::BOOL: { float v = data->boolean ? 1.0f : 0.0f; return vec3(v, v, v); }
	default: return default_value;
	}
}

static std::string formatNumber(double v)
{
	char str[64];
	if (v == floor(v) && fabs(v) < 1e9)
		snprintf(str, sizeof(str), "%.0f", v);
	else
		snprintf(str, sizeof(str), "%.3f", v);
	return str;
}

std::string LiteGraph::toString(const LData* data)
{
	if (!data)
		return "";
	char str[128];
	switch (data->type)
	{
	case eDataType::NONE: return "";
	case eDataType::NUMBER: return formatNumber(data->number);
	case eDataType::BOOL: return data->boolean ? "true" : "false";
	case eDataType::ENUM: return std::to_string(data->enumeration);
	case eDataType::STRING: return data->custom_data ? std::string((const char*)data->custom_data) : std::string();
	case eDataType::VEC2: snprintf(str, sizeof(str), "%.3f, %.3f", data->vector2.x, data->vector2.y); return str;
	case eDataType::VEC3: snprintf(str, sizeof(str), "%.3f, %.3f, %.3f", data->vector3.x, data->vector3.y, data->vector3.z); return str;
	case eDataType::VEC4: case eDataType::QUAT: snprintf(str, sizeof(str), "%.3f, %.3f, %.3f, %.3f", data->vector4.x, data->vector4.y, data->vector4.z, data->vector4.w); return str;
	case eDataType::EVENT: return data->custom_data ? std::string(((const LEvent*)data->custom_data)->type) : std::string("event");
	case eDataType::POINTER: snprintf(str, sizeof(str), "%p", data->pointer); return str;
	default: return typeToString(data->type);
	}
}

// NODE TYPES ***************************************************

void LiteGraph::registerNodeType(const char* type, const char* title, std::function<LGraphNode* ()> create)
{
	sNodeType& t = node_types[type];
	t.type = type;
	t.title = title ? title : type;
	std::string s = type;
	size_t pos = s.rfind('/');
	t.category = pos == std::string::npos ? "" : s.substr(0, pos);
	t.create = create;
}

LGraphNode* LiteGraph::createNode(const char* type)
{
	auto it = node_types.find(type);
	if (it == node_types.end())
		return nullptr;
	LGraphNode* node = it->second.create();
	node->type = type;
	if (node->title.empty())
		node->title = it->second.title;
	return node;
}

std::vector<std::string> LiteGraph::getCategories()
{
	std::set<std::string> categories;
	for (auto& it : node_types)
		categories.insert(it.second.category);
	return std::vector<std::string>(categories.begin(), categories.end());
}

// NODE ***************************************************

LGraphNode::LGraphNode()
{
	size.set(140, 30);
}

LGraphNode::~LGraphNode()
{
	for (auto s : inputs)
		delete s;
	for (auto s : outputs)
		delete s;
}

LSlot* LGraphNode::addInput(const char* name, eDataType type)
{
	LSlot* slot = new LSlot();
	slot->name = name;
	slot->type = type;
	slot->node = this;
	slot->is_input = true;
	slot->index = (int)inputs.size();
	inputs.push_back(slot);
	if (graph)
		graph->setDirty();
	return slot;
}

LSlot* LGraphNode::addOutput(const char* name, eDataType type)
{
	LSlot* slot = new LSlot();
	slot->name = name;
	slot->type = type;
	slot->node = this;
	slot->is_input = false;
	slot->index = (int)outputs.size();
	outputs.push_back(slot);
	if (graph)
		graph->setDirty();
	return slot;
}

void LGraphNode::removeInput(int index)
{
	if (index < 0 || index >= (int)inputs.size())
		return;
	disconnectInput(index);
	delete inputs[index];
	inputs.erase(inputs.begin() + index);
	for (int i = index; i < (int)inputs.size(); ++i)
	{
		inputs[i]->index = i;
		if (inputs[i]->link)
			inputs[i]->link->target_slot = i;
	}
	if (graph)
		graph->setDirty();
}

void LGraphNode::removeOutput(int index)
{
	if (index < 0 || index >= (int)outputs.size())
		return;
	disconnectOutput(index);
	delete outputs[index];
	outputs.erase(outputs.begin() + index);
	for (int i = index; i < (int)outputs.size(); ++i)
	{
		outputs[i]->index = i;
		for (auto l : outputs[i]->links)
			l->origin_slot = i;
	}
	if (graph)
		graph->setDirty();
}

int LGraphNode::findInputSlot(const std::string& name) const
{
	for (size_t i = 0; i < inputs.size(); ++i)
		if (inputs[i]->name == name)
			return (int)i;
	return -1;
}

int LGraphNode::findOutputSlot(const std::string& name) const
{
	for (size_t i = 0; i < outputs.size(); ++i)
		if (outputs[i]->name == name)
			return (int)i;
	return -1;
}

static sProperty* newProperty(std::vector<sProperty>& properties, const char* name)
{
	for (auto& p : properties)
		if (p.name == name)
			return &p;
	properties.push_back(sProperty());
	properties.back().name = name;
	return &properties.back();
}

sProperty* LGraphNode::addProperty(const char* name, double value, float step)
{
	sProperty* p = newProperty(properties, name);
	p->value.assign(value);
	p->step = step;
	return p;
}

sProperty* LGraphNode::addProperty(const char* name, bool value)
{
	sProperty* p = newProperty(properties, name);
	p->value.assign(value);
	return p;
}

sProperty* LGraphNode::addProperty(const char* name, const char* value, std::vector<std::string> enum_values)
{
	sProperty* p = newProperty(properties, name);
	p->value.assign(value);
	p->values = enum_values;
	return p;
}

sProperty* LGraphNode::addProperty(const char* name, const vec3& value, float step)
{
	sProperty* p = newProperty(properties, name);
	p->value.assign(value);
	p->step = step;
	return p;
}

sProperty* LGraphNode::addProperty(const char* name, const vec4& value, float step)
{
	sProperty* p = newProperty(properties, name);
	p->value.assign(value);
	p->step = step;
	return p;
}

sProperty* LGraphNode::getProperty(const std::string& name)
{
	for (auto& p : properties)
		if (p.name == name)
			return &p;
	return nullptr;
}

void LGraphNode::setProperty(const std::string& name, const LData& value)
{
	sProperty* p = getProperty(name);
	if (!p)
		return;
	p->value = value;
	onPropertyChanged(name);
}

void LGraphNode::setProperty(const std::string& name, double value)
{
	sProperty* p = getProperty(name);
	if (!p)
		return;
	if (p->value.type == eDataType::BOOL)
		p->value.assign(value != 0);
	else
		p->value.assign(value);
	onPropertyChanged(name);
}

void LGraphNode::setProperty(const std::string& name, const char* value)
{
	sProperty* p = getProperty(name);
	if (!p)
		return;
	p->value.assign(value);
	onPropertyChanged(name);
}

bool LGraphNode::isInputConnected(int slot) const
{
	return slot >= 0 && slot < (int)inputs.size() && inputs[slot]->link;
}

bool LGraphNode::isOutputConnected(int slot) const
{
	return slot >= 0 && slot < (int)outputs.size() && !outputs[slot]->links.empty();
}

LData* LGraphNode::getInputData(int slot)
{
	if (slot < 0 || slot >= (int)inputs.size())
		return nullptr;
	LLink* link = inputs[slot]->link;
	if (!link || !link->origin || link->origin_slot >= (int)link->origin->outputs.size())
		return nullptr;
	LData* data = &link->origin->outputs[link->origin_slot]->data;
	return data->type == eDataType::NONE ? nullptr : data;
}

double LGraphNode::getInputNumber(int slot, double default_value) { return toNumber(getInputData(slot), default_value); }
bool LGraphNode::getInputBool(int slot, bool default_value) { return toBool(getInputData(slot), default_value); }
vec3 LGraphNode::getInputVec3(int slot, vec3 default_value) { return toVec3(getInputData(slot), default_value); }

std::string LGraphNode::getInputString(int slot, const char* default_value)
{
	LData* data = getInputData(slot);
	return data ? LiteGraph::toString(data) : std::string(default_value);
}

LGraphNode* LGraphNode::getInputNode(int slot)
{
	if (slot < 0 || slot >= (int)inputs.size() || !inputs[slot]->link)
		return nullptr;
	return inputs[slot]->link->origin;
}

std::vector<LGraphNode*> LGraphNode::getOutputNodes(int slot)
{
	std::vector<LGraphNode*> result;
	if (slot < 0 || slot >= (int)outputs.size())
		return result;
	for (auto l : outputs[slot]->links)
		result.push_back(l->target);
	return result;
}

void LGraphNode::trigger(int slot, const LEvent& event)
{
	if (slot < 0 || slot >= (int)outputs.size())
		return;
	LSlot* output = outputs[slot];
	output->data.assign(event);
	//copy: an action can change the links (a node that removes itself...)
	std::vector<LLink*> links = output->links;
	for (auto l : links)
		if (l->target)
			l->target->triggerAction(l->target_slot, event);
}

void LGraphNode::triggerAction(int slot, const LEvent& event)
{
	if (mode == MODE_NEVER)
		return;
	if (graph)
		action_time = graph->time;
	onAction(slot, event);
	if (mode == MODE_ON_TRIGGER)
		onExecute();
}

LLink* LGraphNode::connect(int output_slot, LGraphNode* target, int input_slot)
{
	if (!graph)
		return nullptr;
	return graph->connect(this, output_slot, target, input_slot);
}

void LGraphNode::disconnectInput(int input_slot)
{
	if (input_slot < 0 || input_slot >= (int)inputs.size() || !inputs[input_slot]->link)
		return;
	if (graph)
		graph->removeLink(inputs[input_slot]->link);
}

void LGraphNode::disconnectOutput(int output_slot)
{
	if (output_slot < 0 || output_slot >= (int)outputs.size() || !graph)
		return;
	std::vector<LLink*> links = outputs[output_slot]->links;
	for (auto l : links)
		graph->removeLink(l);
}

static cJSON* dataToJSON(const LData& data)
{
	switch (data.type)
	{
	case eDataType::NUMBER: return cJSON_CreateNumber(data.number);
	case eDataType::BOOL: return cJSON_CreateBool(data.boolean);
	case eDataType::ENUM: return cJSON_CreateNumber(data.enumeration);
	case eDataType::STRING: return cJSON_CreateString(data.custom_data ? (const char*)data.custom_data : "");
	case eDataType::VEC2: return cJSON_CreateFloatArray(&data.vector2.x, 2);
	case eDataType::VEC3: return cJSON_CreateFloatArray(&data.vector3.x, 3);
	case eDataType::VEC4: case eDataType::QUAT: return cJSON_CreateFloatArray(&data.vector4.x, 4);
	case eDataType::MAT4: return cJSON_CreateFloatArray((const float*)data.custom_data, 16);
	default: return cJSON_CreateNull();
	}
}

//reads a JSON value into data; if data has a type, it is kept when the JSON can be converted to it
static void dataFromJSON(cJSON* item, LData& data)
{
	eDataType type = data.type;
	if (cJSON_IsBool(item))
	{
		bool v = cJSON_IsTrue(item);
		if (type == eDataType::NUMBER) data.assign(v ? 1.0 : 0.0);
		else data.assign(v);
	}
	else if (cJSON_IsNumber(item))
	{
		if (type == eDataType::BOOL) data.assign(item->valuedouble != 0);
		else if (type == eDataType::STRING) data.assign(formatNumber(item->valuedouble));
		else data.assign(item->valuedouble);
	}
	else if (cJSON_IsString(item))
	{
		if (type == eDataType::NUMBER) data.assign(atof(item->valuestring));
		else if (type == eDataType::BOOL) data.assign(strcmp(item->valuestring, "true") == 0);
		else data.assign(item->valuestring);
	}
	else if (cJSON_IsArray(item))
	{
		float v[16] = { 0 };
		int num = (std::min)(cJSON_GetArraySize(item), 16);
		for (int i = 0; i < num; ++i)
		{
			cJSON* e = cJSON_GetArrayItem(item, i);
			v[i] = cJSON_IsNumber(e) ? (float)e->valuedouble : 0.0f;
		}
		if (type == eDataType::MAT4 || num == 16)
		{
			mat4 m;
			memcpy(m.m, v, sizeof(float) * 16);
			data.assign(m);
		}
		else if (type == eDataType::VEC2 || (type != eDataType::VEC3 && type != eDataType::VEC4 && type != eDataType::QUAT && num == 2))
			data.assign(vec2(v[0], v[1]));
		else if (type == eDataType::VEC3 || (type != eDataType::VEC4 && type != eDataType::QUAT && num == 3))
			data.assign(vec3(v[0], v[1], v[2]));
		else
		{
			data.assign(vec4(v[0], v[1], v[2], v[3]));
			if (type == eDataType::QUAT)
				data.type = eDataType::QUAT;
		}
	}
}

static std::string colorToHex(vec3 c)
{
	char str[16];
	auto b = [](float v) { return (int)(LiteGraph::clamp(v, 0.0f, 1.0f) * 255.0f + 0.5f); };
	snprintf(str, sizeof(str), "#%02x%02x%02x", b(c.x), b(c.y), b(c.z));
	return str;
}

static bool hexToColor(const char* hex, vec3& color)
{
	if (!hex || hex[0] != '#')
		return false;
	unsigned int r = 0, g = 0, b = 0;
	size_t len = strlen(hex);
	if (len == 4)
	{
		if (sscanf_s(hex + 1, "%1x%1x%1x", &r, &g, &b) != 3)
			return false;
		r *= 17; g *= 17; b *= 17;
	}
	else if (len == 7)
	{
		if (sscanf_s(hex + 1, "%2x%2x%2x", &r, &g, &b) != 3)
			return false;
	}
	else
		return false;
	color.set(r / 255.0f, g / 255.0f, b / 255.0f);
	return true;
}

//LiteGraph writes the slots, the links are made by the graph (from "links")
void LGraphNode::configure(cJSON* json)
{
	cJSON* item;
	if ((item = cJSON_GetObjectItem(json, "title")) && cJSON_IsString(item))
		title = item->valuestring;
	if ((item = cJSON_GetObjectItem(json, "pos")))
	{
		if (cJSON_IsArray(item) && cJSON_GetArraySize(item) >= 2)
			pos.set((float)cJSON_GetArrayItem(item, 0)->valuedouble, (float)cJSON_GetArrayItem(item, 1)->valuedouble);
		else if (cJSON_IsObject(item)) //old litegraph: {"0":x,"1":y}
			pos.set(readJSONNumber(item, "0", pos.x), readJSONNumber(item, "1", pos.y));
	}
	if ((item = cJSON_GetObjectItem(json, "size")))
	{
		if (cJSON_IsArray(item) && cJSON_GetArraySize(item) >= 2)
			size.set((float)cJSON_GetArrayItem(item, 0)->valuedouble, (float)cJSON_GetArrayItem(item, 1)->valuedouble);
		else if (cJSON_IsObject(item))
			size.set(readJSONNumber(item, "0", size.x), readJSONNumber(item, "1", size.y));
	}
	mode = (int)readJSONNumber(json, "mode", (float)mode);
	order = (int)readJSONNumber(json, "order", (float)order);
	if ((item = cJSON_GetObjectItem(json, "flags")))
		collapsed = readJSONBool(item, "collapsed", false);
	if ((item = cJSON_GetObjectItem(json, "color")) && cJSON_IsString(item))
		hexToColor(item->valuestring, color);

	//slots: the ones the node made keep their type; extra ones (nodes with variable slots) are added
	cJSON* slots[2] = { cJSON_GetObjectItem(json, "inputs"), cJSON_GetObjectItem(json, "outputs") };
	for (int k = 0; k < 2; ++k)
	{
		if (!slots[k] || !cJSON_IsArray(slots[k]))
			continue;
		std::vector<LSlot*>& list = k == 0 ? inputs : outputs;
		int i = 0;
		cJSON* s;
		cJSON_ArrayForEach(s, slots[k])
		{
			std::string name = readJSONString(s, "name", "");
			std::string type_name;
			eDataType type = typeFromJSON(cJSON_GetObjectItem(s, "type"), type_name);
			if (i >= (int)list.size())
			{
				LSlot* slot = k == 0 ? addInput(name.c_str(), type) : addOutput(name.c_str(), type);
				slot->type_name = type_name;
			}
			cJSON* label = cJSON_GetObjectItem(s, "label");
			if (label && cJSON_IsString(label) && k == 0) //the label of an output of LiteGraph is often a value
				list[i]->label = label->valuestring;
			++i;
		}
	}

	cJSON* props = cJSON_GetObjectItem(json, "properties");
	if (props && cJSON_IsObject(props))
	{
		cJSON* p;
		cJSON_ArrayForEach(p, props)
		{
			sProperty* prop = getProperty(p->string);
			if (!prop)
			{
				properties.push_back(sProperty());
				properties.back().name = p->string;
				prop = &properties.back();
			}
			dataFromJSON(p, prop->value);
		}
		for (auto& prop : properties)
			onPropertyChanged(prop.name);
	}

	onConfigure(json);
}

void LGraphNode::serialize(cJSON* json)
{
	cJSON_AddNumberToObject(json, "id", id);
	cJSON_AddStringToObject(json, "type", type.c_str());
	cJSON_AddStringToObject(json, "title", title.c_str());
	cJSON_AddItemToObject(json, "pos", cJSON_CreateFloatArray(&pos.x, 2));
	cJSON_AddItemToObject(json, "size", cJSON_CreateFloatArray(&size.x, 2));
	cJSON* flags = cJSON_AddObjectToObject(json, "flags");
	if (collapsed)
		cJSON_AddBoolToObject(flags, "collapsed", true);
	cJSON_AddNumberToObject(json, "order", order);
	cJSON_AddNumberToObject(json, "mode", mode);
	if (color.x >= 0)
		cJSON_AddStringToObject(json, "color", colorToHex(color).c_str());

	if (inputs.size())
	{
		cJSON* list = cJSON_AddArrayToObject(json, "inputs");
		for (auto s : inputs)
		{
			cJSON* js = cJSON_CreateObject();
			cJSON_AddStringToObject(js, "name", s->name.c_str());
			cJSON_AddItemToObject(js, "type", typeToJSON(s->type, s->type_name));
			if (s->link)
				cJSON_AddNumberToObject(js, "link", s->link->id);
			else
				cJSON_AddNullToObject(js, "link");
			if (s->label.size())
				cJSON_AddStringToObject(js, "label", s->label.c_str());
			cJSON_AddItemToArray(list, js);
		}
	}
	if (outputs.size())
	{
		cJSON* list = cJSON_AddArrayToObject(json, "outputs");
		for (auto s : outputs)
		{
			cJSON* js = cJSON_CreateObject();
			cJSON_AddStringToObject(js, "name", s->name.c_str());
			cJSON_AddItemToObject(js, "type", typeToJSON(s->type, s->type_name));
			if (s->links.size())
			{
				cJSON* links = cJSON_AddArrayToObject(js, "links");
				for (auto l : s->links)
					cJSON_AddItemToArray(links, cJSON_CreateNumber(l->id));
			}
			else
				cJSON_AddNullToObject(js, "links");
			cJSON_AddItemToArray(list, js);
		}
	}

	cJSON* props = cJSON_AddObjectToObject(json, "properties");
	for (auto& p : properties)
		cJSON_AddItemToObject(props, p.name.c_str(), dataToJSON(p.value));

	onSerialize(json);
}

// GRAPH ***************************************************

LGraph::LGraph()
{
	static bool base_registered = false;
	if (!base_registered)
	{
		base_registered = true;
		registerBaseNodes();
	}
}

LGraph::~LGraph()
{
	clear();
}

void LGraph::clear()
{
	std::vector<LGraphNode*> copy = nodes;
	for (auto n : copy)
		n->onRemoved();
	for (auto& l : links)
		delete l.second;
	links.clear();
	for (auto n : copy)
		delete n;
	nodes.clear();
	nodes_by_id.clear();
	execution_order.clear();
	inputs.clear();
	outputs.clear();
	if (extra)
		cJSON_Delete(extra);
	extra = nullptr;
	last_node_id = 0;
	last_link_id = 0;
	time = 0;
	iteration = 0;
	setDirty();
}

LGraphNode* LGraph::add(LGraphNode* node, bool keep_id)
{
	if (!node)
		return nullptr;
	if (node->graph == this)
		return node;
	if (!keep_id || node->id < 0 || nodes_by_id.count(node->id))
		node->id = ++last_node_id;
	else if (node->id > last_node_id)
		last_node_id = node->id;
	node->graph = this;
	nodes.push_back(node);
	nodes_by_id[node->id] = node;
	setDirty();
	node->onAdded();
	return node;
}

LGraphNode* LGraph::add(const char* type, vec2 pos)
{
	LGraphNode* node = createNode(type);
	if (!node)
	{
		std::cout << "[GRAPH] unknown node type: " << type << std::endl;
		return nullptr;
	}
	node->pos = pos;
	return add(node);
}

void LGraph::remove(LGraphNode* node)
{
	if (!node || node->graph != this)
		return;
	for (int i = 0; i < (int)node->inputs.size(); ++i)
		node->disconnectInput(i);
	for (int i = 0; i < (int)node->outputs.size(); ++i)
		node->disconnectOutput(i);
	node->onRemoved();
	nodes.erase(std::remove(nodes.begin(), nodes.end(), node), nodes.end());
	nodes_by_id.erase(node->id);
	node->graph = nullptr;
	delete node;
	setDirty();
}

LGraphNode* LGraph::getNodeById(int id)
{
	auto it = nodes_by_id.find(id);
	return it == nodes_by_id.end() ? nullptr : it->second;
}

LGraphNode* LGraph::findNodeByTitle(const std::string& title)
{
	for (auto n : nodes)
		if (n->title == title)
			return n;
	return nullptr;
}

std::vector<LGraphNode*> LGraph::findNodesByType(const std::string& type)
{
	std::vector<LGraphNode*> result;
	for (auto n : nodes)
		if (n->type == type)
			result.push_back(n);
	return result;
}

LLink* LGraph::connect(LGraphNode* origin, int origin_slot, LGraphNode* target, int target_slot)
{
	if (!origin || !target || origin == target || origin->graph != this || target->graph != this)
		return nullptr;
	if (origin_slot < 0 || origin_slot >= (int)origin->outputs.size() || target_slot < 0 || target_slot >= (int)target->inputs.size())
		return nullptr;
	LSlot* output = origin->outputs[origin_slot];
	LSlot* input = target->inputs[target_slot];
	if (!isTypeCompatible(output->type, output->type_name, input->type, input->type_name))
		return nullptr;
	if (input->link) //an input has one link
	{
		if (input->link->origin == origin && input->link->origin_slot == origin_slot)
			return input->link;
		removeLink(input->link);
	}
	LLink* link = new LLink();
	link->id = ++last_link_id;
	link->type = output->type == eDataType::ANY ? input->type : output->type;
	link->origin = origin;
	link->origin_slot = origin_slot;
	link->target = target;
	link->target_slot = target_slot;
	links[link->id] = link;
	input->link = link;
	output->links.push_back(link);
	setDirty();
	origin->onConnectionsChange(false, origin_slot, true);
	target->onConnectionsChange(true, target_slot, true);
	return link;
}

void LGraph::removeLink(LLink* link)
{
	if (!link)
		return;
	auto it = links.find(link->id);
	if (it == links.end() || it->second != link)
		return;
	links.erase(it);
	LGraphNode* origin = link->origin;
	LGraphNode* target = link->target;
	int origin_slot = link->origin_slot;
	int target_slot = link->target_slot;
	if (origin && origin_slot < (int)origin->outputs.size())
	{
		auto& list = origin->outputs[origin_slot]->links;
		list.erase(std::remove(list.begin(), list.end(), link), list.end());
	}
	if (target && target_slot < (int)target->inputs.size() && target->inputs[target_slot]->link == link)
		target->inputs[target_slot]->link = nullptr;
	delete link;
	setDirty();
	if (origin)
		origin->onConnectionsChange(false, origin_slot, false);
	if (target)
		target->onConnectionsChange(true, target_slot, false);
}

LLink* LGraph::getLink(int id)
{
	auto it = links.find(id);
	return it == links.end() ? nullptr : it->second;
}

//topological order (Kahn): a node runs after every node linked to its inputs; the nodes of a loop go last
void LGraph::updateExecutionOrder()
{
	order_dirty = false;
	execution_order.clear();
	std::map<LGraphNode*, int> pending; //inputs linked from nodes not placed yet
	std::vector<LGraphNode*> ready;
	for (auto n : nodes)
	{
		int count = 0;
		for (auto s : n->inputs)
			if (s->link && s->link->origin && !s->isEvent())
				count++;
		pending[n] = count;
		if (!count)
			ready.push_back(n);
	}
	//stable: by position in the list
	size_t index = 0;
	while (index < ready.size())
	{
		LGraphNode* n = ready[index++];
		execution_order.push_back(n);
		for (auto s : n->outputs)
		{
			if (s->isEvent())
				continue;
			for (auto l : s->links)
				if (l->target && --pending[l->target] == 0)
					ready.push_back(l->target);
		}
	}
	if (execution_order.size() != nodes.size()) //a loop
		for (auto n : nodes)
			if (pending[n] > 0)
				execution_order.push_back(n);
	for (size_t i = 0; i < execution_order.size(); ++i)
		execution_order[i]->order = (int)i;
}

void LGraph::runStep(float dt)
{
	auto start = std::chrono::high_resolution_clock::now();
	if (order_dirty)
		updateExecutionOrder();
	last_dt = dt;
	time += dt;
	//copy: a node can add or remove nodes while executing
	std::vector<LGraphNode*> order = execution_order;
	int current_version = version;
	for (auto n : order)
	{
		if (n->mode == MODE_ALWAYS)
			n->onExecute();
		if (version != current_version) //the graph changed: the pointers of the copy may be gone
			break;
	}
	iteration++;
	execution_ms = std::chrono::duration<double, std::milli>(std::chrono::high_resolution_clock::now() - start).count();
}

LData* LGraph::getOutput(const std::string& name)
{
	auto it = outputs.find(name);
	return it == outputs.end() ? nullptr : &it->second;
}

void LGraph::triggerInput(const std::string& name, const LEvent& event)
{
	std::vector<LGraphNode*> list = findNodesByType("graph/input"); //copy: an action can change the graph
	for (auto n : list)
	{
		sProperty* p = n->getProperty("name");
		if (p && LiteGraph::toString(&p->value) == name && n->mode != MODE_NEVER)
			n->trigger(0, event);
	}
}

bool LGraph::configure(cJSON* json)
{
	clear();
	if (!json)
		return false;

	cJSON* list = cJSON_GetObjectItem(json, "nodes");
	cJSON* n;
	int errors = 0;
	cJSON_ArrayForEach(n, list)
	{
		std::string type = readJSONString(n, "type", "");
		LGraphNode* node = createNode(type.c_str());
		if (!node)
		{
			std::cout << "[GRAPH] node type not found: " << type << std::endl;
			errors++;
			continue;
		}
		node->id = (int)readJSONNumber(n, "id", -1);
		add(node, true);
		node->configure(n);
	}

	//links: [id, origin_id, origin_slot, target_id, target_slot, type] (or objects in newer LiteGraph)
	cJSON* jlinks = cJSON_GetObjectItem(json, "links");
	cJSON* l;
	auto readLink = [](cJSON* l, int* v)
	{
		if (cJSON_IsArray(l))
		{
			for (int i = 0; i < 5 && i < cJSON_GetArraySize(l); ++i)
				v[i] = (int)cJSON_GetArrayItem(l, i)->valuedouble;
		}
		else if (cJSON_IsObject(l))
		{
			v[0] = (int)readJSONNumber(l, "id", -1);
			v[1] = (int)readJSONNumber(l, "origin_id", -1);
			v[2] = (int)readJSONNumber(l, "origin_slot", -1);
			v[3] = (int)readJSONNumber(l, "target_id", -1);
			v[4] = (int)readJSONNumber(l, "target_slot", -1);
		}
	};
	//the new links get ids over every id of the file, then the one of the file: they never take an id still to come
	cJSON_ArrayForEach(l, jlinks)
	{
		int v[5] = { -1, -1, -1, -1, -1 };
		readLink(l, v);
		last_link_id = (std::max)(last_link_id, v[0]);
	}
	cJSON_ArrayForEach(l, jlinks)
	{
		int v[5] = { -1, -1, -1, -1, -1 };
		readLink(l, v);
		LGraphNode* origin = getNodeById(v[1]);
		LGraphNode* target = getNodeById(v[3]);
		LLink* link = connect(origin, v[2], target, v[4]);
		if (!link)
		{
			std::cout << "[GRAPH] link " << v[0] << " could not be made" << std::endl;
			errors++;
			continue;
		}
		//keep the id of the file
		if (v[0] >= 0 && link->id != v[0] && !links.count(v[0]))
		{
			links.erase(link->id);
			link->id = v[0];
			links[link->id] = link;
		}
	}

	last_node_id = (std::max)(last_node_id, (int)readJSONNumber(json, "last_node_id", 0));
	int max_link = 0;
	for (auto& it : links)
		max_link = (std::max)(max_link, it.first);
	last_link_id = (std::max)(max_link, (int)readJSONNumber(json, "last_link_id", 0));

	//kept to write them back
	extra = cJSON_CreateObject();
	const char* kept[] = { "groups", "config", "extra" };
	for (const char* k : kept)
		if (cJSON* item = cJSON_GetObjectItem(json, k))
			cJSON_AddItemToObject(extra, k, cJSON_Duplicate(item, true));

	setDirty();
	return errors == 0;
}

void LGraph::serialize(cJSON* json)
{
	if (order_dirty)
		updateExecutionOrder();
	cJSON_AddNumberToObject(json, "last_node_id", last_node_id);
	cJSON_AddNumberToObject(json, "last_link_id", last_link_id);
	cJSON* jnodes = cJSON_AddArrayToObject(json, "nodes");
	for (auto n : nodes)
	{
		cJSON* jn = cJSON_CreateObject();
		n->serialize(jn);
		cJSON_AddItemToArray(jnodes, jn);
	}
	cJSON* jlinks = cJSON_AddArrayToObject(json, "links");
	for (auto& it : links)
	{
		LLink* l = it.second;
		cJSON* jl = cJSON_CreateArray();
		cJSON_AddItemToArray(jl, cJSON_CreateNumber(l->id));
		cJSON_AddItemToArray(jl, cJSON_CreateNumber(l->origin->id));
		cJSON_AddItemToArray(jl, cJSON_CreateNumber(l->origin_slot));
		cJSON_AddItemToArray(jl, cJSON_CreateNumber(l->target->id));
		cJSON_AddItemToArray(jl, cJSON_CreateNumber(l->target_slot));
		LSlot* out = l->origin->outputs[l->origin_slot];
		cJSON_AddItemToArray(jl, typeToJSON(l->type, out->type_name));
		cJSON_AddItemToArray(jlinks, jl);
	}
	const char* kept[] = { "groups", "config", "extra" };
	for (const char* k : kept)
	{
		cJSON* item = extra ? cJSON_GetObjectItem(extra, k) : nullptr;
		if (item)
			cJSON_AddItemToObject(json, k, cJSON_Duplicate(item, true));
		else if (strcmp(k, "extra") != 0)
			cJSON_AddItemToObject(json, k, strcmp(k, "groups") == 0 ? cJSON_CreateArray() : cJSON_CreateObject());
	}
	cJSON_AddNumberToObject(json, "version", 0.4);
}

bool LGraph::fromString(const std::string& str)
{
	cJSON* json = cJSON_Parse(str.c_str());
	if (!json)
	{
		std::cout << "[GRAPH] JSON could not be parsed" << std::endl;
		clear();
		return false;
	}
	bool ok = configure(json);
	cJSON_Delete(json);
	return ok;
}

std::string LGraph::toString(bool formatted)
{
	cJSON* json = cJSON_CreateObject();
	serialize(json);
	char* str = formatted ? cJSON_Print(json) : cJSON_PrintUnformatted(json);
	std::string result = str ? str : "";
	if (str)
		cJSON_free(str);
	cJSON_Delete(json);
	return result;
}

bool LGraph::load(const std::string& filename)
{
	std::string content;
	if (!readFile(filename, content))
		return false;
	return fromString(content);
}

bool LGraph::save(const std::string& filename)
{
	std::string content = toString(true);
	return writeFile(filename, content);
}

std::string LGraph::serializeNodes(const std::vector<LGraphNode*>& list)
{
	std::set<LGraphNode*> selected(list.begin(), list.end());
	cJSON* json = cJSON_CreateObject();
	cJSON* jnodes = cJSON_AddArrayToObject(json, "nodes");
	for (auto n : list)
	{
		cJSON* jn = cJSON_CreateObject();
		n->serialize(jn);
		cJSON_AddItemToArray(jnodes, jn);
	}
	cJSON* jlinks = cJSON_AddArrayToObject(json, "links");
	for (auto& it : links)
	{
		LLink* l = it.second;
		if (!selected.count(l->origin) || !selected.count(l->target))
			continue;
		int v[5] = { l->id, l->origin->id, l->origin_slot, l->target->id, l->target_slot };
		cJSON_AddItemToArray(jlinks, cJSON_CreateIntArray(v, 5));
	}
	char* str = cJSON_PrintUnformatted(json);
	std::string result = str ? str : "";
	if (str)
		cJSON_free(str);
	cJSON_Delete(json);
	return result;
}

std::vector<LGraphNode*> LGraph::pasteNodes(const std::string& str, vec2 pos)
{
	std::vector<LGraphNode*> result;
	cJSON* json = cJSON_Parse(str.c_str());
	if (!json)
		return result;
	std::map<int, LGraphNode*> by_old_id;
	vec2 min_pos(1e9f, 1e9f);
	cJSON* n;
	cJSON_ArrayForEach(n, cJSON_GetObjectItem(json, "nodes"))
	{
		std::string type = readJSONString(n, "type", "");
		LGraphNode* node = createNode(type.c_str());
		if (!node)
			continue;
		node->configure(n);
		//the slots of the copy say they had links: they are made below
		add(node);
		by_old_id[(int)readJSONNumber(n, "id", -1)] = node;
		min_pos.setMin(node->pos);
		result.push_back(node);
	}
	for (auto node : result)
		node->pos = node->pos - min_pos + pos;
	cJSON* l;
	cJSON_ArrayForEach(l, cJSON_GetObjectItem(json, "links"))
	{
		if (cJSON_GetArraySize(l) < 5)
			continue;
		int v[5];
		for (int i = 0; i < 5; ++i)
			v[i] = (int)cJSON_GetArrayItem(l, i)->valuedouble;
		if (by_old_id.count(v[1]) && by_old_id.count(v[3]))
			connect(by_old_id[v[1]], v[2], by_old_id[v[3]], v[4]);
	}
	cJSON_Delete(json);
	return result;
}
