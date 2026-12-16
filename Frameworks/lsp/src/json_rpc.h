#ifndef LSP_JSON_RPC_H_INCLUDED
#define LSP_JSON_RPC_H_INCLUDED

#include <string>
#include <vector>

namespace lsp
{
	std::string encode_message (std::string const& json_payload);

	struct frame_parser_t
	{
		void append (char const* data, size_t len);
		std::vector<std::string> take_messages ();

	private:
		std::string _buffer;
	};
}

#endif
