#include "litegraph_data.h"
#include <fstream>
#include <sstream>
#include "libs/cJSON.h"

using namespace LiteGraph;

LData::LData()
{
	type = eDataType::NONE;
	vector4 = vec4();
	bytes = 0;
	custom_data = nullptr;
}

LData::LData(const LData& other)
{
	type = other.type;
	bytes = other.bytes;
	vector4 = other.vector4; //the bigger one
	custom_data = nullptr;
	if (other.custom_data && bytes)
	{
		custom_data = (void*)new uint8_t[bytes];
		memcpy(custom_data, other.custom_data, bytes);
	}
}

LData::~LData()
{
	clear();
}

void LData::clear()
{
	if (custom_data)
	{
		if (type == eDataType::ARRAY) //made with new LData[]: their destructors free what they own
			delete[] (LData*)custom_data;
		else
			delete[] (uint8_t*)custom_data;
		bytes = 0;
		custom_data = nullptr;
	}
}

void LData::setType(eDataType type)
{
	if (type == this->type)
		return;
	int size = 0;
	switch (type)
	{
	case eDataType::MAT4: size = sizeof(mat4); break;
	case eDataType::EVENT: size = sizeof(LEvent); break;
	default: size = 0;
	}
	if (bytes != size || this->type == eDataType::ARRAY)
		clear(); //with the old type: an array is freed as an array
	this->type = type;
	if (size && !custom_data)
	{
		custom_data = (void*)new uint8_t[size];
		bytes = size;
		memset(custom_data, 0, bytes);
	}
}

void LData::assign(mat4 v)
{
	setType(eDataType::MAT4);
	memcpy(custom_data, &v, bytes);
}

void LData::assign(const LEvent& v)
{
	setType(eDataType::EVENT);
	LEvent* e = (LEvent*)custom_data;
	*e = v;
}

void LData::assign(const char* str)
{
	int l = (int)(strlen(str) + 1); //plus one for the '\0' character
	setType(eDataType::STRING);
	if (l != bytes)
	{
		clear();
		custom_data = new uint8_t[l];
		bytes = l;
	}
	strcpy_s((char*)custom_data, l, str);
}

void LData::assign(const std::string& str)
{
	assign(str.c_str());
}

void LData::assign(void* pointer, int size)
{
	setType(eDataType::OBJECT);
	if (bytes != size)
	{
		clear();
		custom_data = (void*)new uint8_t[size];
		bytes = size;
	}
	if (pointer)
		memcpy(custom_data, pointer, bytes);
	else //allows to send null to just allocate space
		memset(custom_data, 0, bytes);
}

void LData::assign(const std::vector<LData*>& v)
{
	//arrays are converted to an array of data, not pointers of data
	clear();
	type = eDataType::ARRAY;
	LData* d = new LData[v.size()];
	for (unsigned int i = 0; i < v.size(); ++i)
		d[i] = *v[i];
	custom_data = (void*)d;
	bytes = (int)(sizeof(LData) * v.size());
}

std::vector<float> LData::getArrayOfFloat()
{
	std::vector<float> v;
	if (type != eDataType::OBJECT || !bytes)
		return v;
	v.resize(bytes / sizeof(float));
	memcpy(&v[0], custom_data, bytes);
	return v;
}

std::vector<LData*> LData::getArray()
{
	std::vector<LData*> r;
	if (type != eDataType::ARRAY)
		return r;
	LData* d = (LData*)custom_data;
	unsigned int num = bytes / sizeof(LData);
	r.resize(num);
	for (unsigned int i = 0; i < num; ++i)
		r[i] = d + i;
	return r;
}

std::string LData::getString()
{
	if (bytes == 0 || type != eDataType::STRING)
		return "";
	return std::string((const char*)custom_data); //up to the '\0'
}

LEvent LData::getEvent()
{
	LEvent e;
	if (type == eDataType::EVENT && bytes)
		e = *(const LEvent*)custom_data;
	return e;
}

void* LData::getPointer()
{
	return type == eDataType::POINTER ? pointer : nullptr;
}

cJSON* LData::getJSON()
{
	return type == eDataType::JSON_OBJECT ? (cJSON*)pointer : nullptr;
}

void* LData::getObject()
{
	return type == eDataType::OBJECT ? custom_data : nullptr;
}

LData& LData::operator = (const LData& v)
{
	if (this == &v)
		return *this;
	clear();
	type = v.type;
	vector4 = v.vector4; //the bigger one
	bytes = v.bytes;
	if (bytes && v.custom_data)
	{
		if (type == eDataType::ARRAY) //real copies, the elements may own memory
		{
			int num = bytes / sizeof(LData);
			LData* src = (LData*)v.custom_data;
			LData* d = new LData[num];
			for (int i = 0; i < num; ++i)
				d[i] = src[i];
			custom_data = d;
		}
		else
		{
			custom_data = new uint8_t[bytes];
			memcpy(custom_data, v.custom_data, bytes);
		}
	}
	return *this;
}

const char* LiteGraph::typeToString(eDataType type)
{
	switch (type)
	{
	case eDataType::NONE:		return "NONE";
	case eDataType::CUSTOM:		return "CUSTOM";
	case eDataType::ENUM:		return "ENUM";
	case eDataType::NUMBER:		return "NUMBER";
	case eDataType::STRING:		return "STRING";
	case eDataType::BOOL:		return "BOOL";
	case eDataType::VEC2:		return "VEC2";
	case eDataType::VEC3:		return "VEC3";
	case eDataType::VEC4:		return "VEC4";
	case eDataType::QUAT:		return "QUAT";
	case eDataType::MAT4:		return "MAT4";
	case eDataType::TRANS10:	return "TRANS10";
	case eDataType::ARRAY:		return "ARRAY";
	case eDataType::OBJECT:		return "OBJECT";
	case eDataType::POINTER:	return "POINTER";
	case eDataType::EVENT:		return "EVENT";
	case eDataType::JSON_OBJECT:return "JSON_OBJECT";
	default: return "*";
	}
}

// FILES AND JSON ***************************************************

bool LiteGraph::readFile(const std::string& filename, std::string& content)
{
	std::ifstream file(filename, std::ios::in | std::ios::binary);
	if (!file)
		return false;
	std::stringstream ss;
	ss << file.rdbuf();
	content = ss.str();
	return true;
}

bool LiteGraph::writeFile(const std::string& filename, const std::string& content)
{
	std::ofstream file(filename, std::ios::out | std::ios::binary | std::ios::trunc);
	if (!file)
		return false;
	file.write(content.c_str(), content.size());
	return file.good();
}

bool LiteGraph::readJSONBool(cJSON* obj, const char* name, bool default_value)
{
	cJSON* item = obj ? cJSON_GetObjectItem(obj, name) : nullptr;
	if (!item || !cJSON_IsBool(item))
		return default_value;
	return cJSON_IsTrue(item) != 0;
}

float LiteGraph::readJSONNumber(cJSON* obj, const char* name, float default_value)
{
	cJSON* item = obj ? cJSON_GetObjectItem(obj, name) : nullptr;
	if (!item || !cJSON_IsNumber(item))
		return default_value;
	return (float)item->valuedouble;
}

std::string LiteGraph::readJSONString(cJSON* obj, const char* name, const char* default_value)
{
	cJSON* item = obj ? cJSON_GetObjectItem(obj, name) : nullptr;
	if (!item || !cJSON_IsString(item))
		return default_value ? default_value : "";
	return item->valuestring;
}
