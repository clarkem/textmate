#include "manager.h"
#include "diagnostics.h"

namespace lsp
{
	manager_t& manager_t::shared ()
	{
		static manager_t instance;
		return instance;
	}

	manager_t::manager_t ()
	{
		register_server("c",          { "clangd", {} });
		register_server("cpp",        { "clangd", {} });
		register_server("rust",       { "rust-analyzer", {} });
		register_server("python",     { "pylsp", {} });
		register_server("typescript", { "typescript-language-server", { "--stdio" } });
		register_server("javascript", { "typescript-language-server", { "--stdio" } });
		register_server("zig",        { "zls", {} });
		register_server("go",         { "gopls", {} });
	}

	void manager_t::register_server (std::string const& language_id, server_config_t config)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_configs[language_id] = std::move(config);
	}

	std::shared_ptr<client_t> manager_t::client_for (std::string const& workspace_root, std::string const& language_id)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		auto key = std::make_pair(workspace_root, language_id);
		auto it = _clients.find(key);
		if(it != _clients.end() && it->second->is_running())
			return it->second;

		auto cfg = _configs.find(language_id);
		if(cfg == _configs.end())
			return nullptr;

		auto client = std::make_shared<client_t>(cfg->second.command, cfg->second.args, workspace_root);
		client->set_notification_handler([](std::string const& method, std::string const& json){
			if(method == "textDocument/publishDiagnostics")
				diagnostics_store_t::shared().handle_publish_diagnostics(json);
		});
		if(!client->start())
			return nullptr;

		client->initialize();
		_clients[key] = client;
		return client;
	}

	void manager_t::shutdown_all ()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		for(auto& pair : _clients)
			pair.second->stop();
		_clients.clear();
	}
}
