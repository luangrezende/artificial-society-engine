#include "inference/native_text.hpp"

#include <format>
#include <vector>

namespace ase {

namespace {

using Json = nlohmann::ordered_json;

std::string literal(std::string_view s) {
    std::string out = "\"";
    for (char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default: out += c;
        }
    }
    return out + "\"";
}

// A JSON value written exactly as the model must emit it, as one GBNF literal.
std::string json_literal(const Json& v) { return literal(v.dump()); }

class Builder {
public:
    std::expected<std::string, std::string> value(const Json& s) {
        if (s.contains("const")) return json_literal(s["const"]);
        if (s.contains("enum")) {
            const auto& e = s["enum"];
            if (!e.is_array() || e.empty()) return std::unexpected("empty enum");
            std::string alt = "(";
            for (std::size_t i = 0; i < e.size(); ++i) alt += (i ? " | " : "") + json_literal(e[i]);
            return alt + ")";
        }
        if (s.contains("anyOf")) return any_of(s["anyOf"]);
        const std::string type = s.value("type", "");
        if (type == "object") return object(s);
        if (type == "string") {
            if (s.contains("maxLength")) return std::format("\"\\\"\" char{{0,{}}} \"\\\"\"", s["maxLength"].get<int>());
            return std::string("string");
        }
        if (type == "integer") {
            if (s.contains("minimum") && s.contains("maximum")) {
                const long long lo = s["minimum"].get<long long>(), hi = s["maximum"].get<long long>();
                if (hi < lo) return std::unexpected("empty integer range");
                if (hi - lo <= 64) {
                    std::string alt = "(";
                    for (long long v = lo; v <= hi; ++v) alt += (v > lo ? " | " : "") + literal(std::to_string(v));
                    return alt + ")";
                }
            }
            return std::string("integer");
        }
        if (type == "number") return std::string("number");
        if (type == "boolean") return std::string("boolean");
        if (type == "array") {
            auto item = s.contains("items") ? value(s["items"]) : std::expected<std::string, std::string>("value");
            if (!item) return item;
            const std::string r = rule(*item);
            return std::format("\"[\" ws ({0} (ws \",\" ws {0})*)? ws \"]\"", r);
        }
        return std::unexpected("unsupported schema: " + s.dump().substr(0, 80));
    }

    std::string finish(const std::string& root) {
        std::string g = "root ::= " + root + "\n";
        for (std::size_t i = 0; i < rules_.size(); ++i) g += std::format("r{} ::= {}\n", i, rules_[i]);
        g += "ws ::= | \" \" | \"\\n\" [ \\t]{0,20}\n"
             "char ::= [^\"\\\\\\x7F\\x00-\\x1F] | \"\\\\\" ([\"\\\\/bfnrt] | \"u\" [0-9a-fA-F]{4})\n"
             "string ::= \"\\\"\" char* \"\\\"\"\n"
             "integer ::= \"-\"? ([0-9] | [1-9] [0-9]{0,15})\n"
             "number ::= integer (\".\" [0-9]+)? ([eE] [-+]? [0-9]+)?\n"
             "boolean ::= \"true\" | \"false\"\n"
             "value ::= string | number | boolean | \"null\"\n";
        return g;
    }

private:
    std::string rule(const std::string& body) {
        rules_.push_back(body);
        return std::format("r{}", rules_.size() - 1);
    }

    std::expected<std::string, std::string> any_of(const Json& alts) {
        std::vector<std::string> ok;
        std::string last_error = "anyOf without alternatives";
        for (const auto& a : alts) {
            auto v = value(a);
            if (v) ok.push_back(rule(*v));
            else last_error = v.error();
        }
        if (ok.empty()) return std::unexpected(last_error);
        std::string alt = "(";
        for (std::size_t i = 0; i < ok.size(); ++i) alt += (i ? " | " : "") + ok[i];
        return alt + ")";
    }

    std::expected<std::string, std::string> object(const Json& s) {
        const Json props = s.value("properties", Json::object());
        const Json req = s.value("required", Json::array());
        auto required = [&](const std::string& k) {
            for (const auto& r : req)
                if (r == k) return true;
            return false;
        };
        std::string body = "\"{\" ws";
        bool first = true;
        for (const auto& [k, v] : props.items()) {
            if (!required(k)) continue;
            auto val = value(v);
            if (!val) return val;
            body += std::format("{} {} ws \":\" ws {}", first ? "" : " ws \",\" ws", json_literal(Json(k)), *val);
            first = false;
        }
        return body + " ws \"}\"";
    }

    std::vector<std::string> rules_;
};

}  // namespace

std::expected<std::string, std::string> json_schema_to_gbnf(const nlohmann::ordered_json& schema) {
    if (schema.is_null()) return std::string();
    Builder b;
    auto root = b.value(schema);
    if (!root) return std::unexpected(root.error());
    return b.finish(*root);
}

std::expected<ChatFormat, std::string> detect_chat_format(std::string_view t) {
    if (t.find("<|im_start|>") != std::string_view::npos) return ChatFormat::ChatMlNoThink;
    if (t.find("<|turn>") != std::string_view::npos) return ChatFormat::Gemma4;
    return std::unexpected("chat template not supported by the native backend; set inference.native_chat_format");
}

std::expected<ChatFormat, std::string> parse_chat_format(std::string_view name) {
    if (name == "chatml") return ChatFormat::ChatMlNoThink;
    if (name == "gemma4") return ChatFormat::Gemma4;
    return std::unexpected("inference.native_chat_format must be auto, chatml or gemma4");
}

std::string render_chat(ChatFormat format, std::string_view system, std::string_view user) {
    if (format == ChatFormat::Gemma4)
        return std::format("<|turn>system\n{}<turn|>\n<|turn>user\n{}<turn|>\n<|turn>model\n", system, user);
    return std::format("<|im_start|>system\n{}<|im_end|>\n<|im_start|>user\n{}<|im_end|>\n<|im_start|>assistant\n"
                       "<think>\n\n</think>\n\n",
                       system, user);
}

}  // namespace ase
