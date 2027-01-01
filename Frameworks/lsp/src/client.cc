#include "client.h"
#include "diagnostics.h"
#include "json.h"
#include "json_rpc.h"
#include "text_util.h"
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <mutex>
#include <poll.h>
#include <spawn.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char** environ;

namespace lsp
{
	namespace
	{
		std::string error_response (int id, std::string const& message)
		{
			return "{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id) + ",\"error\":{\"code\":-32099,\"message\":\"" + client_t::json_escape(message) + "\"}}";
		}

		bool is_executable_file (std::string const& path)
		{
			struct stat st;
			return stat(path.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(path.c_str(), X_OK) == 0;
		}

		// GUI applications start with a minimal PATH (/usr/bin:/bin:/usr/sbin:/sbin), which
		// misses Homebrew, cargo, go and npm installed language servers.
		std::string extended_path ()
		{
			std::string path = getenv("PATH") ? getenv("PATH") : "";
			std::vector<std::string> extra = { "/opt/homebrew/bin", "/usr/local/bin" };
			if(char const* home = getenv("HOME"))
			{
				std::string h = home;
				extra.push_back(h + "/.cargo/bin");
				extra.push_back(h + "/go/bin");
				extra.push_back(h + "/.local/bin");
				extra.push_back(h + "/.npm-global/bin");
			}

			for(auto const& dir : extra)
			{
				if((":" + path + ":").find(":" + dir + ":") == std::string::npos)
					path += (path.empty() ? "" : ":") + dir;
			}
			return path;
		}

		std::string resolve_command (std::string const& command)
		{
			if(command.find('/') != std::string::npos)
				return is_executable_file(command) ? command : "";

			std::string path = extended_path();
			size_t from = 0;
			while(from <= path.size())
			{
				size_t colon = path.find(':', from);
				std::string dir = path.substr(from, colon == std::string::npos ? std::string::npos : colon - from);
				if(!dir.empty() && is_executable_file(dir + "/" + command))
					return dir + "/" + command;
				if(colon == std::string::npos)
					break;
				from = colon + 1;
			}
			return "";
		}

		std::string id_to_json (json::value_t const& id)
		{
			if(id.is_number())
				return std::to_string(static_cast<long long>(id.number));
			return "\"" + client_t::json_escape(id.str()) + "\"";
		}

		std::string position_json (position_t p)
		{
			return "{\"line\":" + std::to_string(p.line) + ",\"character\":" + std::to_string(p.character) + "}";
		}

		std::string text_document_position_params (std::string const& uri, position_t p)
		{
			return "{\"textDocument\":{\"uri\":\"" + client_t::json_escape(uri) + "\"},\"position\":" + position_json(p) + "}";
		}
	}

	// ==================
	// = Static helpers =
	// ==================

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
		// Only the root scope matters, and it must match on a whole scope segment so that
		// "source.c" does not claim "source.css" or "source.cs".
		std::string root = scope.substr(0, scope.find(' '));
		static struct { char const* prefix; char const* language; } const table[] = {
			{ "source.c++",  "cpp"             },
			{ "source.c",    "c"               },
			{ "source.objc", "objective-c"     },
			{ "source.rust", "rust"            },
			{ "source.python", "python"        },
			{ "source.tsx",  "typescriptreact" },
			{ "source.ts",   "typescript"      },
			{ "source.jsx",  "javascriptreact" },
			{ "source.js.jsx", "javascriptreact" },
			{ "source.js",   "javascript"      },
			{ "source.zig",  "zig"             },
			{ "source.go",   "go"              },
		};

		for(auto const& entry : table)
		{
			std::string prefix = entry.prefix;
			if(root == prefix || root.compare(0, prefix.size() + 1, prefix + ".") == 0)
				return entry.language;
		}
		return "";
	}

	// ==============
	// = Life cycle =
	// ==============

	client_t::client_t (std::string const& command, std::vector<std::string> const& args, std::string const& workspace_root)
		: _command(command), _args(args), _workspace_root(workspace_root)
	{
	}

	client_t::~client_t ()
	{
		stop();
	}

	bool client_t::is_running () const
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _state == state_t::starting || _state == state_t::running;
	}

	client_t::state_t client_t::state () const
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _state;
	}

	void client_t::set_state_handler (state_cb_t cb)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_state_cb = std::move(cb);
	}

	void client_t::set_notification_handler (notification_cb_t cb)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_notification_cb = std::move(cb);
	}

	void client_t::set_state (state_t new_state)
	{
		state_cb_t cb;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			if(_state == new_state)
				return;
			_state = new_state;
			cb = _state_cb;
		}
		if(cb)
			cb(new_state);
	}

	bool client_t::start ()
	{
		std::lock_guard<std::mutex> lifecycle(_lifecycle_mutex);
		{
			std::lock_guard<std::mutex> lock(_mutex);
			if(_state == state_t::starting || _state == state_t::running)
				return true;
			_stopping = false;
		}

		teardown();
		if(!spawn())
		{
			set_state(state_t::failed);
			return false;
		}
		return true;
	}

	bool client_t::spawn ()
	{
		static std::once_flag ignore_sigpipe;
		std::call_once(ignore_sigpipe, []{ signal(SIGPIPE, SIG_IGN); });

		std::string path = resolve_command(_command);
		if(path.empty())
			return false;

		int in_pipe[2], out_pipe[2];
		if(pipe(in_pipe) != 0)
			return false;
		if(pipe(out_pipe) != 0)
		{
			close(in_pipe[0]);
			close(in_pipe[1]);
			return false;
		}

		fcntl(in_pipe[1], F_SETFD, FD_CLOEXEC);
		fcntl(out_pipe[0], F_SETFD, FD_CLOEXEC);

		posix_spawn_file_actions_t actions;
		posix_spawn_file_actions_init(&actions);
		posix_spawn_file_actions_adddup2(&actions, in_pipe[0], STDIN_FILENO);
		posix_spawn_file_actions_adddup2(&actions, out_pipe[1], STDOUT_FILENO);
		posix_spawn_file_actions_addclose(&actions, in_pipe[0]);
		posix_spawn_file_actions_addclose(&actions, out_pipe[1]);

		struct stat st;
		if(!_workspace_root.empty() && stat(_workspace_root.c_str(), &st) == 0 && S_ISDIR(st.st_mode))
			posix_spawn_file_actions_addchdir_np(&actions, _workspace_root.c_str());

		std::vector<char*> argv;
		argv.push_back(const_cast<char*>(_command.c_str()));
		for(auto const& a : _args)
			argv.push_back(const_cast<char*>(a.c_str()));
		argv.push_back(nullptr);

		std::vector<std::string> env_storage;
		for(char** e = environ; e && *e; ++e)
		{
			if(strncmp(*e, "PATH=", 5) != 0)
				env_storage.push_back(*e);
		}
		env_storage.push_back("PATH=" + extended_path());
		std::vector<char*> envp;
		for(auto& s : env_storage)
			envp.push_back(const_cast<char*>(s.c_str()));
		envp.push_back(nullptr);

		pid_t pid = -1;
		int err = posix_spawn(&pid, path.c_str(), &actions, nullptr, argv.data(), envp.data());
		posix_spawn_file_actions_destroy(&actions);

		close(in_pipe[0]);
		close(out_pipe[1]);

		if(err != 0)
		{
			close(in_pipe[1]);
			close(out_pipe[0]);
			return false;
		}

		{
			std::lock_guard<std::mutex> lock(_mutex);
			_pid = pid;
			_stdin_fd = in_pipe[1];
			_stdout_fd = out_pipe[0];
			_outbox.clear();
			_writer_done = false;
			_initialized = false;
			_incremental = false;
			_starts.push_back(std::chrono::steady_clock::now());
		}
		_reader_quit = false;

		set_state(state_t::starting);
		_write_thread = std::thread(&client_t::write_loop, this);
		_read_thread  = std::thread(&client_t::read_loop, this);
		return true;
	}

	// Stops the I/O threads and reaps the child. Callers hold _lifecycle_mutex (or are the destructor).
	void client_t::teardown ()
	{
		{
			std::lock_guard<std::mutex> lock(_mutex);
			_writer_done = true;
		}
		_cv.notify_all();

		// Give the server a moment to act on a queued "exit", then insist.
		if(_pid > 0)
		{
			int status = 0;
			bool reaped = false;
			for(int i = 0; i < 50 && !reaped; ++i)
			{
				reaped = waitpid(_pid, &status, WNOHANG) != 0;
				if(!reaped)
					usleep(20 * 1000);
			}

			if(!reaped)
			{
				kill(_pid, SIGTERM);
				for(int i = 0; i < 50 && !reaped; ++i)
				{
					reaped = waitpid(_pid, &status, WNOHANG) != 0;
					if(!reaped)
						usleep(20 * 1000);
				}
			}

			if(!reaped)
			{
				kill(_pid, SIGKILL);
				waitpid(_pid, &status, 0);
			}
			_pid = -1;
		}

		if(_write_thread.joinable())
			_write_thread.join(); // EPIPE ends a blocked write once the child is gone
		if(_stdin_fd >= 0)
		{
			close(_stdin_fd);
			_stdin_fd = -1;
		}

		_reader_quit = true;
		if(_read_thread.joinable())
			_read_thread.join();
		if(_stdout_fd >= 0)
		{
			close(_stdout_fd);
			_stdout_fd = -1;
		}

		fail_pending("server stopped");
	}

	void client_t::stop ()
	{
		std::lock_guard<std::mutex> lifecycle(_lifecycle_mutex);

		bool was_running;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			if(_state == state_t::stopped && _pid <= 0)
				return;
			was_running = _state == state_t::running && _initialized;
			_stopping = true;
		}

		if(was_running)
		{
			auto done = std::make_shared<std::atomic<bool>>(false);
			send_request_impl("shutdown", "null", [this, done](std::string const&){
				done->store(true);
				_cv.notify_all();
			}, true);

			std::unique_lock<std::mutex> lock(_mutex);
			_cv.wait_for(lock, std::chrono::milliseconds(1500), [&]{ return done->load(); });
			lock.unlock();

			send_notification_impl("exit", "null", true);
		}

		teardown();
		{
			std::lock_guard<std::mutex> lock(_mutex);
			_initialized = false;
		}
		set_state(state_t::stopped);
	}

	// Restarts a crashed server in place and replays open documents. Returns whether the
	// server is (or is becoming) available.
	bool client_t::ensure_running ()
	{
		{
			std::lock_guard<std::mutex> lock(_mutex);
			if(_state == state_t::starting || _state == state_t::running)
				return true;
			if(_state != state_t::crashed || _stopping)
				return false;
		}

		// Never restart from a callback on the reader thread; the next call from elsewhere will.
		if(std::this_thread::get_id() == _read_thread.get_id())
			return false;

		std::lock_guard<std::mutex> lifecycle(_lifecycle_mutex);
		bool too_many_restarts = false;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			if(_state != state_t::crashed || _stopping)
				return _state == state_t::starting || _state == state_t::running;

			auto now = std::chrono::steady_clock::now();
			while(!_starts.empty() && now - _starts.front() > std::chrono::seconds(60))
				_starts.erase(_starts.begin());
			too_many_restarts = _starts.size() >= 5;
		}

		if(too_many_restarts) // give up until the manager creates a fresh client
		{
			set_state(state_t::failed);
			return false;
		}

		teardown();
		if(!spawn())
		{
			set_state(state_t::failed);
			return false;
		}

		initialize();
		return true;
	}

	void client_t::initialize (std::function<void(bool ok)> cb)
	{
		std::string root_uri = _workspace_root.empty() ? "null" : ("\"" + json_escape(file_uri(_workspace_root)) + "\"");
		std::string folders = "null";
		if(!_workspace_root.empty())
		{
			std::string name = _workspace_root;
			while(name.size() > 1 && name.back() == '/')
				name.pop_back();
			size_t slash = name.rfind('/');
			if(slash != std::string::npos && slash + 1 < name.size())
				name = name.substr(slash + 1);
			folders = "[{\"uri\":" + root_uri + ",\"name\":\"" + json_escape(name) + "\"}]";
		}

		std::string params = "{\"processId\":" + std::to_string(getpid())
			+ ",\"clientInfo\":{\"name\":\"TextMate\"}"
			+ ",\"rootUri\":" + root_uri
			+ ",\"workspaceFolders\":" + folders
			+ ",\"capabilities\":{"
				"\"general\":{\"positionEncodings\":[\"utf-16\"]},"
				"\"workspace\":{\"workspaceFolders\":true,\"configuration\":true},"
				"\"textDocument\":{"
					"\"synchronization\":{\"didSave\":true,\"dynamicRegistration\":false},"
					"\"completion\":{\"completionItem\":{\"snippetSupport\":false,\"documentationFormat\":[\"markdown\",\"plaintext\"]}},"
					"\"hover\":{\"contentFormat\":[\"markdown\",\"plaintext\"]},"
					"\"definition\":{\"linkSupport\":true},"
					"\"references\":{},"
					"\"documentSymbol\":{\"hierarchicalDocumentSymbolSupport\":true},"
					"\"semanticTokens\":{\"requests\":{\"full\":true},\"tokenTypes\":[\"namespace\",\"type\",\"class\",\"enum\",\"interface\",\"struct\",\"typeParameter\",\"parameter\",\"variable\",\"property\",\"enumMember\",\"function\",\"method\",\"macro\",\"keyword\",\"comment\",\"string\",\"number\",\"regexp\",\"operator\"],\"tokenModifiers\":[],\"formats\":[\"relative\"]},"
					"\"publishDiagnostics\":{\"relatedInformation\":false}"
				"}}}";

		send_request_impl("initialize", params, [this, cb](std::string const& response_json){
			bool ok = on_initialized(response_json);
			if(cb)
				cb(ok);
		}, true);
	}

	bool client_t::on_initialized (std::string const& response_json)
	{
		json::value_t root;
		bool ok = json::parse(response_json, root) && !root.has("error") && root.has("result");
		if(!ok)
		{
			bool still_starting;
			{
				std::lock_guard<std::mutex> lock(_mutex);
				still_starting = _state == state_t::starting && !_stopping;
			}
			if(still_starting)
				set_state(state_t::failed);
			return false;
		}

		json::value_t const& caps = root["result"]["capabilities"];
		json::value_t const& sync = caps["textDocumentSync"];
		int kind = sync.is_number() ? sync.integer() : sync["change"].integer();

		json::value_t const& doc_sym = caps["documentSymbolProvider"];
		bool supports_symbols = doc_sym.is_bool() ? doc_sym.flag() : doc_sym.is_object();

		json::value_t const& sem = caps["semanticTokensProvider"];
		bool supports_semantic = false;
		std::vector<std::string> semantic_types;
		if(sem.is_object())
		{
			json::value_t const& full = sem["full"];
			supports_semantic = full.is_bool() ? full.flag() : full.is_object();
			for(auto const& t : sem["legend"]["tokenTypes"].array)
			{
				if(t.is_string())
					semantic_types.push_back(t.string);
			}
		}

		{
			std::lock_guard<std::mutex> lock(_mutex);
			if(_stopping)
				return false;

			_incremental = kind == 2;
			_supports_document_symbols = supports_symbols;
			_supports_semantic_tokens = supports_semantic && !semantic_types.empty();
			_semantic_token_types = std::move(semantic_types);
			_initialized = true;
			enqueue_locked("{\"jsonrpc\":\"2.0\",\"method\":\"initialized\",\"params\":{}}");

			// Everything opened before (or during) initialization, and after a restart.
			for(auto const& pair : _open_documents)
			{
				enqueue_locked("{\"jsonrpc\":\"2.0\",\"method\":\"textDocument/didOpen\",\"params\":{\"textDocument\":{\"uri\":\""
					+ json_escape(pair.first) + "\",\"languageId\":\"" + json_escape(pair.second.language_id)
					+ "\",\"version\":" + std::to_string(pair.second.version)
					+ ",\"text\":\"" + json_escape(pair.second.text) + "\"}}}");
			}
		}

		set_state(state_t::running);
		return true;
	}

	// ==============
	// = Documents  =
	// ==============

	// Applies a change to the document mirror and, when the server is ready, queues the matching
	// notification, atomically with respect to initialization and replay: a document is announced
	// either by this call or by the replay after initialization, never both and never neither.
	void client_t::document_op (std::function<bool(std::string& method, std::string& params)> mutate_and_build)
	{
		bool restart = false;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			std::string method, params;
			if(!mutate_and_build(method, params))
				return;

			if(_initialized)
				enqueue_locked("{\"jsonrpc\":\"2.0\",\"method\":\"" + method + "\",\"params\":" + params + "}");
			else
				restart = _state == state_t::crashed;
		}

		if(restart)
			ensure_running();
	}

	void client_t::did_open (std::string const& uri, std::string const& language_id, int version, std::string const& text)
	{
		document_op([&](std::string& method, std::string& params){
			_open_documents[uri] = { language_id, version, text };
			method = "textDocument/didOpen";
			params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri)
				+ "\",\"languageId\":\"" + json_escape(language_id)
				+ "\",\"version\":" + std::to_string(version)
				+ ",\"text\":\"" + json_escape(text) + "\"}}";
			return true;
		});
	}

	void client_t::did_change (std::string const& uri, int version, std::string const& text)
	{
		document_op([&](std::string& method, std::string& params){
			auto it = _open_documents.find(uri);
			if(it == _open_documents.end())
				return false;
			it->second.version = version;
			it->second.text = text;
			method = "textDocument/didChange";
			params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri)
				+ "\",\"version\":" + std::to_string(version)
				+ "},\"contentChanges\":[{\"text\":\"" + json_escape(text) + "\"}]}";
			return true;
		});
	}

	bool client_t::supports_incremental_sync () const
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _incremental;
	}

	size_t client_t::document_size (std::string const& uri) const
	{
		std::lock_guard<std::mutex> lock(_mutex);
		auto it = _open_documents.find(uri);
		return it == _open_documents.end() ? SIZE_MAX : it->second.text.size();
	}

	void client_t::did_change_incremental (std::string const& uri, int version, std::vector<text_change_t> const& changes)
	{
		document_op([&](std::string& method, std::string& params){
			auto it = _open_documents.find(uri);
			if(it == _open_documents.end())
				return false;

			// Keep our mirror in sync regardless of what we send.
			for(auto const& change : changes)
				apply_range_change(it->second.text, change.start.line, change.start.character, change.end.line, change.end.character, change.text);
			it->second.version = version;

			method = "textDocument/didChange";
			if(_incremental)
			{
				std::string array;
				for(auto const& change : changes)
				{
					if(!array.empty())
						array += ",";
					array += "{\"range\":{\"start\":" + position_json(change.start) + ",\"end\":" + position_json(change.end)
						+ "},\"text\":\"" + json_escape(change.text) + "\"}";
				}
				params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri) + "\",\"version\":" + std::to_string(version)
					+ "},\"contentChanges\":[" + array + "]}";
			}
			else
			{
				params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri) + "\",\"version\":" + std::to_string(version)
					+ "},\"contentChanges\":[{\"text\":\"" + json_escape(it->second.text) + "\"}]}";
			}
			return true;
		});
	}

	void client_t::did_save (std::string const& uri)
	{
		document_op([&](std::string& method, std::string& params){
			if(_open_documents.find(uri) == _open_documents.end())
				return false;
			method = "textDocument/didSave";
			params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri) + "\"}}";
			return true;
		});
	}

	void client_t::did_close (std::string const& uri)
	{
		document_op([&](std::string& method, std::string& params){
			if(_open_documents.erase(uri) == 0)
				return false;
			method = "textDocument/didClose";
			params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri) + "\"}}";
			return true;
		});
		diagnostics_store_t::shared().clear(uri);
	}

	// ============
	// = Requests =
	// ============

	void client_t::completion (std::string const& uri, position_t position, std::string const& trigger_character, std::function<void(completion_list_t const&)> cb)
	{
		std::string params = text_document_position_params(uri, position);
		params.pop_back();
		params += trigger_character.empty()
			? ",\"context\":{\"triggerKind\":1}}"
			: ",\"context\":{\"triggerKind\":2,\"triggerCharacter\":\"" + json_escape(trigger_character) + "\"}}";

		send_request("textDocument/completion", params, [cb](std::string const& response){
			if(cb)
				cb(parse_completion_response(response));
		});
	}

	void client_t::hover (std::string const& uri, position_t position, std::function<void(hover_t const&)> cb)
	{
		send_request("textDocument/hover", text_document_position_params(uri, position), [cb](std::string const& response){
			if(cb)
				cb(parse_hover_response(response));
		});
	}

	void client_t::definition (std::string const& uri, position_t position, std::function<void(std::vector<location_t> const&)> cb)
	{
		send_request("textDocument/definition", text_document_position_params(uri, position), [cb](std::string const& response){
			if(cb)
				cb(parse_locations_response(response));
		});
	}

	void client_t::references (std::string const& uri, position_t position, std::function<void(std::vector<location_t> const&)> cb)
	{
		std::string params = text_document_position_params(uri, position);
		params.pop_back();
		params += ",\"context\":{\"includeDeclaration\":true}}";

		send_request("textDocument/references", params, [cb](std::string const& response){
			if(cb)
				cb(parse_locations_response(response));
		});
	}

	bool client_t::supports_document_symbols () const
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _supports_document_symbols;
	}

	bool client_t::supports_semantic_tokens () const
	{
		std::lock_guard<std::mutex> lock(_mutex);
		return _supports_semantic_tokens;
	}

	void client_t::document_symbols (std::string const& uri, std::function<void(std::vector<document_symbol_t> const&)> cb)
	{
		std::string params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri) + "\"}}";
		send_request("textDocument/documentSymbol", params, [cb](std::string const& response){
			if(cb)
				cb(parse_document_symbols_response(response));
		});
	}

	void client_t::semantic_tokens_full (std::string const& uri, std::function<void(std::vector<semantic_token_t> const&)> cb)
	{
		std::vector<std::string> legend;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			legend = _semantic_token_types;
		}
		std::string params = "{\"textDocument\":{\"uri\":\"" + json_escape(uri) + "\"}}";
		send_request("textDocument/semanticTokens/full", params, [cb, legend = std::move(legend)](std::string const& response){
			if(cb)
				cb(parse_semantic_tokens_response(response, legend));
		});
	}

	// ===========
	// = Generic =
	// ===========

	int client_t::send_request (std::string const& method, std::string const& params_json, response_cb_t cb)
	{
		bool initialized;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			initialized = _initialized;
		}
		if(!initialized)
			ensure_running(); // revives a crashed server for the next request; this one still fails

		return send_request_impl(method, params_json, std::move(cb), false);
	}

	void client_t::send_notification (std::string const& method, std::string const& params_json)
	{
		send_notification_impl(method, params_json, false);
	}

	int client_t::send_request_impl (std::string const& method, std::string const& params_json, response_cb_t cb, bool lifecycle)
	{
		int id;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			if(lifecycle ? (_pid <= 0) : !_initialized)
			{
				id = -1;
			}
			else
			{
				id = _next_id++;
				if(cb)
					_pending[id] = std::move(cb);
				enqueue_locked("{\"jsonrpc\":\"2.0\",\"id\":" + std::to_string(id)
					+ ",\"method\":\"" + method + "\",\"params\":" + params_json + "}");
				return id;
			}
		}

		if(cb)
			cb(error_response(0, "language server is not running"));
		return -1;
	}

	void client_t::send_notification_impl (std::string const& method, std::string const& params_json, bool lifecycle)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		if(lifecycle ? (_pid <= 0) : !_initialized)
			return;
		enqueue_locked("{\"jsonrpc\":\"2.0\",\"method\":\"" + method + "\",\"params\":" + params_json + "}");
	}

	void client_t::send_response (std::string const& id_json, std::string const& result_json)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		enqueue_locked("{\"jsonrpc\":\"2.0\",\"id\":" + id_json + ",\"result\":" + result_json + "}");
	}

	void client_t::send_error_response (std::string const& id_json, int code, std::string const& message)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		enqueue_locked("{\"jsonrpc\":\"2.0\",\"id\":" + id_json + ",\"error\":{\"code\":" + std::to_string(code)
			+ ",\"message\":\"" + json_escape(message) + "\"}}");
	}

	void client_t::enqueue_locked (std::string const& payload)
	{
		_outbox.push_back(encode_message(payload));
		_cv.notify_all();
	}

	// ===========
	// = Threads =
	// ===========

	void client_t::write_loop ()
	{
		bool broken = false;
		while(true)
		{
			std::string frame;
			{
				std::unique_lock<std::mutex> lock(_mutex);
				_cv.wait(lock, [&]{ return !_outbox.empty() || _writer_done; });
				if(_outbox.empty())
					break;
				frame = std::move(_outbox.front());
				_outbox.pop_front();
			}

			size_t written = 0;
			while(!broken && written < frame.size())
			{
				ssize_t n = write(_stdin_fd, frame.data() + written, frame.size() - written);
				if(n < 0 && errno == EINTR)
					continue;
				if(n <= 0)
				{
					broken = true; // server went away; read_loop reports the crash
					break;
				}
				written += static_cast<size_t>(n);
			}
		}
	}

	void client_t::read_loop ()
	{
		frame_parser_t parser;
		char buf[65536];
		while(true)
		{
			struct pollfd pfd = { _stdout_fd, POLLIN, 0 };
			int rc = poll(&pfd, 1, 200);
			if(rc == 0)
			{
				if(_reader_quit)
					break;
				continue;
			}
			if(rc < 0)
			{
				if(errno == EINTR)
					continue;
				break;
			}

			ssize_t n = read(_stdout_fd, buf, sizeof(buf));
			if(n < 0 && errno == EINTR)
				continue;
			if(n <= 0)
				break;

			parser.append(buf, static_cast<size_t>(n));
			for(auto const& msg : parser.take_messages())
				dispatch_message(msg);
		}

		bool crashed = false;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			if(!_stopping && !_reader_quit && (_state == state_t::starting || _state == state_t::running))
			{
				crashed = true;
				_initialized = false;
			}
		}

		if(crashed)
		{
			set_state(state_t::crashed);
			fail_pending("language server exited unexpectedly");
		}
	}

	void client_t::fail_pending (std::string const& message)
	{
		std::map<int, response_cb_t> pending;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			pending.swap(_pending);
		}
		for(auto& pair : pending)
		{
			if(pair.second)
				pair.second(error_response(pair.first, message));
		}
	}

	void client_t::dispatch_message (std::string const& text)
	{
		json::value_t root;
		if(!json::parse(text, root) || !root.is_object())
			return;

		bool has_method = root["method"].is_string();
		bool has_id     = root.has("id") && !root["id"].is_null();

		if(has_method && has_id) // request from the server
		{
			std::string method = root["method"].string;
			std::string id = id_to_json(root["id"]);

			if(method == "workspace/configuration")
			{
				std::string result = "[";
				for(size_t i = 0; i < root["params"]["items"].size(); ++i)
					result += i ? ",null" : "null";
				send_response(id, result + "]");
			}
			else if(method == "client/registerCapability" || method == "client/unregisterCapability"
				|| method == "window/workDoneProgress/create" || method == "window/showMessageRequest"
				|| method == "workspace/workspaceFolders")
			{
				send_response(id, "null");
			}
			else
			{
				send_error_response(id, -32601, "method not supported: " + method);
			}
			return;
		}

		if(has_method) // notification
		{
			notification_cb_t cb;
			{
				std::lock_guard<std::mutex> lock(_mutex);
				cb = _notification_cb;
			}
			if(cb)
				cb(root["method"].string, text);
			return;
		}

		if(has_id && root["id"].is_number()) // response
		{
			int id = root["id"].integer();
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
				cb(text);
		}
	}
}
