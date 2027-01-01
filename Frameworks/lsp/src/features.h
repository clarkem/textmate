#ifndef LSP_FEATURES_H_INCLUDED
#define LSP_FEATURES_H_INCLUDED

#include "diagnostics.h"
#include <string>
#include <vector>

namespace lsp
{
	// ==============
	// = Completion =
	// ==============

	struct completion_item_t
	{
		std::string label;
		std::string detail;
		std::string documentation;
		std::string insert_text;  // textEdit.newText, else insertText, else label
		std::string filter_text;  // filterText, else label
		std::string sort_text;    // sortText, else label
		int kind = 0;             // CompletionItemKind (1=Text, 2=Method, 3=Function, ...)
		bool is_snippet = false;  // insertTextFormat == 2; insert_text uses $1, ${2:foo} syntax
		bool has_edit_range = false;
		range_t edit_range;       // range replaced by insert_text (when has_edit_range)
	};

	struct completion_list_t
	{
		bool is_incomplete = false;
		std::vector<completion_item_t> items;
	};

	// ==========
	// = Hover  =
	// ==========

	struct hover_t
	{
		bool valid = false;
		bool is_markdown = false;
		std::string text;
		bool has_range = false;
		range_t range;
	};

	// ==============
	// = Navigation =
	// ==============

	struct location_t
	{
		std::string uri;
		range_t range;
	};

	// ====================
	// = Document Symbols =
	// ====================

	struct document_symbol_t
	{
		std::string name;
		std::string detail;
		int kind = 0;           // SymbolKind (1=File, 5=Class, 6=Method, 12=Function, ...)
		range_t range;          // full symbol range
		range_t selection_range;// name range (preferred for jumping)
		std::vector<document_symbol_t> children;
	};

	// ===================
	// = Semantic Tokens =
	// ===================

	struct semantic_token_t
	{
		int line = 0;           // zero-based line
		int start_char = 0;     // zero-based UTF-16 column
		int length = 0;         // length in UTF-16 code units
		std::string type;       // token type name from legend (e.g. "function", "type")
		int modifiers = 0;      // bitmask into legend.tokenModifiers
	};

	// Each parser takes the complete JSON-RPC response (as passed to a response callback).
	// An error response, malformed JSON or a null result yields an empty/invalid value.
	completion_list_t parse_completion_response (std::string const& response_json);
	hover_t parse_hover_response (std::string const& response_json);
	std::vector<location_t> parse_locations_response (std::string const& response_json); // definition, references
	std::vector<document_symbol_t> parse_document_symbols_response (std::string const& response_json);
	std::vector<semantic_token_t> parse_semantic_tokens_response (std::string const& response_json, std::vector<std::string> const& token_types);

	// Maps an LSP semantic token type name (e.g. "function", "type", "keyword") to a TextMate scope name.
	// Returns an empty string when the token type has no useful scope mapping.
	std::string scope_for_semantic_token_type (std::string const& token_type);

	// Whether a response carries a JSON-RPC "error" member.
	bool response_is_error (std::string const& response_json);
}

#endif
