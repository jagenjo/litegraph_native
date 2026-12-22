#pragma once
/*	The types the graphs use, with no other dependency than the standard library and cJSON:
	vec2/vec3/vec4/mat4, LEvent, LData (the value that goes through a link) and some JSON and file helpers.
	If your project has its own math types, convert at the edges (LData::vector3.x...).
*/

#include <cstdint>
#include <cstring>
#include <cmath>
#include <string>
#include <vector>

#ifndef _MSC_VER //the "secure CRT" functions of MSVC, for other compilers
#include <cstdio>
inline int strcpy_s(char* dst, size_t dstsize, const char* src)
{
	if (!dst || !src || dstsize == 0)
		return 22; //EINVAL
	size_t n = strlen(src);
	if (n >= dstsize)
		n = dstsize - 1; //truncated
	memcpy(dst, src, n);
	dst[n] = '\0';
	return 0;
}
#define sscanf_s sscanf
#endif

struct cJSON;

namespace LiteGraph {

	// MATH ***************************************************

	struct vec2 {
		float x, y;
		vec2() : x(0), y(0) {}
		vec2(float x, float y) : x(x), y(y) {}
		void set(float x, float y) { this->x = x; this->y = y; }
		float length() const { return sqrtf(x * x + y * y); }
		void setMin(const vec2& v) { if (v.x < x) x = v.x; if (v.y < y) y = v.y; }
		void setMax(const vec2& v) { if (v.x > x) x = v.x; if (v.y > y) y = v.y; }
		vec2 operator + (const vec2& v) const { return vec2(x + v.x, y + v.y); }
		vec2 operator - (const vec2& v) const { return vec2(x - v.x, y - v.y); }
		vec2 operator - () const { return vec2(-x, -y); }
		vec2 operator * (float f) const { return vec2(x * f, y * f); }
		vec2 operator * (const vec2& v) const { return vec2(x * v.x, y * v.y); }
		vec2 operator / (float f) const { return vec2(x / f, y / f); }
		vec2& operator += (const vec2& v) { x += v.x; y += v.y; return *this; }
		vec2& operator -= (const vec2& v) { x -= v.x; y -= v.y; return *this; }
		vec2& operator *= (float f) { x *= f; y *= f; return *this; }
		bool operator == (const vec2& v) const { return x == v.x && y == v.y; }
		bool operator != (const vec2& v) const { return !(*this == v); }
	};

	struct vec3 {
		float x, y, z;
		vec3() : x(0), y(0), z(0) {}
		vec3(float x, float y, float z) : x(x), y(y), z(z) {}
		void set(float x, float y, float z) { this->x = x; this->y = y; this->z = z; }
		float length() const { return sqrtf(x * x + y * y + z * z); }
		vec3 operator + (const vec3& v) const { return vec3(x + v.x, y + v.y, z + v.z); }
		vec3 operator - (const vec3& v) const { return vec3(x - v.x, y - v.y, z - v.z); }
		vec3 operator * (float f) const { return vec3(x * f, y * f, z * f); }
		bool operator == (const vec3& v) const { return x == v.x && y == v.y && z == v.z; }
		bool operator != (const vec3& v) const { return !(*this == v); }
	};

	struct vec4 {
		float x, y, z, w;
		vec4() : x(0), y(0), z(0), w(0) {}
		vec4(float x, float y, float z, float w) : x(x), y(y), z(z), w(w) {}
		void set(float x, float y, float z, float w) { this->x = x; this->y = y; this->z = z; this->w = w; }
		bool operator == (const vec4& v) const { return x == v.x && y == v.y && z == v.z && w == v.w; }
	};

	typedef vec4 quat;

	struct mat4 {
		float m[16];
		mat4() { memset(m, 0, sizeof(m)); m[0] = m[5] = m[10] = m[15] = 1; }
	};

	inline float clamp(float v, float min_value, float max_value) { return v < min_value ? min_value : (v > max_value ? max_value : v); }

	// DATA ***************************************************

	enum eDataType {
		NONE,
		CUSTOM,
		ENUM,
		NUMBER,
		STRING,
		BOOL,
		VEC2,
		VEC3,
		VEC4,
		QUAT,
		MAT4,
		TRANS10,	//translation + rotation + scale, 10 floats
		ARRAY,		//array of LData, used to store an array of generic info
		OBJECT,		//generic object that must be stored inside WARNING: CANNOT CONTAIN POINTERS or VIRTUAL METHODS
		POINTER,	//pointer to something outside, it only stores the address
		EVENT,		//LEvent
		JSON_OBJECT,//a cJSON* (in pointer), not owned
		ANY
	};

	const char* typeToString(eDataType type);

	class LEvent;
	class LData;

#define LEVENT_SIZE 255

	//used when triggering events
	class LEvent {
	public:
		char type[LEVENT_SIZE];
		char data[LEVENT_SIZE];
		float num; //may be useful
		LEvent() { type[0] = 0; data[0] = 0; num = 0; }
		LEvent(const char* type) { setType(type);  data[0] = 0; num = 0; }
		LEvent(const char* type, const char* data) { setType(type); setData(data); num = 0; }
		void setType(const char* type) { strcpy_s(this->type, LEVENT_SIZE, type); }
		void setData(const char* data) { strcpy_s(this->data, LEVENT_SIZE, data); }
		void operator = (const LEvent& e) { setType(e.type); setData(e.data); num = e.num; }
	};

	//a value of any type: 32 bytes, plus the allocated ones of the types of variable size (strings, events, mat4...)
	class LData {
	public:
		eDataType type;

		//generic types (this ones cannot have pointers inside and must be lightweight)
		union {
			bool boolean;
			uint8_t enumeration;
			double number;
			vec2 vector2;
			vec3 vector3;
			vec4 vector4;
			quat quaternion;
			void* pointer; //to store generic stuff
		};

		//used to store large objects or objects with variable size
		int bytes; //allocated bytes
		void* custom_data; //generic pointer

		LData();
		LData(const LData& other);
		~LData();
		void clear();
		void setType(eDataType type);

		void assign(bool v) { setType(eDataType::BOOL); boolean = v; }
		void assign(int v) { setType(eDataType::NUMBER); number = v; }
		void assign(float v) { setType(eDataType::NUMBER); number = v; }
		void assign(double v) { setType(eDataType::NUMBER); number = v; }
		void assign(vec2 v) { setType(eDataType::VEC2); vector2 = v; }
		void assign(vec3 v) { setType(eDataType::VEC3); vector3 = v; }
		void assign(vec4 v) { setType(eDataType::VEC4); vector4 = v; }
		void assign(void* pointer) { setType(eDataType::POINTER); this->pointer = pointer; }
		void assignJSON(cJSON* json) { setType(eDataType::JSON_OBJECT); this->pointer = json; }

		void assign(mat4 v);
		void assign(const LEvent& v);
		void assign(const char* str);
		void assign(const std::string& str);

		//WARNING: ONLY FOR BASIC STRUCTS, NOT IF YOUR OBJECT CONTAINS POINTERS (NO std::string, std::vector NOR ANY CLASS WITH POINTERS): it does a memcpy
		void assign(void* pointer, int size);
		void assign(std::vector<float>& v) { assign(&v[0], (int)(sizeof(float) * v.size())); }
		template<class T> void assignObject(const T& obj) { assign((void*)&obj, sizeof(T)); }

		void assign(const std::vector<LData*>& v);

		LEvent getEvent();
		std::string getString();
		std::vector<LData*> getArray(); //array of generic data
		std::vector<float> getArrayOfFloat();
		void* getPointer(); //null if it is not a pointer
		cJSON* getJSON();	//null if it is not a JSON_OBJECT
		void* getObject();
		template<class T> T getObject(const T& v) //Used with custom types
		{
			T obj;
			if (type == eDataType::OBJECT && sizeof(T) == bytes)
				memcpy(&obj, custom_data, bytes);
			return obj;
		}

		LData& operator = (const LData& v);
		void operator = (const bool& v) { assign(v); }
		void operator = (const float& v) { assign(v); }
		void operator = (const std::string& v) { assign(v); }
		void operator = (const LEvent& v) { assign(v); }
	};

	// FILES AND JSON ***************************************************

	bool readFile(const std::string& filename, std::string& content);
	bool writeFile(const std::string& filename, const std::string& content);

	//a member of a JSON object, or the default if it is not there (or has another type)
	bool readJSONBool(cJSON* obj, const char* name, bool default_value);
	float readJSONNumber(cJSON* obj, const char* name, float default_value);
	std::string readJSONString(cJSON* obj, const char* name, const char* default_value);

}; //namespace LiteGraph
