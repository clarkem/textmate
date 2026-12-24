#include <lsp/manager.h>
#include <lsp/client.h>

void test_language_id_for_scope ()
{
	using lsp::client_t;
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.c++"), "cpp");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.c"), "c");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.c meta.block"), "c");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.python"), "python");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.ts"), "typescript");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.tsx"), "typescriptreact");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.js"), "javascript");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.js.jsx"), "javascriptreact");
}

void test_language_id_does_not_match_prefixes ()
{
	using lsp::client_t;
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.css"), "");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.cs"), "");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.clojure"), "");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("source.gosu"), "");
	OAK_ASSERT_EQ(client_t::language_id_for_scope("text.html.basic"), "");
}

void test_load_config ()
{
	lsp::manager_t& m = lsp::manager_t::shared();
	OAK_ASSERT(!m.load_config("not json"));
	OAK_ASSERT(!m.load_config("{\"python\":{\"args\":[]}}")); // command is mandatory
	OAK_ASSERT(m.load_config("{\"python\":{\"command\":\"/bin/sh\",\"args\":[\"-c\",\"true\"]},\"zig\":null}"));
	OAK_ASSERT(m.server_available("python"));  // /bin/sh exists
	OAK_ASSERT(!m.server_available("zig"));    // removed
	OAK_ASSERT(!m.server_available("klingon")); // never configured
}

void test_client_without_server_fails_cleanly ()
{
	lsp::client_t client("/nonexistent/language-server", {}, "");
	OAK_ASSERT(!client.start());
	OAK_ASSERT(client.state() == lsp::client_t::state_t::failed);

	bool called = false;
	client.hover("file:///x", lsp::position_t(), [&](lsp::hover_t const& h){ called = true; OAK_ASSERT(!h.valid); });
	OAK_ASSERT(called); // callbacks fire exactly once, even without a server

	client.did_open("file:///x", "c", 1, "int x;"); // must not crash
	client.did_close("file:///x");
}

void test_manager_does_not_retry_missing_server_immediately ()
{
	lsp::manager_t& m = lsp::manager_t::shared();
	m.register_server("missinglang", { "/nonexistent/language-server", {} });
	OAK_ASSERT(m.client_for("/tmp", "missinglang") == nullptr);
	OAK_ASSERT(m.client_for("/tmp", "missinglang") == nullptr); // answered from the negative cache
	OAK_ASSERT(m.client_for("/tmp", "klingon") == nullptr);
}

void test_document_size_of_unopened_document ()
{
	lsp::client_t client("/nonexistent/language-server", {}, "");
	OAK_ASSERT_EQ(client.document_size("file:///nope"), SIZE_MAX);
	client.did_open("file:///a", "c", 1, "int x;");
	OAK_ASSERT_EQ(client.document_size("file:///a"), 6);
	client.did_close("file:///a");
	OAK_ASSERT_EQ(client.document_size("file:///a"), SIZE_MAX);
}
