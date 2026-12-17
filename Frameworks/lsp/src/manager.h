#ifndef LSP_MANAGER_H_INCLUDED
#define LSP_MANAGER_H_INCLUDED

#include "client.h"
#include <chrono>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace lsp
{
	struct server_config_t
	{
		std::string command;
		std::vector<std::string> args;
	};

	// Walks up from a file (or directory) path looking for a project marker (.git, Cargo.toml,
	// package.json, go.mod, compile_commands.json, pyproject.toml, build.zig, ...).
	// Falls back to the file's directory.
	std::string find_workspace_root (std::string const& path);

	struct manager_t
	{
		static manager_t& shared ();

		void register_server (std::string const& language_id, server_config_t config);

		// Overrides/extends the built-in table from a JSON object such as
		//   {"python": {"command": "pyright-langserver", "args": ["--stdio"]}, "zig": null}
		// where null removes a language. Meant to be fed from NSUserDefaults / .tmProperties by the
		// application layer. Returns false (and changes nothing) on malformed JSON.
		bool load_config (std::string const& json);

		// Whether a server is configured for the language and its executable can be found.
		bool server_available (std::string const& language_id);

		// One client per (workspace root, language). Crashed clients restart themselves;
		// clients that gave up (state failed) are replaced by a fresh one here.
		std::shared_ptr<client_t> client_for (std::string const& workspace_root, std::string const& language_id);

		// State of the client for a workspace/language, or `stopped` when there is none. For status UI.
		client_t::state_t state_for (std::string const& workspace_root, std::string const& language_id);

		// Observe state changes of every client (invoked on a client's reader thread).
		void set_state_handler (std::function<void(std::string const& workspace_root, std::string const& language_id, client_t::state_t)> cb);

		void shutdown_all ();

	private:
		manager_t ();

		std::mutex _mutex;
		std::map<std::string, server_config_t> _configs;
		std::map<std::pair<std::string, std::string>, std::shared_ptr<client_t>> _clients;
		std::map<std::pair<std::string, std::string>, std::chrono::steady_clock::time_point> _unavailable_until; // servers that failed to launch
		std::function<void(std::string const&, std::string const&, client_t::state_t)> _state_cb;
	};
}

#endif
