#include "json_rpc.h"
#include <cstdlib>
#include <cstring>

namespace lsp
{
	std::string encode_message (std::string const& json_payload)
	{
		return "Content-Length: " + std::to_string(json_payload.size()) + "\r\n\r\n" + json_payload;
	}

	void frame_parser_t::append (char const* data, size_t len)
	{
		_buffer.append(data, len);
	}

	std::vector<std::string> frame_parser_t::take_messages ()
	{
		std::vector<std::string> messages;
		while(true)
		{
			size_t header_end = _buffer.find("\r\n\r\n");
			if(header_end == std::string::npos)
				break;

			size_t content_length = 0;
			bool has_length = false;
			size_t pos = 0;
			while(pos < header_end)
			{
				size_t line_end = _buffer.find("\r\n", pos);
				if(line_end == std::string::npos || line_end > header_end)
					line_end = header_end;

				std::string line = _buffer.substr(pos, line_end - pos);
				static char const prefix[] = "Content-Length:";
				if(strncasecmp(line.c_str(), prefix, sizeof(prefix) - 1) == 0)
				{
					content_length = std::strtoull(line.c_str() + sizeof(prefix) - 1, nullptr, 10);
					has_length = true;
				}
				pos = line_end + 2;
			}

			size_t body_start = header_end + 4;
			if(!has_length)
			{
				_buffer.erase(0, body_start);
				continue;
			}

			if(_buffer.size() - body_start < content_length)
				break;

			messages.push_back(_buffer.substr(body_start, content_length));
			_buffer.erase(0, body_start + content_length);
		}
		return messages;
	}
}
