#include <lsp/json.h>

void test_parse_scalars_and_containers ()
{
	lsp::json::value_t v;
	OAK_ASSERT(lsp::json::parse("{\"a\":1,\"b\":[true,null,\"x\"],\"c\":{\"d\":-2.5e1}}", v));
	OAK_ASSERT_EQ(v["a"].integer(), 1);
	OAK_ASSERT_EQ(v["b"].size(), 3);
	OAK_ASSERT(v["b"][0].flag());
	OAK_ASSERT(v["b"][1].is_null());
	OAK_ASSERT_EQ(v["b"][2].str(), "x");
	OAK_ASSERT_EQ(v["c"]["d"].integer(), -25);
}

void test_missing_members_are_null ()
{
	lsp::json::value_t v;
	OAK_ASSERT(lsp::json::parse("{\"a\":{}}", v));
	OAK_ASSERT(v["nope"].is_null());
	OAK_ASSERT(v["a"]["nope"]["deeper"].is_null());
	OAK_ASSERT_EQ(v["nope"].str("fallback"), "fallback");
	OAK_ASSERT(v["a"][3].is_null());
}

void test_string_escapes ()
{
	lsp::json::value_t v;
	OAK_ASSERT(lsp::json::parse("\"a\\n\\t\\\"\\\\\\/ \\u00e9 \\ud83d\\ude00\"", v));
	OAK_ASSERT_EQ(v.str(), "a\n\t\"\\/ \xC3\xA9 \xF0\x9F\x98\x80");
}

void test_malformed_input_is_rejected ()
{
	lsp::json::value_t v;
	OAK_ASSERT(!lsp::json::parse("", v));
	OAK_ASSERT(!lsp::json::parse("{", v));
	OAK_ASSERT(!lsp::json::parse("{\"a\":}", v));
	OAK_ASSERT(!lsp::json::parse("[1,2", v));
	OAK_ASSERT(!lsp::json::parse("{} trailing", v));
	OAK_ASSERT(!lsp::json::parse("\"unterminated", v));
}

void test_deep_nesting_is_rejected ()
{
	lsp::json::value_t v;
	OAK_ASSERT(!lsp::json::parse(std::string(1000, '[') + std::string(1000, ']'), v));
}

void test_keys_inside_strings_are_not_confused ()
{
	// the old string-scraping code would have found the "id" inside the message text
	lsp::json::value_t v;
	OAK_ASSERT(lsp::json::parse("{\"method\":\"window/logMessage\",\"params\":{\"message\":\"\\\"id\\\":7\"}}", v));
	OAK_ASSERT(!v.has("id"));
}
