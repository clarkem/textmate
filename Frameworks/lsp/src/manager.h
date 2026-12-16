#ifndef LSP_MANAGER_H_INCLUDED
#define LSP_MANAGER_H_INCLUDED

#include "client.h"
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

	struct manager_t
	{
		static manager_t& shared ();

		void register_server (std::string const& language_id, server_config_t config);
		std::shared_ptr<client_t> client_for (std::string const& workspace_root, std::string const& language_id);
		void shutdown_all ();

	private:
		manager_t ();

		std::mutex _mutex;
		std::map<std::string, server_config_t> _configs;
		std::map<std::pair<std::string, std::string>, std::shared_ptr<client_t>> _clients;
	};
}

#endif
