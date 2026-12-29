#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <map>
#include <variant>
#include <vector>

namespace raha {

enum class DeclaredTypeKind { Int, UnsignedInt, Float, Bool, Array, Map, Ptr, Handle, String, Function };

inline const char* declaredTypeName(DeclaredTypeKind kind) {
    switch (kind) {
        case DeclaredTypeKind::Int: return "int";
        case DeclaredTypeKind::UnsignedInt: return "unsigned int";
        case DeclaredTypeKind::Float: return "float";
        case DeclaredTypeKind::Bool: return "bool";
        case DeclaredTypeKind::Array: return "array";
        case DeclaredTypeKind::Map: return "map";
        case DeclaredTypeKind::Ptr: return "ptr";
        case DeclaredTypeKind::Handle: return "Handle";
        case DeclaredTypeKind::String: return "string";
        case DeclaredTypeKind::Function: return "func";
    }
    return "?";
}

struct Param {
    std::string name;
    bool hasType = false;
    bool fixed = false;
    DeclaredTypeKind type = DeclaredTypeKind::Int;
    int pointerDepth = 0;
    int line = 0;
    int col = 0;
    int slot = -1;
};


enum class StaticTypeKind { Unknown, Void, Int, UnsignedInt, Float, Bool, Array, Map, Ptr, Handle, String, Function };

inline const char* staticTypeName(StaticTypeKind kind) {
    switch (kind) {
        case StaticTypeKind::Unknown: return "unknown";
        case StaticTypeKind::Void: return "void";
        case StaticTypeKind::Int: return "int";
        case StaticTypeKind::UnsignedInt: return "unsigned int";
        case StaticTypeKind::Float: return "float";
        case StaticTypeKind::Bool: return "bool";
        case StaticTypeKind::Array: return "array";
        case StaticTypeKind::Map: return "map";
        case StaticTypeKind::Ptr: return "ptr";
        case StaticTypeKind::Handle: return "handle";
        case StaticTypeKind::String: return "string";
        case StaticTypeKind::Function: return "function";
    }
    return "?";
}

struct StaticType {
    StaticTypeKind kind = StaticTypeKind::Unknown;
};

inline StaticType unknownType() { return StaticType{StaticTypeKind::Unknown}; }
inline StaticType typeOf(StaticTypeKind k) { return StaticType{k}; }
inline bool isIntegerType(const StaticType& t) {
    return t.kind == StaticTypeKind::Int || t.kind == StaticTypeKind::UnsignedInt;
}
inline bool isNumericType(const StaticType& t) {
    return t.kind == StaticTypeKind::Int || t.kind == StaticTypeKind::UnsignedInt ||
           t.kind == StaticTypeKind::Float;
}
inline bool isUnknownType(const StaticType& t) { return t.kind == StaticTypeKind::Unknown; }

struct ArrayValue;
struct MapValue;
struct FunctionDef;

struct FunctionValue {
    std::shared_ptr<FunctionDef> def;
};

struct PointerValue {
    std::uint64_t id = 0;
    std::uint64_t generation = 0;
};

struct HandleValue {
    std::uint64_t id = 0;
};

struct Value {
    using ArrayPtr = std::shared_ptr<ArrayValue>;
    using MapPtr = std::shared_ptr<MapValue>;
    using Storage = std::variant<long long, unsigned long long, double, bool, ArrayPtr, MapPtr,
                                 FunctionValue, PointerValue, HandleValue, std::string>;

    Storage data;

    Value() : data(0LL) {}
    explicit Value(long long v) : data(v) {}
    explicit Value(unsigned long long v) : data(v) {}
    explicit Value(double v) : data(v) {}
    explicit Value(bool v) : data(v) {}
    explicit Value(ArrayPtr v) : data(std::move(v)) {}
    explicit Value(MapPtr v) : data(std::move(v)) {}
    explicit Value(FunctionValue v) : data(std::move(v)) {}
    explicit Value(PointerValue v) : data(v) {}
    explicit Value(HandleValue v) : data(v) {}
    explicit Value(std::string v) : data(std::move(v)) {}

    bool isInt() const { return std::holds_alternative<long long>(data); }
    bool isUInt() const { return std::holds_alternative<unsigned long long>(data); }
    bool isFloat() const { return std::holds_alternative<double>(data); }
    bool isBool() const { return std::holds_alternative<bool>(data); }
    bool isArray() const { return std::holds_alternative<ArrayPtr>(data); }
    bool isMap() const { return std::holds_alternative<MapPtr>(data); }
    bool isFunction() const { return std::holds_alternative<FunctionValue>(data); }
    bool isPtr() const { return std::holds_alternative<PointerValue>(data); }
    bool isHandle() const { return std::holds_alternative<HandleValue>(data); }
    bool isString() const { return std::holds_alternative<std::string>(data); }
    bool isInteger() const { return isInt() || isUInt(); }

    long long asInt() const { return std::get<long long>(data); }
    unsigned long long asUInt() const { return std::get<unsigned long long>(data); }
    double asFloat() const { return std::get<double>(data); }
    bool asBool() const { return std::get<bool>(data); }
    const ArrayPtr& asArray() const { return std::get<ArrayPtr>(data); }
    const MapPtr& asMap() const { return std::get<MapPtr>(data); }
    const FunctionValue& asFunction() const { return std::get<FunctionValue>(data); }
    const PointerValue& asPtr() const { return std::get<PointerValue>(data); }
    const HandleValue& asHandle() const { return std::get<HandleValue>(data); }
    const std::string& asString() const { return std::get<std::string>(data); }
};

struct ArrayValue {
    std::vector<Value> elements;
    explicit ArrayValue(std::vector<Value> elems) : elements(std::move(elems)) {}
};

struct MapValue {
    std::map<std::string, Value> entries;
};

inline const char* valueTypeName(const Value& value) {
    if (value.isInt()) return "int";
    if (value.isUInt()) return "unsigned int";
    if (value.isFloat()) return "float";
    if (value.isBool()) return "bool";
    if (value.isArray()) return "array";
    if (value.isMap()) return "map";
    if (value.isFunction()) return "function";
    if (value.isPtr()) return "ptr";
    if (value.isHandle()) return "handle";
    if (value.isString()) return "string";
    return "?";
}

}
