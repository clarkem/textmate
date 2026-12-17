#include "manager.h"
#include "diagnostics.h"
#include "json.h"
#include <cstdlib>
#include <sys/stat.h>
#include <unistd.h>

namespace lsp
{
	namespace
	{
		bool path_exists (std::string const& path)
		{
			struct stat st;
			return stat(path.c_str(), &st) == 0;
		}

		bool is_directory (std::string const& path)
		{
			struct stat st;
			return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
		}

		bool command_exists (std::string const& command)
		{
			if(command.find('/') != std::string::npos)
				return access(command.c_str(), X_OK) == 0;

			std::string path = getenv("PATH") ? getenv("PATH") : "";
			std::vector<std::string> extra = { "/opt/homebrew/bin", "/usr/local/bin" };
			if(char const* home = getenv("HOME"))
			{
				std::string h = home;
				for(char const* sub : { "/.cargo/bin", "/go/bin", "/.local/bin", "/.npm-global/bin" })
					extra.push_back(h + sub);
			}
			for(auto const& dir : extra)
				path += ":" + dir;

			size_t from = 0;
			while(from <= path.size())
			{
				size_t colon = path.find(':', from);
				std::string dir = path.substr(from, colon == std::string::npos ? std::string::npos : colon - from);
				if(!dir.empty() && access((dir + "/" + command).c_str(), X_OK) == 0)
					return true;
				if(colon == std::string::npos)
					break;
				from = colon + 1;
			}
			return false;
		}
	}

	std::string find_workspace_root (std::string const& path)
	{
		static char const* const markers[] = {
			".git", "Cargo.toml", "package.json", "tsconfig.json", "go.mod", "compile_commands.json",
			"pyproject.toml", "setup.py", "build.zig", "CMakeLists.txt", "Package.swift", ".hg"
		};

		std::string dir = path;
		if(!is_directory(dir))
		{
			size_t slash = dir.rfind('/');
			dir = slash == std::string::npos ? "" : (slash == 0 ? "/" : dir.substr(0, slash));
		}

		std::string fallback = dir;
		while(!dir.empty())
		{
			for(char const* marker : markers)
			{
				if(path_exists(dir == "/" ? "/" + std::string(marker) : dir + "/" + marker))
					return dir;
			}

			if(dir == "/")
				break;
			size_t slash = dir.rfind('/');
			if(slash == std::string::npos)
				break;
			dir = slash == 0 ? "/" : dir.substr(0, slash);
		}
		return fallback;
	}

	manager_t& manager_t::shared ()
	{
		static manager_t instance;
		return instance;
	}

	manager_t::manager_t ()
	{
		register_server("c",               { "clangd", {} });
		register_server("cpp",             { "clangd", {} });
		register_server("objective-c",     { "clangd", {} });
		register_server("rust",            { "rust-analyzer", {} });
		register_server("python",          { "pylsp", {} });
		register_server("typescript",      { "typescript-language-server", { "--stdio" } });
		register_server("typescriptreact", { "typescript-language-server", { "--stdio" } });
		register_server("javascript",      { "typescript-language-server", { "--stdio" } });
		register_server("javascriptreact", { "typescript-language-server", { "--stdio" } });
		register_server("zig",             { "zls", {} });
		register_server("go",              { "gopls", {} });
	}

	void manager_t::register_server (std::string const& language_id, server_config_t config)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_configs[language_id] = std::move(config);
	}

	bool manager_t::load_config (std::string const& text)
	{
		json::value_t root;
		if(!json::parse(text, root) || !root.is_object())
			return false;

		std::map<std::string, server_config_t> updates;
		std::vector<std::string> removals;
		for(auto const& pair : root.object)
		{
			if(pair.second.is_null())
			{
				removals.push_back(pair.first);
				continue;
			}

			if(!pair.second.is_object() || pair.second["command"].str().empty())
				return false;

			server_config_t config;
			config.command = pair.second["command"].string;
			for(auto const& arg : pair.second["args"].array)
			{
				if(!arg.is_string())
					return false;
				config.args.push_back(arg.string);
			}
			updates[pair.first] = std::move(config);
		}

		std::lock_guard<std::mutex> lock(_mutex);
		for(auto const& language : removals)
			_configs.erase(language);
		for(auto& pair : updates)
			_configs[pair.first] = std::move(pair.second);
		return true;
	}

	bool manager_t::server_available (std::string const& language_id)
	{
		std::string command;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			auto it = _configs.find(language_id);
			if(it == _configs.end())
				return false;
			command = it->second.command;
		}
		return command_exists(command);
	}

	std::shared_ptr<client_t> manager_t::client_for (std::string const& workspace_root, std::string const& language_id)
	{
		std::shared_ptr<client_t> replaced; // destroyed (and its server stopped) after _mutex is released
		std::lock_guard<std::mutex> lock(_mutex);
		auto key = std::make_pair(workspace_root, language_id);
		auto it = _clients.find(key);
		if(it != _clients.end())
		{
			// crashed clients revive themselves on next use; only give-ups get replaced
			if(it->second->state() != client_t::state_t::failed)
				return it->second;
			replaced = std::move(it->second);
			_clients.erase(it);
		}

		auto cfg = _configs.find(language_id);
		if(cfg == _configs.end())
			return nullptr;

		// Documents ask for a client on every open; do not search PATH again for a missing server each time.
		auto now = std::chrono::steady_clock::now();
		auto blocked = _unavailable_until.find(key);
		if(blocked != _unavailable_until.end() && now < blocked->second)
			return nullptr;

		auto client = std::make_shared<client_t>(cfg->second.command, cfg->second.args, workspace_root);
		client->set_notification_handler([](std::string const& method, std::string const& json){
			if(method == "textDocument/publishDiagnostics")
				diagnostics_store_t::shared().handle_publish_diagnostics(json);
		});

		if(!client->start())
		{
			_unavailable_until[key] = now + std::chrono::seconds(30);
			return nullptr;
		}
		_unavailable_until.erase(key);

		// Installed after start(): the state handler takes _mutex, which we hold here.
		client->set_state_handler([this, workspace_root, language_id](client_t::state_t state){
			std::function<void(std::string const&, std::string const&, client_t::state_t)> cb;
			{
				std::lock_guard<std::mutex> lock(_mutex);
				cb = _state_cb;
			}
			if(cb)
				cb(workspace_root, language_id, state);
		});

		client->initialize();
		_clients[key] = client;
		return client;
	}

	client_t::state_t manager_t::state_for (std::string const& workspace_root, std::string const& language_id)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		auto it = _clients.find(std::make_pair(workspace_root, language_id));
		return it != _clients.end() ? it->second->state() : client_t::state_t::stopped;
	}

	void manager_t::set_state_handler (std::function<void(std::string const&, std::string const&, client_t::state_t)> cb)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_state_cb = std::move(cb);
	}

	void manager_t::shutdown_all ()
	{
		std::map<std::pair<std::string, std::string>, std::shared_ptr<client_t>> clients;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			clients.swap(_clients);
		}

		for(auto& pair : clients)
			pair.second->stop();
	}
}
