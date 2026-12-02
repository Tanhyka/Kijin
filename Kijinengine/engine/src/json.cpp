// Kijin - Co Long Phuong engine. GPL-3.0.
#include "json.h"

#include <cstdlib>

namespace kijin {

namespace {

struct Parser {
    const std::string& t;
    size_t p = 0;
    explicit Parser(const std::string& text) : t(text) {}

    void ws() {
        while (p < t.size() && (t[p] == ' ' || t[p] == '\n' || t[p] == '\r' || t[p] == '\t')) ++p;
    }
    bool lit(const char* w) {
        size_t n = 0;
        while (w[n]) ++n;
        if (t.compare(p, n, w) != 0) return false;
        p += n;
        return true;
    }
    static void utf8(std::string& o, uint32_t cp) {
        if (cp < 0x80) o += char(cp);
        else if (cp < 0x800) { o += char(0xC0 | (cp >> 6)); o += char(0x80 | (cp & 63)); }
        else if (cp < 0x10000) { o += char(0xE0 | (cp >> 12)); o += char(0x80 | ((cp >> 6) & 63)); o += char(0x80 | (cp & 63)); }
        else { o += char(0xF0 | (cp >> 18)); o += char(0x80 | ((cp >> 12) & 63)); o += char(0x80 | ((cp >> 6) & 63)); o += char(0x80 | (cp & 63)); }
    }
    bool str(std::string& o) {
        if (p >= t.size() || t[p] != '"') return false;
        ++p;
        while (p < t.size() && t[p] != '"') {
            char c = t[p++];
            if (c != '\\') { o += c; continue; }
            if (p >= t.size()) return false;
            char e = t[p++];
            switch (e) {
                case '"': o += '"'; break;
                case '\\': o += '\\'; break;
                case '/': o += '/'; break;
                case 'b': o += '\b'; break;
                case 'f': o += '\f'; break;
                case 'n': o += '\n'; break;
                case 'r': o += '\r'; break;
                case 't': o += '\t'; break;
                case 'u': {
                    if (p + 4 > t.size()) return false;
                    uint32_t cp = uint32_t(std::strtoul(t.substr(p, 4).c_str(), nullptr, 16));
                    p += 4;
                    if (cp >= 0xD800 && cp < 0xDC00 && p + 6 <= t.size() && t[p] == '\\' && t[p + 1] == 'u') {
                        uint32_t lo = uint32_t(std::strtoul(t.substr(p + 2, 4).c_str(), nullptr, 16));
                        p += 6;
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    }
                    utf8(o, cp);
                    break;
                }
                default: return false;
            }
        }
        if (p >= t.size()) return false;
        ++p;
        return true;
    }
    bool value(Json& j, int depth) {
        if (depth > 64) return false;
        ws();
        if (p >= t.size()) return false;
        char c = t[p];
        if (c == '{') {
            j = Json::object();
            ++p;
            ws();
            if (p < t.size() && t[p] == '}') { ++p; return true; }
            while (true) {
                ws();
                std::string k;
                if (!str(k)) return false;
                ws();
                if (p >= t.size() || t[p] != ':') return false;
                ++p;
                Json v;
                if (!value(v, depth + 1)) return false;
                j.obj.emplace_back(std::move(k), std::move(v));
                ws();
                if (p < t.size() && t[p] == ',') { ++p; continue; }
                if (p < t.size() && t[p] == '}') { ++p; return true; }
                return false;
            }
        }
        if (c == '[') {
            j = Json::array();
            ++p;
            ws();
            if (p < t.size() && t[p] == ']') { ++p; return true; }
            while (true) {
                Json v;
                if (!value(v, depth + 1)) return false;
                j.arr.push_back(std::move(v));
                ws();
                if (p < t.size() && t[p] == ',') { ++p; continue; }
                if (p < t.size() && t[p] == ']') { ++p; return true; }
                return false;
            }
        }
        if (c == '"') { j = Json::string(""); return str(j.s); }
        if (lit("true")) { j = Json::boolean(true); return true; }
        if (lit("false")) { j = Json::boolean(false); return true; }
        if (lit("null")) { j = Json::null(); return true; }
        size_t start = p;
        if (t[p] == '-') ++p;
        while (p < t.size() && ((t[p] >= '0' && t[p] <= '9') || t[p] == '.' || t[p] == 'e' || t[p] == 'E' || t[p] == '+' || t[p] == '-')) ++p;
        if (p == start) return false;
        j = Json::integer(std::strtoll(t.substr(start, p - start).c_str(), nullptr, 10));
        return true;
    }
};

void dump(const Json& j, std::string& o) {
    switch (j.type) {
        case Json::Null: o += "null"; break;
        case Json::Bool: o += j.b ? "true" : "false"; break;
        case Json::Int: o += std::to_string(j.i); break;
        case Json::Str:
            o += '"';
            for (unsigned char c : j.s) {
                if (c == '"') o += "\\\"";
                else if (c == '\\') o += "\\\\";
                else if (c < 0x20) {
                    static const char* hx = "0123456789abcdef";
                    o += "\\u00";
                    o += hx[c >> 4];
                    o += hx[c & 15];
                } else o += char(c);
            }
            o += '"';
            break;
        case Json::Arr:
            o += '[';
            for (size_t k = 0; k < j.arr.size(); ++k) {
                if (k) o += ',';
                dump(j.arr[k], o);
            }
            o += ']';
            break;
        case Json::Obj:
            o += '{';
            for (size_t k = 0; k < j.obj.size(); ++k) {
                if (k) o += ',';
                Json key = Json::string(j.obj[k].first);
                dump(key, o);
                o += ':';
                dump(j.obj[k].second, o);
            }
            o += '}';
            break;
    }
}

const char* B64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";

}  // namespace

bool json_parse(const std::string& text, Json& out) {
    Parser ps(text);
    if (!ps.value(out, 0)) return false;
    ps.ws();
    return ps.p == text.size();
}

std::string json_dump(const Json& j) {
    std::string o;
    dump(j, o);
    return o;
}

std::string b64url_encode(const std::string& raw) {
    std::string o;
    size_t i = 0;
    for (; i + 2 < raw.size(); i += 3) {
        uint32_t v = (uint8_t(raw[i]) << 16) | (uint8_t(raw[i + 1]) << 8) | uint8_t(raw[i + 2]);
        o += B64[v >> 18]; o += B64[(v >> 12) & 63]; o += B64[(v >> 6) & 63]; o += B64[v & 63];
    }
    if (raw.size() - i == 1) {
        uint32_t v = uint8_t(raw[i]) << 16;
        o += B64[v >> 18]; o += B64[(v >> 12) & 63];
    } else if (raw.size() - i == 2) {
        uint32_t v = (uint8_t(raw[i]) << 16) | (uint8_t(raw[i + 1]) << 8);
        o += B64[v >> 18]; o += B64[(v >> 12) & 63]; o += B64[(v >> 6) & 63];
    }
    return o;
}

bool b64url_decode(const std::string& text, std::string& raw) {
    auto val = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '-' || c == '+') return 62;
        if (c == '_' || c == '/') return 63;
        return -1;
    };
    raw.clear();
    uint32_t acc = 0;
    int bits = 0;
    for (char c : text) {
        if (c == '=') break;
        int v = val(c);
        if (v < 0) return false;
        acc = (acc << 6) | uint32_t(v);
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            raw += char((acc >> bits) & 0xFF);
        }
    }
    return true;
}

}  // namespace kijin
