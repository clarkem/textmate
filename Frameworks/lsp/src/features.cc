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
}
