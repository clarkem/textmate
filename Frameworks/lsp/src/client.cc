#include "client.h"
#include "json_rpc.h"
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

namespace lsp
{
	client_t::client_t (std::string const& command, std::vector<std::string> const& args, std::string const& workspace_root)
		: _command(command), _args(args), _workspace_root(workspace_root)
	{
	}

	client_t::~client_t ()
	{
		stop();
	}

	bool client_t::start ()
	{
		if(_pid > 0)
			return true;

		int in_pipe[2], out_pipe[2];
		if(pipe(in_pipe) != 0 || pipe(out_pipe) != 0)
			return false;

		pid_t pid = fork();
		if(pid == 0)
		{
			dup2(in_pipe[0], STDIN_FILENO);
			dup2(out_pipe[1], STDOUT_FILENO);
			close(in_pipe[0]);
			close(in_pipe[1]);
			close(out_pipe[0]);
			close(out_pipe[1]);

			if(!_workspace_root.empty())
				chdir(_workspace_root.c_str());

			std::vector<char*> argv;
			argv.push_back(const_cast<char*>(_command.c_str()));
			for(auto const& a : _args)
				argv.push_back(const_cast<char*>(a.c_str()));
			argv.push_back(nullptr);

			execvp(_command.c_str(), argv.data());
			_exit(127);
		}

		close(in_pipe[0]);
		close(out_pipe[1]);

		if(pid < 0)
		{
			close(in_pipe[1]);
			close(out_pipe[0]);
			return false;
		}

		_pid = pid;
		_stdin_fd = in_pipe[1];
		_stdout_fd = out_pipe[0];
		_read_thread = std::thread(&client_t::read_loop, this);
		return true;
	}

	void client_t::initialize (std::function<void(bool ok)> cb)
	{
		std::string root_uri = _workspace_root.empty() ? "null" : ("\"file://" + _workspace_root + "\"");
		std::string params = "{\"processId\":" + std::to_string(getpid())
			+ ",\"rootUri\":" + root_uri
			+ ",\"capabilities\":{\"textDocument\":{\"synchronization\":{\"didSave\":true}}}}";

		send_request("initialize", params, [this, cb](std::string const& response_json){
			bool ok = response_json.find("\"error\":") == std::string::npos;
			if(ok)
				send_notification("initialized", "{}");
			if(cb)
				cb(ok);
		});
	}

	std::string client_t::json_escape (std::string const& s)
	{
		std::string out;
		out.reserve(s.size() + 8);
		for(unsigned char c : s)
		{
			switch(c)
			{
				case '"':  out += "\\\""; break;
				case '\\': out += "\\\\"; break;
				case '\b': out += "\\b";  break;
				case '\f': out += "\\f";  break;
				case '\n': out += "\\n";  break;
				case '\r': out += "\\r";  break;
				case '\t': out += "\\t";  break;
				default:
					if(c < 0x20)
					{
						char buf[7];
						snprintf(buf, sizeof(buf), "\\u%04x", c);
						out += buf;
					}
					else
					{
						out += static_cast<char>(c);
					}
			}
		}
		return out;
	}

	std::string client_t::language_id_for_scope (std::string const& scope)
	{
		if(scope.find("source.c++") == 0)   return "cpp";
		if(scope.find("source.c") == 0)     return "c";
		if(scope.find("source.rust") == 0)  return "rust";
		if(scope.find("source.python") == 0) return "python";
		if(scope.find("source.ts") == 0)    return "typescript";
		if(scope.find("source.js") == 0)    return "javascript";
		if(scope.find("source.zig") == 0)   return "zig";
		if(scope.find("source.go") == 0)    return "go";
		return "";
	}

	void client_t::did_open (std::string const& uri, std::string const& language_id, int version, std::string const& text)
	{
		std::string params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri)
			+ "\",\"languageId\":\"" + json_escape(language_id)
			+ "\",\"version\":" + std::to_string(version)
			+ ",\"text\":\"" + json_escape(text) + "\"}}";
		send_notification("textDocument/didOpen", params);
	}

	void client_t::did_change (std::string const& uri, int version, std::string const& text)
	{
		std::string params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri)
			+ "\",\"version\":" + std::to_string(version)
			+ "},\"contentChanges\":[{\"text\":\"" + json_escape(text) + "\"}]}";
		send_notification("textDocument/didChange", params);
	}

	void client_t::did_save (std::string const& uri)
	{
		std::string params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri) + "\"}}";
		send_notification("textDocument/didSave", params);
	}

	void client_t::did_close (std::string const& uri)
	{
		std::string params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri) + "\"}}";
		send_notification("textDocument/didClose", params);
	}

	void client_t::stop ()
	{
		if(_pid > 0)
		{
			send_request("shutdown", "null");
			send_notification("exit", "null");

			close(_stdin_fd);
			close(_stdout_fd);
			_stdin_fd = -1;
			_stdout_fd = -1;

			if(_read_thread.joinable())
				_read_thread.join();

			int status = 0;
			waitpid(_pid, &status, 0);
			_pid = -1;
		}
	}

	void client_t::read_loop ()
	{
		frame_parser_t parser;
		char buf[4096];
		while(true)
		{
			ssize_t n = read(_stdout_fd, buf, sizeof(buf));
			if(n <= 0)
				break;
			parser.append(buf, static_cast<size_t>(n));
			for(auto const& msg : parser.take_messages())
				dispatch_message(msg);
		}
	}

	void client_t::dispatch_message (std::string const& json)
	{
		// Extract "id" if present for response routing; otherwise treat as notification
		size_t id_pos = json.find("\"id\":");
		if(id_pos != std::string::npos)
		{
			int id = std::atoi(json.c_str() + id_pos + 5);
			response_cb_t cb;
			{
				std::lock_guard<std::mutex> lock(_mutex);
				auto it = _pending.find(id);
				if(it != _pending.end())
				{
					cb = std::move(it->second);
					_pending.erase(it);
				}
			}
			if(cb)
				cb(json);
			return;
		}

		if(_notification_cb)
		{
			size_t m_pos = json.find("\"method\":\"");
			std::string method;
			if(m_pos != std::string::npos)
			{
				size_t start = m_pos + 10;
				size_t end = json.find('"', start);
				if(end != std::string::npos)
					method = json.substr(start, end - start);
			}
			_notification_cb(method, json);
		}
	}

	int client_t::send_request (std::string const& method, std::string const& params_json, response_cb_t cb)
	{
		int id;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			id = _next_id++;
			if(cb)
				_pending[id] = std::move(cb);
		}

		std::string payload = "{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id)
			+ ",\"method\":\"" + method + "\",\"params\":" + params_json + "}";
		write_raw(encode_message(payload));
		return id;
	}

	void client_t::send_notification (std::string const& method, std::string const& params_json)
	{
		std::string payload = "{\"jsonrpc\":\"2.0\",\"method\":\"" + method
			+ "\",\"params\":" + params_json + "}";
		write_raw(encode_message(payload));
	}

	void client_t::write_raw (std::string const& frame)
	{
		if(_stdin_fd < 0)
			return;
		size_t written = 0;
		while(written < frame.size())
		{
			ssize_t n = write(_stdin_fd, frame.data() + written, frame.size() - written);
			if(n <= 0)
				break;
			written += static_cast<size_t>(n);
		}
	}
}
