#include <lsp/text_util.h>

void test_file_uri_round_trip ()
{
	std::string path = "/Users/me/My Project/caf\xC3\xA9 #1.cc";
	std::string uri = lsp::file_uri(path);
	OAK_ASSERT_EQ(uri, "file:///Users/me/My%20Project/caf%C3%A9%20%231.cc");
	OAK_ASSERT_EQ(lsp::path_from_uri(uri), path);
}

void test_path_from_non_file_uri ()
{
	OAK_ASSERT_EQ(lsp::path_from_uri("https://example.com/x"), "");
	OAK_ASSERT_EQ(lsp::path_from_uri("file://localhost/tmp/a%2Bb"), "/tmp/a+b");
}

void test_utf16_columns ()
{
	std::string line = "a\xC3\xA9" "b\xF0\x9F\x98\x80" "c"; // a é b 😀 c  (UTF-16 units: 1 1 1 2 1)
	OAK_ASSERT_EQ(lsp::utf16_to_byte_offset(line, 0), 0);
	OAK_ASSERT_EQ(lsp::utf16_to_byte_offset(line, 2), 3);
	OAK_ASSERT_EQ(lsp::utf16_to_byte_offset(line, 3), 4);
	OAK_ASSERT_EQ(lsp::utf16_to_byte_offset(line, 5), 8);
	OAK_ASSERT_EQ(lsp::utf16_to_byte_offset(line, 99), line.size());
	OAK_ASSERT_EQ(lsp::byte_to_utf16_offset(line, 8), 5);
	OAK_ASSERT_EQ(lsp::byte_to_utf16_offset(line, line.size()), 6);
}

void test_offset_for_position ()
{
	std::string text = "one\ntwo\r\nthree";
	OAK_ASSERT_EQ(lsp::offset_for_position(text, 0, 2), 2);
	OAK_ASSERT_EQ(lsp::offset_for_position(text, 1, 0), 4);
	OAK_ASSERT_EQ(lsp::offset_for_position(text, 1, 99), 7); // clamped before the \r
	OAK_ASSERT_EQ(lsp::offset_for_position(text, 2, 5), text.size());
	OAK_ASSERT_EQ(lsp::offset_for_position(text, 9, 0), text.size());
}

void test_apply_range_change ()
{
	std::string text = "hello world\nsecond line\n";
	lsp::apply_range_change(text, 0, 6, 0, 11, "there");
	OAK_ASSERT_EQ(text, "hello there\nsecond line\n");

	lsp::apply_range_change(text, 0, 11, 1, 0, " "); // join lines
	OAK_ASSERT_EQ(text, "hello there second line\n");

	lsp::apply_range_change(text, 1, 0, 1, 0, "end"); // insert at EOF line
	OAK_ASSERT_EQ(text, "hello there second line\nend");
}
