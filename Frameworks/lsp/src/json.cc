#include "json.h"
#include <cstdlib>
#include <cstring>

namespace lsp
{
	namespace json
	{
		static value_t const kNull;

		bool value_t::has (char const* key) const
		{
			if(kind != object_k)
				return false;
			for(auto const& pair : object)
			{
				if(pair.first == key)
					return true;
			}
			return false;
		}

		value_t const& value_t::operator[] (char const* key) const
		{
			if(kind == object_k)
			{
				for(auto const& pair : object)
				{
					if(pair.first == key)
						return pair.second;
				}
			}
			return kNull;
		}

		value_t const& value_t::operator[] (size_t index) const
		{
			return kind == array_k && index < array.size() ? array[index] : kNull;
		}

		namespace
		{
			struct parser_t
			{
				parser_t (std::string const& text) : _p(text.data()), _end(text.data() + text.size()) { }

				bool parse_document (value_t& out)
				{
					skip_ws();
					if(!parse_value(out, 0))
						return false;
					skip_ws();
					return _p == _end;
				}

			private:
				char const* _p;
				char const* _end;

				void skip_ws ()
				{
					while(_p < _end && (*_p == ' ' || *_p == '\t' || *_p == '\n' || *_p == '\r'))
						++_p;
				}

				bool match (char const* word)
				{
					size_t n = strlen(word);
					if(static_cast<size_t>(_end - _p) >= n && memcmp(_p, word, n) == 0)
					{
						_p += n;
						return true;
					}
					return false;
				}

				static void append_utf8 (std::string& out, unsigned cp)
				{
					if(cp < 0x80)
					{
						out += static_cast<char>(cp);
					}
					else if(cp < 0x800)
					{
						out += static_cast<char>(0xC0 | (cp >> 6));
						out += static_cast<char>(0x80 | (cp & 0x3F));
					}
					else if(cp < 0x10000)
					{
						out += static_cast<char>(0xE0 | (cp >> 12));
						out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
						out += static_cast<char>(0x80 | (cp & 0x3F));
					}
					else
					{
						out += static_cast<char>(0xF0 | (cp >> 18));
						out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
						out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
						out += static_cast<char>(0x80 | (cp & 0x3F));
					}
				}

				bool parse_hex4 (unsigned& out)
				{
					if(_end - _p < 4)
						return false;
					out = 0;
					for(int i = 0; i < 4; ++i)
					{
						char c = *_p++;
						out <<= 4;
						if(c >= '0' && c <= '9')       out |= c - '0';
						else if(c >= 'a' && c <= 'f')  out |= c - 'a' + 10;
						else if(c >= 'A' && c <= 'F')  out |= c - 'A' + 10;
						else return false;
					}
					return true;
				}

				bool parse_string (std::string& out)
				{
					if(_p >= _end || *_p != '"')
						return false;
					++_p;
					out.clear();
					while(_p < _end)
					{
						unsigned char c = static_cast<unsigned char>(*_p++);
						if(c == '"')
							return true;
						if(c != '\\')
						{
							out += static_cast<char>(c);
							continue;
						}
						if(_p >= _end)
							return false;
						char e = *_p++;
						switch(e)
						{
							case '"':  out += '"';  break;
							case '\\': out += '\\'; break;
							case '/':  out += '/';  break;
							case 'b':  out += '\b'; break;
							case 'f':  out += '\f'; break;
							case 'n':  out += '\n'; break;
							case 'r':  out += '\r'; break;
							case 't':  out += '\t'; break;
							case 'u':
							{
								unsigned cp;
								if(!parse_hex4(cp))
									return false;
								if(cp >= 0xD800 && cp < 0xDC00)
								{
									unsigned low;
									if(_end - _p >= 6 && _p[0] == '\\' && _p[1] == 'u')
									{
										_p += 2;
										if(!parse_hex4(low))
											return false;
										if(low >= 0xDC00 && low < 0xE000)
											cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
										else
											cp = 0xFFFD;
									}
									else
									{
										cp = 0xFFFD;
									}
								}
								else if(cp >= 0xDC00 && cp < 0xE000)
								{
									cp = 0xFFFD;
								}
								append_utf8(out, cp);
							}
							break;
							default: return false;
						}
					}
					return false;
				}

				bool parse_value (value_t& out, int depth)
				{
					if(depth > 256 || _p >= _end)
						return false;

					switch(*_p)
					{
						case '{':
						{
							++_p;
							out.kind = value_t::object_k;
							out.object.clear();
							skip_ws();
							if(_p < _end && *_p == '}')
							{
								++_p;
								return true;
							}
							while(true)
							{
								skip_ws();
								std::string key;
								if(!parse_string(key))
									return false;
								skip_ws();
								if(_p >= _end || *_p++ != ':')
									return false;
								skip_ws();
								value_t v;
								if(!parse_value(v, depth + 1))
									return false;
								out.object.emplace_back(std::move(key), std::move(v));
								skip_ws();
								if(_p >= _end)
									return false;
								if(*_p == ',') { ++_p; continue; }
								if(*_p == '}') { ++_p; return true; }
								return false;
							}
						}

						case '[':
						{
							++_p;
							out.kind = value_t::array_k;
							out.array.clear();
							skip_ws();
							if(_p < _end && *_p == ']')
							{
								++_p;
								return true;
							}
							while(true)
							{
								skip_ws();
								value_t v;
								if(!parse_value(v, depth + 1))
									return false;
								out.array.push_back(std::move(v));
								skip_ws();
								if(_p >= _end)
									return false;
								if(*_p == ',') { ++_p; continue; }
								if(*_p == ']') { ++_p; return true; }
								return false;
							}
						}

						case '"':
							out.kind = value_t::string_k;
							return parse_string(out.string);

						case 't':
							out.kind = value_t::bool_k;
							out.boolean = true;
							return match("true");

						case 'f':
							out.kind = value_t::bool_k;
							out.boolean = false;
							return match("false");

						case 'n':
							out.kind = value_t::null_k;
							return match("null");

						default:
						{
							char* end = nullptr;
							// strtod stops at the first invalid char; the buffer is NUL-terminated (std::string)
							double d = strtod(_p, &end);
							if(end == _p || end > _end)
								return false;
							out.kind = value_t::number_k;
							out.number = d;
							_p = end;
							return true;
						}
					}
				}
			};
		}

		bool parse (std::string const& text, value_t& out)
		{
			out = value_t();
			parser_t parser(text);
			return parser.parse_document(out);
		}
	}
}
