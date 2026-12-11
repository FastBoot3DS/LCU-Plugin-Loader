#include "PluginManifest.h"

#include <cctype>
#include <fstream>
#include <iterator>
#include <map>

namespace PluginLoader {
namespace Internal {
namespace {

void AppendUtf8(std::string& output, unsigned int codePoint) {
    if (codePoint <= 0x7F) {
        output.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7FF) {
        output.push_back(static_cast<char>(0xC0 | (codePoint >> 6)));
        output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else if (codePoint <= 0xFFFF) {
        output.push_back(static_cast<char>(0xE0 | (codePoint >> 12)));
        output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    } else {
        output.push_back(static_cast<char>(0xF0 | (codePoint >> 18)));
        output.push_back(static_cast<char>(0x80 | ((codePoint >> 12) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | ((codePoint >> 6) & 0x3F)));
        output.push_back(static_cast<char>(0x80 | (codePoint & 0x3F)));
    }
}

class FlatJsonObjectParser {
public:
    explicit FlatJsonObjectParser(const std::string& input) : input_(input), position_(0) {}

    bool Parse(std::map<std::string, std::string>& values, std::string& error) {
        SkipWhitespace();
        if (!Consume('{')) return Fail(error, "expected '{'");
        SkipWhitespace();
        if (Consume('}')) return Finish(error);

        while (true) {
            std::string key;
            std::string value;
            if (!ParseString(key, error)) return false;
            SkipWhitespace();
            if (!Consume(':')) return Fail(error, "expected ':'");
            SkipWhitespace();
            if (!ParseString(value, error)) return false;
            if (!values.insert(std::make_pair(key, value)).second) {
                return Fail(error, "duplicate property '" + key + "'");
            }
            SkipWhitespace();
            if (Consume('}')) return Finish(error);
            if (!Consume(',')) return Fail(error, "expected ',' or '}'");
            SkipWhitespace();
        }
    }

private:
    bool ParseString(std::string& value, std::string& error) {
        if (!Consume('"')) return Fail(error, "expected a string");
        while (position_ < input_.size()) {
            const unsigned char current = static_cast<unsigned char>(input_[position_++]);
            if (current == '"') return true;
            if (current < 0x20) return Fail(error, "unescaped control character");
            if (current != '\\') {
                value.push_back(static_cast<char>(current));
                continue;
            }

            if (position_ >= input_.size()) return Fail(error, "incomplete escape");
            const char escaped = input_[position_++];
            switch (escaped) {
            case '"': value.push_back('"'); break;
            case '\\': value.push_back('\\'); break;
            case '/': value.push_back('/'); break;
            case 'b': value.push_back('\b'); break;
            case 'f': value.push_back('\f'); break;
            case 'n': value.push_back('\n'); break;
            case 'r': value.push_back('\r'); break;
            case 't': value.push_back('\t'); break;
            case 'u': {
                unsigned int codePoint = 0;
                if (!ParseHexCodePoint(codePoint, error)) return false;
                if (codePoint >= 0xD800 && codePoint <= 0xDBFF) {
                    if (position_ + 2 > input_.size() ||
                        input_[position_] != '\\' || input_[position_ + 1] != 'u') {
                        return Fail(error, "unpaired high surrogate");
                    }
                    position_ += 2;
                    unsigned int lowSurrogate = 0;
                    if (!ParseHexCodePoint(lowSurrogate, error)) return false;
                    if (lowSurrogate < 0xDC00 || lowSurrogate > 0xDFFF) {
                        return Fail(error, "invalid low surrogate");
                    }
                    codePoint = 0x10000 + ((codePoint - 0xD800) << 10) +
                        (lowSurrogate - 0xDC00);
                } else if (codePoint >= 0xDC00 && codePoint <= 0xDFFF) {
                    return Fail(error, "unpaired low surrogate");
                }
                AppendUtf8(value, codePoint);
                break;
            }
            default:
                return Fail(error, "invalid escape sequence");
            }
        }
        return Fail(error, "unterminated string");
    }

    bool ParseHexCodePoint(unsigned int& codePoint, std::string& error) {
        if (position_ + 4 > input_.size()) return Fail(error, "incomplete unicode escape");
        codePoint = 0;
        for (int i = 0; i < 4; ++i) {
            const char digit = input_[position_++];
            codePoint <<= 4;
            if (digit >= '0' && digit <= '9') codePoint |= digit - '0';
            else if (digit >= 'a' && digit <= 'f') codePoint |= digit - 'a' + 10;
            else if (digit >= 'A' && digit <= 'F') codePoint |= digit - 'A' + 10;
            else return Fail(error, "invalid unicode escape");
        }
        return true;
    }

    bool Finish(std::string& error) {
        SkipWhitespace();
        return position_ == input_.size() || Fail(error, "unexpected trailing data");
    }

    void SkipWhitespace() {
        while (position_ < input_.size() &&
               (input_[position_] == ' ' || input_[position_] == '\t' ||
                input_[position_] == '\r' || input_[position_] == '\n')) {
            ++position_;
        }
    }

    bool Consume(char expected) {
        if (position_ >= input_.size() || input_[position_] != expected) return false;
        ++position_;
        return true;
    }

    bool Fail(std::string& error, const std::string& message) {
        error = message;
        return false;
    }

    const std::string& input_;
    size_t position_;
};

bool IsValidPluginId(const std::string& id) {
    if (id.empty() ||
        !((id[0] >= 'a' && id[0] <= 'z') || (id[0] >= '0' && id[0] <= '9'))) {
        return false;
    }
    for (size_t i = 0; i < id.size(); ++i) {
        const char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == '-' || c == '_')) {
            return false;
        }
    }
    return true;
}

bool HasHttpUrlScheme(const std::string& url) {
    return (url.compare(0, 7, "http://") == 0 && url.size() > 7) ||
        (url.compare(0, 8, "https://") == 0 && url.size() > 8);
}

} // namespace

bool EndsWithIgnoreCase(const std::string& str, const std::string& suffix) {
    if (str.length() < suffix.length()) return false;
    const size_t offset = str.length() - suffix.length();
    for (size_t i = 0; i < suffix.length(); ++i) {
        if (std::tolower(static_cast<unsigned char>(str[offset + i])) !=
            std::tolower(static_cast<unsigned char>(suffix[i]))) {
            return false;
        }
    }
    return true;
}

bool ReadPluginManifest(
    const std::string& manifestPath,
    PluginManifest& manifest,
    std::string& error)
{
    std::ifstream file(manifestPath.c_str(), std::ios::binary);
    if (!file) {
        error = "could not open plugin.json";
        return false;
    }
    file.seekg(0, std::ios::end);
    const std::streamoff length = file.tellg();
    if (length < 0 || length > 64 * 1024) {
        error = "plugin.json is larger than 64 KiB or could not be read";
        return false;
    }
    file.seekg(0, std::ios::beg);
    std::string contents(
        (std::istreambuf_iterator<char>(file)),
        std::istreambuf_iterator<char>());
    if (contents.size() >= 3 &&
        static_cast<unsigned char>(contents[0]) == 0xEF &&
        static_cast<unsigned char>(contents[1]) == 0xBB &&
        static_cast<unsigned char>(contents[2]) == 0xBF) {
        contents.erase(0, 3);
    }

    std::map<std::string, std::string> values;
    FlatJsonObjectParser parser(contents);
    if (!parser.Parse(values, error)) return false;

    const char* requiredProperties[] = {
        "schemaVersion", "id", "name", "version", "author", "entryDll"
    };
    for (size_t i = 0; i < sizeof(requiredProperties) / sizeof(requiredProperties[0]); ++i) {
        if (values.find(requiredProperties[i]) == values.end() ||
            values[requiredProperties[i]].empty()) {
            error = std::string("missing or empty property '") + requiredProperties[i] + "'";
            return false;
        }
    }
    if (values["schemaVersion"] != "1") {
        error = "unsupported schemaVersion (expected \"1\")";
        return false;
    }
    if (!IsValidPluginId(values["id"])) {
        error = "id must contain lowercase letters, digits, '-' or '_' and start with a letter or digit";
        return false;
    }
    if (values["entryDll"].find_first_of("\\/:") != std::string::npos ||
        values["entryDll"] == "." || values["entryDll"] == ".." ||
        values["entryDll"][0] == '_' ||
        !EndsWithIgnoreCase(values["entryDll"], ".dll")) {
        error = "entryDll must be an enabled DLL filename in the plugin folder";
        return false;
    }
    const char* urlProperties[] = { "repository" };
    for (size_t i = 0; i < sizeof(urlProperties) / sizeof(urlProperties[0]); ++i) {
        const std::map<std::string, std::string>::const_iterator url = values.find(urlProperties[i]);
        if (url != values.end() && !url->second.empty() && !HasHttpUrlScheme(url->second)) {
            error = std::string("'") + urlProperties[i] + "' must use http:// or https://";
            return false;
        }
    }

    manifest.id = values["id"];
    manifest.name = values["name"];
    manifest.version = values["version"];
    manifest.author = values["author"];
    manifest.description = values["description"];
    manifest.repository = values["repository"];
    manifest.entryDll = values["entryDll"];
    return true;
}

} // namespace Internal
} // namespace PluginLoader
