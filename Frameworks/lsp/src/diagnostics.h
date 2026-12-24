#ifndef LSP_DIAGNOSTICS_H_INCLUDED
#define LSP_DIAGNOSTICS_H_INCLUDED

#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace lsp
{
	// Positions use LSP conventions: zero-based line, UTF-16 code unit column.
	// See text_util.h for conversion to/from TextMate's UTF-8 byte offsets.
	struct position_t
	{
		int line = 0;
		int character = 0;
	};

	struct range_t
	{
		position_t start;
		position_t end;
	};

	struct diagnostic_t
	{
		range_t range;
		int severity = 1; // 1=Error, 2=Warning, 3=Info, 4=Hint
		std::string message;
		std::string source; // e.g. "clang", "rustc"
		std::string code;   // string or number, rendered as text
	};

	struct diagnostics_store_t
	{
		using update_cb_t = std::function<void(std::string const& uri)>;

		static diagnostics_store_t& shared ();

		// Accepts either a full JSON-RPC notification or just its "params" object.
		void handle_publish_diagnostics (std::string const& json);
		std::vector<diagnostic_t> diagnostics_for (std::string const& uri);
		void clear (std::string const& uri);

		// Most severe (lowest number) severity among a URI's diagnostics, or 0 when there are none.
		int worst_severity (std::string const& uri);

		// Invoked on the LSP reader thread: dispatch to the main thread before touching UI.
		void set_update_handler (update_cb_t cb);

	private:
		std::mutex _mutex;
		std::map<std::string, std::vector<diagnostic_t>> _by_uri;
		update_cb_t _update_cb;
	};
}

#endif
