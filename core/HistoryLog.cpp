// RivaDisk - GPLv3 - see LICENSE

#include "core/HistoryLog.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <sstream>
#include <system_error>
#include <utility>

namespace rivadisk {
namespace {

std::string isoUtcNow() {
    const std::time_t now = std::time(nullptr);
    std::tm tm{};
#if defined(_WIN32)
    gmtime_s(&tm, &now);
#else
    gmtime_r(&now, &tm);
#endif
    char buffer[32] = {};
    std::strftime(buffer, sizeof(buffer), "%Y-%m-%dT%H:%M:%SZ", &tm);
    return buffer;
}

std::string jsonEscape(std::string_view text) {
    std::string escaped;
    escaped.reserve(text.size() + 8);
    for (const unsigned char ch : text) {
        switch (ch) {
            case '"': escaped += "\\\""; break;
            case '\\': escaped += "\\\\"; break;
            case '\b': escaped += "\\b"; break;
            case '\f': escaped += "\\f"; break;
            case '\n': escaped += "\\n"; break;
            case '\r': escaped += "\\r"; break;
            case '\t': escaped += "\\t"; break;
            default:
                if (ch < 0x20) {
                    char buffer[7] = {};
                    std::snprintf(buffer, sizeof(buffer), "\\u%04x", ch);
                    escaped += buffer;
                } else {
                    escaped.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return escaped;
}

std::string jsonString(std::string_view text) {
    return "\"" + jsonEscape(text) + "\"";
}

void appendUtf8(std::string& out, std::uint32_t codePoint) {
    if (codePoint <= 0x7fU) {
        out.push_back(static_cast<char>(codePoint));
    } else if (codePoint <= 0x7ffU) {
        out.push_back(static_cast<char>(0xc0U | (codePoint >> 6U)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3fU)));
    } else {
        out.push_back(static_cast<char>(0xe0U | (codePoint >> 12U)));
        out.push_back(static_cast<char>(0x80U | ((codePoint >> 6U) & 0x3fU)));
        out.push_back(static_cast<char>(0x80U | (codePoint & 0x3fU)));
    }
}

class JsonReader {
public:
    explicit JsonReader(std::string_view text) : m_text(text) {}

    [[nodiscard]] bool parseObjectStart() {
        skipSpace();
        return consume('{');
    }

    [[nodiscard]] bool atObjectEnd() {
        skipSpace();
        return peek() == '}';
    }

    [[nodiscard]] bool finishObject() {
        skipSpace();
        if (!consume('}')) return false;
        skipSpace();
        return m_pos == m_text.size();
    }

    [[nodiscard]] bool readKey(std::string& key) {
        skipSpace();
        if (!readString(key)) return false;
        skipSpace();
        return consume(':');
    }

    [[nodiscard]] bool readString(std::string& value) {
        skipSpace();
        if (!consume('"')) return false;
        value.clear();
        while (m_pos < m_text.size()) {
            const char ch = m_text[m_pos++];
            if (ch == '"') return true;
            if (ch != '\\') {
                value.push_back(ch);
                continue;
            }
            if (m_pos >= m_text.size()) return false;
            const char escaped = m_text[m_pos++];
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
                    if (m_pos + 4 > m_text.size()) return false;
                    std::uint32_t codePoint = 0;
                    for (int i = 0; i < 4; ++i) {
                        const char hex = m_text[m_pos++];
                        codePoint <<= 4U;
                        if (hex >= '0' && hex <= '9') {
                            codePoint += static_cast<std::uint32_t>(hex - '0');
                        } else if (hex >= 'a' && hex <= 'f') {
                            codePoint += static_cast<std::uint32_t>(hex - 'a' + 10);
                        } else if (hex >= 'A' && hex <= 'F') {
                            codePoint += static_cast<std::uint32_t>(hex - 'A' + 10);
                        } else {
                            return false;
                        }
                    }
                    appendUtf8(value, codePoint);
                    break;
                }
                default: return false;
            }
        }
        return false;
    }

    [[nodiscard]] bool readUInt(std::uint64_t& value) {
        skipSpace();
        if (m_pos >= m_text.size() || !std::isdigit(static_cast<unsigned char>(m_text[m_pos]))) {
            return false;
        }
        value = 0;
        while (m_pos < m_text.size() &&
               std::isdigit(static_cast<unsigned char>(m_text[m_pos]))) {
            value = value * 10U + static_cast<std::uint64_t>(m_text[m_pos] - '0');
            ++m_pos;
        }
        return true;
    }

    [[nodiscard]] bool readBool(bool& value) {
        skipSpace();
        if (m_text.substr(m_pos, 4) == "true") {
            value = true;
            m_pos += 4;
            return true;
        }
        if (m_text.substr(m_pos, 5) == "false") {
            value = false;
            m_pos += 5;
            return true;
        }
        return false;
    }

    [[nodiscard]] bool skipComma() {
        skipSpace();
        if (peek() == ',') {
            ++m_pos;
            return true;
        }
        return atObjectEnd();
    }

    [[nodiscard]] bool skipValue() {
        skipSpace();
        if (m_pos >= m_text.size()) return false;
        const char ch = peek();
        if (ch == '"') {
            std::string ignored;
            return readString(ignored);
        }
        if (ch == '{') return skipContainer('{', '}');
        if (ch == '[') return skipContainer('[', ']');
        if (m_text.substr(m_pos, 4) == "true" || m_text.substr(m_pos, 4) == "null") {
            m_pos += 4;
            return true;
        }
        if (m_text.substr(m_pos, 5) == "false") {
            m_pos += 5;
            return true;
        }
        const std::size_t start = m_pos;
        while (m_pos < m_text.size() && m_text[m_pos] != ',' && m_text[m_pos] != '}' &&
               m_text[m_pos] != ']') {
            ++m_pos;
        }
        return m_pos > start;
    }

private:
    [[nodiscard]] char peek() const { return m_pos < m_text.size() ? m_text[m_pos] : '\0'; }

    [[nodiscard]] bool consume(char expected) {
        if (peek() != expected) return false;
        ++m_pos;
        return true;
    }

    void skipSpace() {
        while (m_pos < m_text.size() &&
               std::isspace(static_cast<unsigned char>(m_text[m_pos]))) {
            ++m_pos;
        }
    }

    [[nodiscard]] bool skipContainer(char open, char close) {
        if (!consume(open)) return false;
        int depth = 1;
        bool inString = false;
        bool escaped = false;
        while (m_pos < m_text.size() && depth > 0) {
            const char ch = m_text[m_pos++];
            if (inString) {
                if (escaped) {
                    escaped = false;
                } else if (ch == '\\') {
                    escaped = true;
                } else if (ch == '"') {
                    inString = false;
                }
                continue;
            }
            if (ch == '"') {
                inString = true;
            } else if (ch == open) {
                ++depth;
            } else if (ch == close) {
                --depth;
            }
        }
        return depth == 0;
    }

    std::string_view m_text;
    std::size_t m_pos = 0;
};

bool parseEntry(std::string_view line, HistoryEntry& entry, std::string& error) {
    JsonReader reader(line);
    if (!reader.parseObjectStart()) {
        error = "expected JSON object";
        return false;
    }
    if (reader.atObjectEnd()) {
        if (!reader.finishObject()) {
            error = "trailing input after object";
            return false;
        }
        error = "empty history object";
        return false;
    }
    bool sawAction = false;
    while (true) {
        std::string key;
        if (!reader.readKey(key)) {
            error = "expected object key";
            return false;
        }
        if (key == "ts") {
            if (!reader.readString(entry.timestamp)) {
                error = "invalid timestamp";
                return false;
            }
        } else if (key == "action") {
            std::string action;
            if (!reader.readString(action)) {
                error = "invalid action";
                return false;
            }
            bool actionOk = false;
            entry.action = parseHistoryAction(action, &actionOk);
            if (!actionOk) {
                error = "unknown action";
                return false;
            }
            sawAction = true;
        } else if (key == "title") {
            if (!reader.readString(entry.title)) {
                error = "invalid title";
                return false;
            }
        } else if (key == "detail") {
            if (!reader.readString(entry.detail)) {
                error = "invalid detail";
                return false;
            }
        } else if (key == "path") {
            std::string path;
            if (!reader.readString(path)) {
                error = "invalid path";
                return false;
            }
            entry.path = std::filesystem::path(path);
        } else if (key == "bytes") {
            if (!reader.readUInt(entry.bytes)) {
                error = "invalid bytes";
                return false;
            }
        } else if (key == "files") {
            if (!reader.readUInt(entry.files)) {
                error = "invalid files";
                return false;
            }
        } else if (key == "ok") {
            if (!reader.readBool(entry.ok)) {
                error = "invalid ok";
                return false;
            }
        } else if (key == "dryRun") {
            if (!reader.readBool(entry.dryRun)) {
                error = "invalid dryRun";
                return false;
            }
        } else if (!reader.skipValue()) {
            error = "invalid value for " + key;
            return false;
        }
        if (reader.atObjectEnd()) break;
        if (!reader.skipComma()) {
            error = "expected comma";
            return false;
        }
    }
    if (!sawAction || entry.title.empty()) {
        error = "history entry needs action and title";
        return false;
    }
    if (!reader.finishObject()) {
        error = "trailing input after object";
        return false;
    }
    return true;
}

}  // namespace

std::string_view historyActionName(HistoryAction action) {
    switch (action) {
        case HistoryAction::Scan: return "scan";
        case HistoryAction::Cleanup: return "cleanup";
        case HistoryAction::Maintenance: return "maintenance";
    }
    return "scan";
}

HistoryAction parseHistoryAction(std::string_view text, bool* ok) {
    if (text == "scan") {
        if (ok != nullptr) *ok = true;
        return HistoryAction::Scan;
    }
    if (text == "cleanup") {
        if (ok != nullptr) *ok = true;
        return HistoryAction::Cleanup;
    }
    if (text == "maintenance") {
        if (ok != nullptr) *ok = true;
        return HistoryAction::Maintenance;
    }
    if (ok != nullptr) *ok = false;
    return HistoryAction::Scan;
}

std::string historyEntryToJson(const HistoryEntry& entry) {
    std::ostringstream out;
    out << "{\"ts\":" << jsonString(entry.timestamp) << ",\"action\":"
        << jsonString(historyActionName(entry.action)) << ",\"title\":" << jsonString(entry.title)
        << ",\"detail\":" << jsonString(entry.detail) << ",\"path\":"
        << jsonString(entry.path.string()) << ",\"bytes\":" << entry.bytes
        << ",\"files\":" << entry.files << ",\"ok\":" << (entry.ok ? "true" : "false")
        << ",\"dryRun\":" << (entry.dryRun ? "true" : "false") << '}';
    return out.str();
}

std::string historyToJsonLines(const std::vector<HistoryEntry>& entries) {
    std::string output;
    for (const HistoryEntry& entry : entries) {
        output += historyEntryToJson(entry);
        output.push_back('\n');
    }
    return output;
}

HistoryLoadResult historyFromJsonLines(std::string_view text) {
    HistoryLoadResult result;
    result.ok = true;
    std::size_t lineNumber = 0;
    std::size_t start = 0;
    while (start <= text.size()) {
        const std::size_t end = text.find('\n', start);
        std::string_view line = text.substr(start, end == std::string_view::npos
                                                       ? text.size() - start
                                                       : end - start);
        if (!line.empty() && line.back() == '\r') line.remove_suffix(1);
        ++lineNumber;
        if (!line.empty()) {
            HistoryEntry entry;
            std::string error;
            if (parseEntry(line, entry, error)) {
                result.entries.push_back(std::move(entry));
            } else {
                result.malformedLines = true;
                result.problems.push_back("line " + std::to_string(lineNumber) + ": " + error);
            }
        }
        if (end == std::string_view::npos) break;
        start = end + 1;
    }
    return result;
}

HistoryLog::HistoryLog(std::filesystem::path path) : m_path(std::move(path)) {}

bool HistoryLog::append(const HistoryEntry& entry, std::string* error) {
    if (m_path.empty()) {
        if (error != nullptr) *error = "history path is empty";
        return false;
    }
    std::error_code filesystemError;
    if (!m_path.parent_path().empty()) {
        std::filesystem::create_directories(m_path.parent_path(), filesystemError);
        if (filesystemError) {
            if (error != nullptr) *error = filesystemError.message();
            return false;
        }
    }
    HistoryEntry stored = entry;
    if (stored.timestamp.empty()) stored.timestamp = isoUtcNow();
    std::ofstream stream(m_path, std::ios::app);
    if (!stream) {
        if (error != nullptr) *error = "cannot open history log";
        return false;
    }
    stream << historyEntryToJson(stored) << '\n';
    if (!stream) {
        if (error != nullptr) *error = "cannot write history log";
        return false;
    }
    m_entries.push_back(std::move(stored));
    return true;
}

HistoryLoadResult HistoryLog::load() {
    HistoryLoadResult result;
    if (m_path.empty()) {
        result.error = "history path is empty";
        return result;
    }
    std::error_code error;
    if (!std::filesystem::exists(m_path, error)) {
        result.ok = true;
        m_entries.clear();
        return result;
    }
    if (error) {
        result.error = error.message();
        return result;
    }
    std::ifstream stream(m_path, std::ios::binary);
    if (!stream) {
        result.error = "cannot open history log";
        return result;
    }
    std::ostringstream contents;
    contents << stream.rdbuf();
    result = historyFromJsonLines(contents.str());
    if (result.ok) m_entries = result.entries;
    return result;
}

bool HistoryLog::clear(std::string* error) {
    std::error_code filesystemError;
    if (!m_path.empty()) {
        std::filesystem::remove(m_path, filesystemError);
        if (filesystemError) {
            if (error != nullptr) *error = filesystemError.message();
            return false;
        }
    }
    m_entries.clear();
    return true;
}

}  // namespace rivadisk
