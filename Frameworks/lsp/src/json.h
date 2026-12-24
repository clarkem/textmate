#ifndef LSP_JSON_H_INCLUDED
#define LSP_JSON_H_INCLUDED

#include <string>
#include <utility>
#include <vector>

namespace lsp
{
	namespace json
	{
		// Minimal JSON DOM, sufficient for reading LSP messages.
		struct value_t
		{
			enum kind_t { null_k, bool_k, number_k, string_k, array_k, object_k };

			kind_t kind = null_k;
			bool boolean = false;
			double number = 0;
			std::string string;
			std::vector<value_t> array;
			std::vector<std::pair<std::string, value_t>> object;

			bool is_null () const    { return kind == null_k; }
			bool is_bool () const    { return kind == bool_k; }
			bool is_number () const  { return kind == number_k; }
			bool is_string () const  { return kind == string_k; }
			bool is_array () const   { return kind == array_k; }
			bool is_object () const  { return kind == object_k; }

			bool has (char const* key) const;

			// Missing keys / out-of-range indexes / wrong kinds yield a shared null value.
			value_t const& operator[] (char const* key) const;
			value_t const& operator[] (size_t index) const;
			value_t const& operator[] (int index) const { return (*this)[static_cast<size_t>(index < 0 ? ~size_t(0) : index)]; } // literal 0 is otherwise ambiguous with char const*

			size_t size () const { return array.size(); }
			std::string str (std::string const& fallback = "") const { return is_string() ? string : fallback; }
			int integer (int fallback = 0) const { return is_number() ? static_cast<int>(number) : fallback; }
			bool flag (bool fallback = false) const { return is_bool() ? boolean : fallback; }
		};

		// Returns false on malformed input (out is left unspecified).
		bool parse (std::string const& text, value_t& out);
	}
}

#endif
