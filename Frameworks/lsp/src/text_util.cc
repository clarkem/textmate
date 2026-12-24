#include "text_util.h"
#include <cstdio>
#include <cstdlib>

namespace lsp
{
	namespace
	{
		bool is_unreserved (unsigned char c)
		{
			return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
				|| c == '-' || c == '.' || c == '_' || c == '~' || c == '/';
		}

		int hex_value (char c)
		{
			if(c >= '0' && c <= '9') return c - '0';
			if(c >= 'a' && c <= 'f') return c - 'a' + 10;
			if(c >= 'A' && c <= 'F') return c - 'A' + 10;
			return -1;
		}

		size_t utf8_length (unsigned char lead)
		{
			if(lead < 0x80)           return 1;
			if((lead & 0xE0) == 0xC0) return 2;
			if((lead & 0xF0) == 0xE0) return 3;
			if((lead & 0xF8) == 0xF0) return 4;
			return 1; // stray continuation / invalid byte: treat as one unit
		}

		// Length of a line, excluding a trailing "\r".
		size_t content_end (std::string const& text, size_t start, size_t newline)
		{
			size_t end = newline == std::string::npos ? text.size() : newline;
			if(end > start && text[end-1] == '\r')
				--end;
			return end;
		}
	}

	std::string file_uri (std::string const& path)
	{
		std::string out = "file://";
		for(unsigned char c : path)
		{
			if(is_unreserved(c))
			{
				out += static_cast<char>(c);
			}
			else
			{
				char buf[4];
				snprintf(buf, sizeof(buf), "%%%02X", c);
				out += buf;
			}
		}
		return out;
	}

	std::string path_from_uri (std::string const& uri)
	{
		static std::string const prefix = "file://";
		if(uri.compare(0, prefix.size(), prefix) != 0)
			return "";

		size_t i = prefix.size();
		// skip optional authority ("file://localhost/...")
		if(i < uri.size() && uri[i] != '/')
		{
			size_t slash = uri.find('/', i);
			if(slash == std::string::npos)
				return "";
			i = slash;
		}

		std::string out;
		for(; i < uri.size(); ++i)
		{
			if(uri[i] == '%' && i + 2 < uri.size() && hex_value(uri[i+1]) >= 0 && hex_value(uri[i+2]) >= 0)
			{
				out += static_cast<char>(hex_value(uri[i+1]) * 16 + hex_value(uri[i+2]));
				i += 2;
			}
			else
			{
				out += uri[i];
			}
		}
		return out;
	}

	size_t utf16_to_byte_offset (std::string const& line, int utf16_column)
	{
		size_t i = 0;
		int units = 0;
		while(i < line.size() && units < utf16_column)
		{
			size_t len = utf8_length(static_cast<unsigned char>(line[i]));
			int cost = len == 4 ? 2 : 1;
			if(units + cost > utf16_column) // column points into the middle of a surrogate pair
				break;
			units += cost;
			i += len;
		}
		return i > line.size() ? line.size() : i;
	}

	int byte_to_utf16_offset (std::string const& line, size_t byte_offset)
	{
		int units = 0;
		size_t i = 0;
		while(i < line.size() && i < byte_offset)
		{
			size_t len = utf8_length(static_cast<unsigned char>(line[i]));
			units += len == 4 ? 2 : 1;
			i += len;
		}
		return units;
	}

	size_t offset_for_position (std::string const& text, int line, int character)
	{
		size_t start = 0;
		for(int l = 0; l < line; ++l)
		{
			size_t nl = text.find('\n', start);
			if(nl == std::string::npos)
				return text.size();
			start = nl + 1;
		}

		size_t nl = text.find('\n', start);
		size_t end = content_end(text, start, nl);
		return start + utf16_to_byte_offset(text.substr(start, end - start), character < 0 ? 0 : character);
	}

	void apply_range_change (std::string& text, int start_line, int start_character, int end_line, int end_character, std::string const& replacement)
	{
		size_t from = offset_for_position(text, start_line, start_character);
		size_t to   = offset_for_position(text, end_line, end_character);
		if(to < from)
			to = from;
		text.replace(from, to - from, replacement);
	}
}
