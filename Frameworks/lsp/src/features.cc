#include "features.h"
#include "json.h"

namespace lsp
{
	namespace
	{
		range_t parse_range (json::value_t const& v)
		{
			range_t r;
			r.start.line      = v["start"]["line"].integer();
			r.start.character = v["start"]["character"].integer();
			r.end.line        = v["end"]["line"].integer();
			r.end.character   = v["end"]["character"].integer();
			return r;
		}

		// string | MarkupContent { kind, value } | MarkedString { language, value }
		std::string flatten_text (json::value_t const& v, bool* is_markdown = nullptr)
		{
			if(v.is_string())
				return v.string;

			if(v.is_object())
			{
				if(is_markdown && v["kind"].str() == "markdown")
					*is_markdown = true;

				if(v.has("language")) // MarkedString: fenced code block
				{
					if(is_markdown)
						*is_markdown = true;
					return "```" + v["language"].str() + "\n" + v["value"].str() + "\n```";
				}
				return v["value"].str();
			}

			if(v.is_array())
			{
				std::string out;
				for(auto const& item : v.array)
				{
					std::string part = flatten_text(item, is_markdown);
					if(part.empty())
						continue;
					if(!out.empty())
						out += "\n\n";
					out += part;
				}
				return out;
			}
			return "";
		}

		bool parse_response (std::string const& response_json, json::value_t& root)
		{
			return json::parse(response_json, root) && !root.has("error");
		}

		completion_item_t parse_item (json::value_t const& v)
		{
			completion_item_t item;
			item.label         = v["label"].str();
			item.detail        = v["detail"].str();
			item.documentation = flatten_text(v["documentation"]);
			item.kind          = v["kind"].integer();
			item.is_snippet    = v["insertTextFormat"].integer(1) == 2;

			item.insert_text = item.label;
			if(v["insertText"].is_string())
				item.insert_text = v["insertText"].string;

			json::value_t const& edit = v["textEdit"];
			if(edit.is_object())
			{
				item.insert_text = edit["newText"].str(item.insert_text);
				// TextEdit has "range"; InsertReplaceEdit has "insert" and "replace".
				json::value_t const& range = edit.has("range") ? edit["range"] : edit["insert"];
				if(range.is_object())
				{
					item.has_edit_range = true;
					item.edit_range = parse_range(range);
				}
			}

			item.filter_text = v["filterText"].str(item.label);
			item.sort_text   = v["sortText"].str(item.label);
			return item;
		}

		bool parse_location (json::value_t const& v, location_t& out)
		{
			if(v.has("targetUri")) // LocationLink
			{
				out.uri   = v["targetUri"].str();
				out.range = parse_range(v.has("targetSelectionRange") ? v["targetSelectionRange"] : v["targetRange"]);
				return !out.uri.empty();
			}
			out.uri   = v["uri"].str();
			out.range = parse_range(v["range"]);
			return !out.uri.empty();
		}
	}

	bool response_is_error (std::string const& response_json)
	{
		json::value_t root;
		return !json::parse(response_json, root) || root.has("error");
	}

	completion_list_t parse_completion_response (std::string const& response_json)
	{
		completion_list_t list;
		json::value_t root;
		if(!parse_response(response_json, root))
			return list;

		json::value_t const& result = root["result"];
		json::value_t const* items = &result;
		if(result.is_object())
		{
			list.is_incomplete = result["isIncomplete"].flag();
			items = &result["items"];
		}

		for(auto const& v : items->array)
			list.items.push_back(parse_item(v));
		return list;
	}

	hover_t parse_hover_response (std::string const& response_json)
	{
		hover_t hover;
		json::value_t root;
		if(!parse_response(response_json, root) || !root["result"].is_object())
			return hover;

		json::value_t const& result = root["result"];
		hover.text = flatten_text(result["contents"], &hover.is_markdown);
		hover.valid = !hover.text.empty();
		if(result["range"].is_object())
		{
			hover.has_range = true;
			hover.range = parse_range(result["range"]);
		}
		return hover;
	}

	std::vector<location_t> parse_locations_response (std::string const& response_json)
	{
		std::vector<location_t> out;
		json::value_t root;
		if(!parse_response(response_json, root))
			return out;

		json::value_t const& result = root["result"];
		location_t loc;
		if(result.is_object())
		{
			if(parse_location(result, loc))
				out.push_back(loc);
		}
		else if(result.is_array())
		{
			for(auto const& v : result.array)
			{
				if(parse_location(v, loc))
					out.push_back(loc);
			}
		}
		return out;
	}

	namespace
	{
		bool parse_document_symbol (json::value_t const& v, document_symbol_t& out)
		{
			if(!v.is_object())
				return false;

			out = document_symbol_t{};
			out.name = v["name"].str();
			if(out.name.empty())
				return false;

			out.detail = v["detail"].str();
			out.kind   = v["kind"].integer();

			if(v.has("selectionRange") || v.has("range")) // DocumentSymbol (hierarchical)
			{
				out.range           = parse_range(v["range"]);
				out.selection_range = v.has("selectionRange") ? parse_range(v["selectionRange"]) : out.range;
				for(auto const& child : v["children"].array)
				{
					document_symbol_t parsed_child;
					if(parse_document_symbol(child, parsed_child))
						out.children.push_back(std::move(parsed_child));
				}
			}
			else if(v.has("location")) // SymbolInformation (flat)
			{
				out.range           = parse_range(v["location"]["range"]);
				out.selection_range = out.range;
			}
			return true;
		}
	}

	std::vector<document_symbol_t> parse_document_symbols_response (std::string const& response_json)
	{
		std::vector<document_symbol_t> out;
		json::value_t root;
		if(!parse_response(response_json, root) || !root["result"].is_array())
			return out;

		for(auto const& v : root["result"].array)
		{
			document_symbol_t sym;
			if(parse_document_symbol(v, sym))
				out.push_back(std::move(sym));
		}
		return out;
	}

	std::vector<semantic_token_t> parse_semantic_tokens_response (std::string const& response_json, std::vector<std::string> const& token_types)
	{
		std::vector<semantic_token_t> out;
		json::value_t root;
		if(!parse_response(response_json, root) || !root["result"].is_object())
			return out;

		auto const& data = root["result"]["data"].array;
		out.reserve(data.size() / 5);

		int line = 0, start_char = 0;
		for(size_t i = 0; i + 4 < data.size(); i += 5)
		{
			int const delta_line  = data[i].integer();
			int const delta_start = data[i + 1].integer();
			int const length      = data[i + 2].integer();
			int const type_index  = data[i + 3].integer();
			int const modifiers   = data[i + 4].integer();

			if(delta_line < 0 || delta_start < 0 || length <= 0)
				continue;

			line       += delta_line;
			start_char  = (delta_line == 0) ? (start_char + delta_start) : delta_start;

			if(type_index < 0 || static_cast<size_t>(type_index) >= token_types.size())
				continue;

			semantic_token_t tok;
			tok.line       = line;
			tok.start_char = start_char;
			tok.length     = length;
			tok.type       = token_types[static_cast<size_t>(type_index)];
			tok.modifiers  = modifiers;
			out.push_back(std::move(tok));
		}
		return out;
	}

	std::string scope_for_semantic_token_type (std::string const& token_type)
	{
		static std::pair<char const*, char const*> const mapping[] = {
			{ "namespace",     "entity.name.namespace" },
			{ "type",          "entity.name.type" },
			{ "class",         "entity.name.type.class" },
			{ "enum",          "entity.name.type.enum" },
			{ "interface",     "entity.name.type.interface" },
			{ "struct",        "entity.name.type.struct" },
			{ "typeParameter", "entity.name.type.parameter" },
			{ "parameter",     "variable.parameter" },
			{ "variable",      "variable.other" },
			{ "property",      "variable.other.property" },
			{ "enumMember",    "constant.other.enum" },
			{ "function",      "entity.name.function" },
			{ "method",        "entity.name.function.method" },
			{ "macro",         "entity.name.function.preprocessor" },
			{ "keyword",       "keyword" },
			{ "comment",       "comment" },
			{ "string",        "string" },
			{ "number",        "constant.numeric" },
			{ "regexp",        "string.regexp" },
			{ "operator",      "keyword.operator" },
		};

		for(auto const& pair : mapping)
		{
			if(token_type == pair.first)
				return pair.second;
		}
		return "";
	}
}
