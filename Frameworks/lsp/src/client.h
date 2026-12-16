#ifndef LSP_CLIENT_H_INCLUDED
#define LSP_CLIENT_H_INCLUDED

#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace lsp
{
	struct client_t
	{
		using notification_cb_t = std::function<void(std::string const& method, std::string const& params_json)>;
		using response_cb_t     = std::function<void(std::string const& response_json)>;

		client_t (std::string const& command, std::vector<std::string> const& args, std::string const& workspace_root);
		~client_t ();

		bool start ();
		void stop ();
		bool is_running () const { return _pid > 0; }

		void initialize (std::function<void(bool ok)> cb = nullptr);

		void did_open (std::string const& uri, std::string const& language_id, int version, std::string const& text);
		void did_change (std::string const& uri, int version, std::string const& text);
		void did_save (std::string const& uri);
		void did_close (std::string const& uri);

		static std::string json_escape (std::string const& s);
		static std::string language_id_for_scope (std::string const& scope);

		int send_request (std::string const& method, std::string const& params_json, response_cb_t cb = nullptr);
		void send_notification (std::string const& method, std::string const& params_json);
		void set_notification_handler (notification_cb_t cb) { _notification_cb = std::move(cb); }

	private:
		void write_raw (std::string const& frame);
		void read_loop ();
		void dispatch_message (std::string const& json);

		std::string _command;
		std::vector<std::string> _args;
		std::string _workspace_root;
		pid_t _pid = -1;
		int _stdin_fd = -1;
		int _stdout_fd = -1;
		int _next_id = 1;
		std::mutex _mutex;
		std::thread _read_thread;
		std::map<int, response_cb_t> _pending;
		notification_cb_t _notification_cb;
	};
}

#endif
