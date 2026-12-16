#include <lsp/json_rpc.h>

void test_encode_and_parse_single ()
{
	std::string msg = "{\"jsonrpc\":\"2.0\",\"id\":1,\"method\":\"initialize\"}";
	std::string frame = lsp::encode_message(msg);

	lsp::frame_parser_t parser;
	parser.append(frame.data(), frame.size());
	auto out = parser.take_messages();
	OAK_ASSERT_EQ(out.size(), 1);
	OAK_ASSERT_EQ(out[0], msg);
}

void test_parse_partial_and_multiple ()
{
	std::string m1 = "{\"id\":1}";
	std::string m2 = "{\"id\":2}";
	std::string combined = lsp::encode_message(m1) + lsp::encode_message(m2);

	lsp::frame_parser_t parser;
	parser.append(combined.data(), 10);
	OAK_ASSERT_EQ(parser.take_messages().size(), 0);

	parser.append(combined.data() + 10, combined.size() - 10);
	auto out = parser.take_messages();
	OAK_ASSERT_EQ(out.size(), 2);
	OAK_ASSERT_EQ(out[0], m1);
	OAK_ASSERT_EQ(out[1], m2);
}
