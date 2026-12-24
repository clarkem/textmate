#ifndef LSP_TEXT_UTIL_H_INCLUDED
#define LSP_TEXT_UTIL_H_INCLUDED

#include <cstddef>
#include <string>

namespace lsp
{
	// "file://" URI <-> filesystem path (percent-encoding handled).
	std::string file_uri (std::string const& path);
	std::string path_from_uri (std::string const& uri); // empty when not a file:// URI

	// LSP columns are UTF-16 code units; TextMate buffers are UTF-8 bytes.
	// Both functions clamp to the end of the given line text (without its line terminator).
	size_t utf16_to_byte_offset (std::string const& line, int utf16_column);
	int byte_to_utf16_offset (std::string const& line, size_t byte_offset);

	// Byte offset into `text` for an LSP (line, UTF-16 column) position, clamped to the document.
	size_t offset_for_position (std::string const& text, int line, int character);

	// Replace the given LSP range in `text` with `replacement` (used to mirror incremental edits).
	void apply_range_change (std::string& text, int start_line, int start_character, int end_line, int end_character, std::string const& replacement);
}

#endif
