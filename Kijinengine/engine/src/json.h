// Kijin - Co Long Phuong engine. GPL-3.0.
// Minimal JSON value + parser/serializer and base64url, enough for clp-ep 1 payloads.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace kijin {

struct Json {
    enum Type { Null, Bool, Int, Str, Arr, Obj } type = Null;
    bool b = false;
    int64_t i = 0;
    std::string s;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    static Json null() { return Json(); }
    static Json boolean(bool v) { Json j; j.type = Bool; j.b = v; return j; }
    static Json integer(int64_t v) { Json j; j.type = Int; j.i = v; return j; }
    static Json string(std::string v) { Json j; j.type = Str; j.s = std::move(v); return j; }
    static Json array() { Json j; j.type = Arr; return j; }
    static Json object() { Json j; j.type = Obj; return j; }

    const Json* get(const std::string& k) const {
        for (auto& [name, v] : obj)
            if (name == k) return &v;
        return nullptr;
    }
    Json& set(const std::string& k, Json v) {
        obj.emplace_back(k, std::move(v));
        return *this;
    }
    Json& push(Json v) {
        arr.push_back(std::move(v));
        return *this;
    }
};

// Parses text; returns false on syntax error. Floats are truncated to integers.
bool json_parse(const std::string& text, Json& out);
std::string json_dump(const Json& j);  // compact, keys sorted as inserted

std::string b64url_encode(const std::string& raw);
bool b64url_decode(const std::string& text, std::string& raw);

}  // namespace kijin
