#pragma once

#include <expected>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace ase {

// GBNF for the JSON-schema subset the engine emits: anyOf, objects (properties in schema order, required ones
// only), const, enum, string (maxLength), integer (minimum/maximum), number, boolean, array. A variant with an
// empty enum can never be produced and is dropped. Null schema → empty grammar (unconstrained).
std::expected<std::string, std::string> json_schema_to_gbnf(const nlohmann::ordered_json& schema);

enum class ChatFormat { ChatMlNoThink, Gemma4 };

// Picks the format from a GGUF chat template; fails when the family is not one rendered here.
std::expected<ChatFormat, std::string> detect_chat_format(std::string_view model_template);
std::expected<ChatFormat, std::string> parse_chat_format(std::string_view name);

// The text llama-server's template produces for one system + one user turn with thinking disabled.
std::string render_chat(ChatFormat format, std::string_view system, std::string_view user);

}  // namespace ase
