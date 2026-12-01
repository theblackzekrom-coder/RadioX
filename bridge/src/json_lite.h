// Minimal JSON reader for the small documents used by Car Audio.

#pragma once

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace bridge::jsonlite {

struct Json {
    enum class Type { Null, Bool, Number, String, Array, Object };
    Type type = Type::Null;
    bool boolean = false;
    double number = 0;
    std::string text;
    std::vector<Json> items;
    std::map<std::string, Json> fields;

    const Json* get(const char* key) const {
        auto it = fields.find(key);
        return it == fields.end() ? nullptr : &it->second;
    }
};

// Strings may only escape quotes, backslashes and slashes; \u escapes and
// control escapes are rejected.
class JsonReader {
public:
    explicit JsonReader(std::string_view s) : s_(s) {}
    bool read_document(Json& out) {
        if (!read(out, 0)) return false;
        skip();
        return pos_ == s_.size();
    }

private:
    void skip() {
        while (pos_ < s_.size() && s_[pos_] && std::strchr(" \t\r\n", s_[pos_])) ++pos_;
    }
    bool eat(char c) {
        skip();
        if (pos_ >= s_.size() || s_[pos_] != c) return false;
        ++pos_;
        return true;
    }
    bool literal(std::string_view word) {
        if (s_.substr(pos_, word.size()) != word) return false;
        pos_ += word.size();
        return true;
    }
    bool string(std::string& out) {
        if (!eat('"')) return false;
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) return false;
                c = s_[pos_++];
                if (c != '"' && c != '\\' && c != '/') return false;
            }
            out.push_back(c);
        }
        return false;
    }
    bool read(Json& out, int depth) {
        if (depth > 8) return false;
        skip();
        if (pos_ >= s_.size()) return false;
        const char c = s_[pos_];
        if (c == '{') {
            ++pos_;
            out.type = Json::Type::Object;
            if (eat('}')) return true;
            do {
                std::string key;
                Json value;
                if (!string(key) || !eat(':') || !read(value, depth + 1)) return false;
                out.fields[std::move(key)] = std::move(value);
            } while (eat(','));
            return eat('}');
        }
        if (c == '[') {
            ++pos_;
            out.type = Json::Type::Array;
            if (eat(']')) return true;
            do {
                Json value;
                if (!read(value, depth + 1)) return false;
                out.items.push_back(std::move(value));
            } while (eat(','));
            return eat(']');
        }
        if (c == '"') {
            out.type = Json::Type::String;
            return string(out.text);
        }
        if (literal("true")) { out.type = Json::Type::Bool; out.boolean = true; return true; }
        if (literal("false")) { out.type = Json::Type::Bool; return true; }
        if (literal("null")) return true;
        const std::string rest(s_.substr(pos_, 32));
        char* end = nullptr;
        out.number = std::strtod(rest.c_str(), &end);
        if (end == rest.c_str() || !std::isfinite(out.number)) return false;
        out.type = Json::Type::Number;
        pos_ += static_cast<size_t>(end - rest.c_str());
        return true;
    }

    std::string_view s_;
    size_t pos_ = 0;
};

// Contents of a JSON string literal (without the quotes).
inline std::string escape(std::string_view value) {
    std::string out;
    out.reserve(value.size());
    for (const char c : value) {
        if (c == '"' || c == '\\') {
            out.push_back('\\');
            out.push_back(c);
        } else if (static_cast<unsigned char>(c) < 0x20) {
            char code[8];
            std::snprintf(code, sizeof(code), "\\u%04x", c);
            out += code;
        } else {
            out.push_back(c);
        }
    }
    return out;
}

}  // namespace bridge::jsonlite
