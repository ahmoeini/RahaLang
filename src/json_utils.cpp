#include "json_utils.hpp"

#include <cerrno>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <set>
#include <string>

namespace raha {

namespace {

class JsonParser {
public:
    explicit JsonParser(const std::string& text) : text_(text) {}

    bool parse(Value& out) {
        skipWhitespace();
        if (!parseValue(out, 0)) return false;
        skipWhitespace();
        if (pos_ != text_.size()) {
            error_ = "unexpected trailing characters after JSON value";
            return false;
        }
        return true;
    }

    const std::string& error() const { return error_; }

private:
    const std::string& text_;
    std::size_t pos_ = 0;
    std::string error_;

    bool fail(const std::string& message) {
        if (error_.empty()) {
            error_ = message + " at byte offset " + std::to_string(pos_);
        }
        return false;
    }

    void skipWhitespace() {
        while (pos_ < text_.size()) {
            char c = text_[pos_];
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                ++pos_;
            } else {
                break;
            }
        }
    }

    bool parseValue(Value& out, int depth) {
        if (depth > 256) return fail("JSON nesting is too deep");
        skipWhitespace();
        if (pos_ >= text_.size()) return fail("unexpected end of JSON input");
        char c = text_[pos_];
        if (c == '{') return parseObject(out, depth);
        if (c == '[') return parseArray(out, depth);
        if (c == '"') {
            std::string s;
            if (!parseString(s)) return false;
            out = Value(std::move(s));
            return true;
        }
        if (c == 't') return parseLiteral("true", Value(true), out);
        if (c == 'f') return parseLiteral("false", Value(false), out);
        if (c == 'n') return parseLiteral("null", Value(0LL), out);
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber(out);
        return fail(std::string("unexpected character '") + c + "' in JSON");
    }

    bool parseLiteral(const char* word, Value value, Value& out) {
        std::size_t len = std::char_traits<char>::length(word);
        if (text_.compare(pos_, len, word) != 0) {
            return fail(std::string("invalid JSON literal (expected '") + word + "')");
        }
        pos_ += len;
        out = std::move(value);
        return true;
    }

    static int hexDigit(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    bool parseHex4(unsigned& out) {
        if (pos_ + 4 > text_.size()) return fail("incomplete \\u escape in JSON string");
        unsigned value = 0;
        for (int i = 0; i < 4; ++i) {
            int d = hexDigit(text_[pos_ + static_cast<std::size_t>(i)]);
            if (d < 0) return fail("invalid \\u escape in JSON string");
            value = (value << 4) | static_cast<unsigned>(d);
        }
        pos_ += 4;
        out = value;
        return true;
    }

    static void appendUtf8(std::string& out, unsigned cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool parseString(std::string& out) {
        if (pos_ >= text_.size() || text_[pos_] != '"') return fail("expected JSON string");
        ++pos_;
        while (pos_ < text_.size()) {
            unsigned char c = static_cast<unsigned char>(text_[pos_++]);
            if (c == '"') return true;
            if (c < 0x20) return fail("unescaped control character in JSON string");
            if (c != '\\') {
                out.push_back(static_cast<char>(c));
                continue;
            }
            if (pos_ >= text_.size()) return fail("unterminated escape in JSON string");
            char esc = text_[pos_++];
            switch (esc) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    unsigned cp = 0;
                    if (!parseHex4(cp)) return false;
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (pos_ + 2 <= text_.size() && text_[pos_] == '\\' &&
                            text_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            unsigned low = 0;
                            if (!parseHex4(low)) return false;
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                            } else {
                                appendUtf8(out, cp);
                                cp = low;
                            }
                        }
                    } else if (cp >= 0xDC00 && cp <= 0xDFFF) {
                        return fail("unpaired low surrogate in JSON string");
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default:
                    return fail("invalid escape sequence in JSON string");
            }
        }
        return fail("unterminated JSON string");
    }

    bool parseNumber(Value& out) {
        std::size_t start = pos_;
        if (text_[pos_] == '-') ++pos_;
        if (pos_ >= text_.size()) return fail("invalid JSON number");
        if (text_[pos_] == '0') {
            ++pos_;
        } else if (text_[pos_] >= '1' && text_[pos_] <= '9') {
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        } else {
            return fail("invalid JSON number");
        }
        bool isFloat = false;
        if (pos_ < text_.size() && text_[pos_] == '.') {
            isFloat = true;
            ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return fail("invalid JSON number fractional part");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        }
        if (pos_ < text_.size() && (text_[pos_] == 'e' || text_[pos_] == 'E')) {
            isFloat = true;
            ++pos_;
            if (pos_ < text_.size() && (text_[pos_] == '+' || text_[pos_] == '-')) ++pos_;
            if (pos_ >= text_.size() || text_[pos_] < '0' || text_[pos_] > '9') {
                return fail("invalid JSON number exponent");
            }
            while (pos_ < text_.size() && text_[pos_] >= '0' && text_[pos_] <= '9') ++pos_;
        }
        std::string token = text_.substr(start, pos_ - start);
        if (!isFloat) {
            long long value = 0;
            const char* begin = token.data();
            const char* end = begin + token.size();
            auto res = std::from_chars(begin, end, value);
            if (res.ec == std::errc() && res.ptr == end) {
                out = Value(value);
                return true;
            }
        }
        errno = 0;
        char* endPtr = nullptr;
        double value = std::strtod(token.c_str(), &endPtr);
        if (endPtr != token.c_str() + token.size() || errno == ERANGE || !std::isfinite(value)) {
            return fail("JSON number is out of range");
        }
        out = Value(value);
        return true;
    }

    bool parseArray(Value& out, int depth) {
        ++pos_;
        std::vector<Value> elements;
        skipWhitespace();
        if (pos_ < text_.size() && text_[pos_] == ']') {
            ++pos_;
            out = Value(std::make_shared<ArrayValue>(std::move(elements)));
            return true;
        }
        while (true) {
            Value element;
            if (!parseValue(element, depth + 1)) return false;
            elements.push_back(std::move(element));
            skipWhitespace();
            if (pos_ >= text_.size()) return fail("unterminated JSON array");
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == ']') {
                ++pos_;
                out = Value(std::make_shared<ArrayValue>(std::move(elements)));
                return true;
            }
            return fail("expected ',' or ']' in JSON array");
        }
    }

    bool parseObject(Value& out, int depth) {
        ++pos_;
        auto map = std::make_shared<MapValue>();
        skipWhitespace();
        if (pos_ < text_.size() && text_[pos_] == '}') {
            ++pos_;
            out = Value(std::move(map));
            return true;
        }
        while (true) {
            skipWhitespace();
            std::string key;
            if (!parseString(key)) return false;
            skipWhitespace();
            if (pos_ >= text_.size() || text_[pos_] != ':') {
                return fail("expected ':' after JSON object key");
            }
            ++pos_;
            Value value;
            if (!parseValue(value, depth + 1)) return false;
            map->entries[std::move(key)] = std::move(value);
            skipWhitespace();
            if (pos_ >= text_.size()) return fail("unterminated JSON object");
            if (text_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (text_[pos_] == '}') {
                ++pos_;
                out = Value(std::move(map));
                return true;
            }
            return fail("expected ',' or '}' in JSON object");
        }
    }
};

void appendJsonString(const std::string& text, std::string& out) {
    out.push_back('"');
    static const char* hex = "0123456789abcdef";
    for (unsigned char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    out += "\\u00";
                    out.push_back(hex[(c >> 4) & 0x0f]);
                    out.push_back(hex[c & 0x0f]);
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
}

bool stringifyValue(const Value& value, std::string& out, std::string& error, int depth) {
    if (depth > 128) {
        error = "JSON value is nested too deeply or contains a cycle";
        return false;
    }
    if (value.isString()) {
        appendJsonString(value.asString(), out);
        return true;
    }
    if (value.isBool()) {
        out += value.asBool() ? "true" : "false";
        return true;
    }
    if (value.isInt()) {
        out += std::to_string(value.asInt());
        return true;
    }
    if (value.isUInt()) {
        out += std::to_string(value.asUInt());
        return true;
    }
    if (value.isFloat()) {
        double d = value.asFloat();
        if (!std::isfinite(d)) {
            error = "cannot encode non-finite float in JSON";
            return false;
        }
        char buf[64];
        auto res = std::to_chars(buf, buf + sizeof(buf), d);
        if (res.ec != std::errc()) {
            error = "failed to format float for JSON";
            return false;
        }
        out.append(buf, static_cast<std::size_t>(res.ptr - buf));
        return true;
    }
    if (value.isArray()) {
        const auto& arr = value.asArray();
        out.push_back('[');
        for (std::size_t i = 0; i < arr->elements.size(); ++i) {
            if (i) out.push_back(',');
            if (!stringifyValue(arr->elements[i], out, error, depth + 1)) return false;
        }
        out.push_back(']');
        return true;
    }
    if (value.isMap()) {
        const auto& map = value.asMap();
        out.push_back('{');
        bool first = true;
        for (const auto& entry : map->entries) {
            if (!first) out.push_back(',');
            first = false;
            appendJsonString(entry.first, out);
            out.push_back(':');
            if (!stringifyValue(entry.second, out, error, depth + 1)) return false;
        }
        out.push_back('}');
        return true;
    }
    error = std::string("cannot encode value of type ") + valueTypeName(value) + " as JSON";
    return false;
}

}  // namespace

bool jsonParseValue(const std::string& text, Value& out, std::string& error) {
    JsonParser parser(text);
    if (!parser.parse(out)) {
        error = parser.error().empty() ? "invalid JSON" : parser.error();
        return false;
    }
    return true;
}

bool jsonStringifyValue(const Value& value, std::string& out, std::string& error) {
    out.clear();
    return stringifyValue(value, out, error, 0);
}

}  // namespace raha
