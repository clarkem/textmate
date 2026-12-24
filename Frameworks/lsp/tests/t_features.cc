#include <lsp/features.h>
#include <lsp/diagnostics.h>

void test_completion_array_and_text_edit ()
{
	auto list = lsp::parse_completion_response(
		"{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":["
		"{\"label\":\"push_back\",\"kind\":2,\"detail\":\"void (T)\",\"documentation\":{\"kind\":\"markdown\",\"value\":\"adds\"}},"
		"{\"label\":\"size\",\"insertText\":\"size()\",\"sortText\":\"0001\",\"filterText\":\"sz\","
			"\"textEdit\":{\"range\":{\"start\":{\"line\":1,\"character\":2},\"end\":{\"line\":1,\"character\":4}},\"newText\":\"size($1)\"},\"insertTextFormat\":2}"
		"]}");

	OAK_ASSERT(!list.is_incomplete);
	OAK_ASSERT_EQ(list.items.size(), 2);
	OAK_ASSERT_EQ(list.items[0].label, "push_back");
	OAK_ASSERT_EQ(list.items[0].insert_text, "push_back");
	OAK_ASSERT_EQ(list.items[0].documentation, "adds");
	OAK_ASSERT_EQ(list.items[0].kind, 2);
	OAK_ASSERT(!list.items[0].has_edit_range);

	OAK_ASSERT_EQ(list.items[1].insert_text, "size($1)");
	OAK_ASSERT(list.items[1].is_snippet);
	OAK_ASSERT(list.items[1].has_edit_range);
	OAK_ASSERT_EQ(list.items[1].edit_range.start.character, 2);
	OAK_ASSERT_EQ(list.items[1].filter_text, "sz");
	OAK_ASSERT_EQ(list.items[1].sort_text, "0001");
}

void test_completion_list_object_and_errors ()
{
	auto list = lsp::parse_completion_response("{\"id\":1,\"result\":{\"isIncomplete\":true,\"items\":[{\"label\":\"x\"}]}}");
	OAK_ASSERT(list.is_incomplete);
	OAK_ASSERT_EQ(list.items.size(), 1);

	OAK_ASSERT_EQ(lsp::parse_completion_response("{\"id\":1,\"result\":null}").items.size(), 0);
	OAK_ASSERT_EQ(lsp::parse_completion_response("{\"id\":1,\"error\":{\"code\":-32603,\"message\":\"boom\"}}").items.size(), 0);
	OAK_ASSERT_EQ(lsp::parse_completion_response("not json").items.size(), 0);
}

void test_hover_variants ()
{
	auto markup = lsp::parse_hover_response("{\"id\":1,\"result\":{\"contents\":{\"kind\":\"markdown\",\"value\":\"**int** x\"},\"range\":{\"start\":{\"line\":0,\"character\":4},\"end\":{\"line\":0,\"character\":5}}}}");
	OAK_ASSERT(markup.valid);
	OAK_ASSERT(markup.is_markdown);
	OAK_ASSERT_EQ(markup.text, "**int** x");
	OAK_ASSERT(markup.has_range);
	OAK_ASSERT_EQ(markup.range.end.character, 5);

	auto plain = lsp::parse_hover_response("{\"id\":1,\"result\":{\"contents\":\"just text\"}}");
	OAK_ASSERT(plain.valid);
	OAK_ASSERT(!plain.is_markdown);
	OAK_ASSERT_EQ(plain.text, "just text");

	auto marked = lsp::parse_hover_response("{\"id\":1,\"result\":{\"contents\":[{\"language\":\"c\",\"value\":\"int x;\"},\"doc\"]}}");
	OAK_ASSERT(marked.valid);
	OAK_ASSERT(marked.is_markdown);
	OAK_ASSERT_EQ(marked.text, "```c\nint x;\n```\n\ndoc");

	OAK_ASSERT(!lsp::parse_hover_response("{\"id\":1,\"result\":null}").valid);
}

void test_locations ()
{
	auto single = lsp::parse_locations_response("{\"id\":1,\"result\":{\"uri\":\"file:///a.cc\",\"range\":{\"start\":{\"line\":3,\"character\":1},\"end\":{\"line\":3,\"character\":4}}}}");
	OAK_ASSERT_EQ(single.size(), 1);
	OAK_ASSERT_EQ(single[0].uri, "file:///a.cc");
	OAK_ASSERT_EQ(single[0].range.start.line, 3);

	auto links = lsp::parse_locations_response("{\"id\":1,\"result\":[{\"targetUri\":\"file:///b.h\",\"targetRange\":{\"start\":{\"line\":0,\"character\":0},\"end\":{\"line\":9,\"character\":0}},\"targetSelectionRange\":{\"start\":{\"line\":2,\"character\":6},\"end\":{\"line\":2,\"character\":9}}}]}");
	OAK_ASSERT_EQ(links.size(), 1);
	OAK_ASSERT_EQ(links[0].uri, "file:///b.h");
	OAK_ASSERT_EQ(links[0].range.start.line, 2); // selection range preferred

	OAK_ASSERT_EQ(lsp::parse_locations_response("{\"id\":1,\"result\":null}").size(), 0);
	OAK_ASSERT_EQ(lsp::parse_locations_response("{\"id\":1,\"result\":[]}").size(), 0);
}

void test_publish_diagnostics ()
{
	auto& store = lsp::diagnostics_store_t::shared();
	std::string updated;
	store.set_update_handler([&](std::string const& uri){ updated = uri; });

	store.handle_publish_diagnostics(
		"{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/publishDiagnostics\",\"params\":{\"uri\":\"file:///t.cc\",\"diagnostics\":["
		"{\"range\":{\"start\":{\"line\":1,\"character\":2},\"end\":{\"line\":1,\"character\":6}},\"severity\":2,\"code\":\"unused\",\"source\":\"clang\",\"message\":\"has \\\"quotes\\\" and \\\"range\\\": inside\"},"
		"{\"range\":{\"start\":{\"line\":4,\"character\":0},\"end\":{\"line\":4,\"character\":1}},\"code\":42,\"message\":\"no severity means error\"}"
		"]}}");

	OAK_ASSERT_EQ(updated, "file:///t.cc");
	auto diags = store.diagnostics_for("file:///t.cc");
	OAK_ASSERT_EQ(diags.size(), 2);
	OAK_ASSERT_EQ(diags[0].message, "has \"quotes\" and \"range\": inside");
	OAK_ASSERT_EQ(diags[0].severity, 2);
	OAK_ASSERT_EQ(diags[0].source, "clang");
	OAK_ASSERT_EQ(diags[0].code, "unused");
	OAK_ASSERT_EQ(diags[0].range.end.character, 6);
	OAK_ASSERT_EQ(diags[1].severity, 1);
	OAK_ASSERT_EQ(diags[1].code, "42");
	OAK_ASSERT_EQ(store.worst_severity("file:///t.cc"), 1);

	store.handle_publish_diagnostics("{\"params\":{\"uri\":\"file:///t.cc\",\"diagnostics\":[]}}");
	OAK_ASSERT_EQ(store.diagnostics_for("file:///t.cc").size(), 0);
	OAK_ASSERT_EQ(store.worst_severity("file:///t.cc"), 0);

	store.set_update_handler(nullptr);
}
