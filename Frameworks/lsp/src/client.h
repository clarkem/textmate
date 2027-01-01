#ifndef LSP_CLIENT_H_INCLUDED
#define LSP_CLIENT_H_INCLUDED

#include "features.h"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <sys/types.h>
#include <thread>
#include <vector>

namespace lsp
{
	// One language server process, talking JSON-RPC 2.0 over stdio.
	//
	// Threading: all callbacks (response, notification, state) are invoked on the client's
	// reader thread. UI code must hop to the main thread. All send_*/did_*/request methods
	// may be called from any thread.
	//
	// Crash handling: when the server exits unexpectedly the client enters state `crashed`.
	// The next did_*/request call transparently restarts it (at most 5 times per minute,
	// then state `failed`) and re-opens all documents from its own copy of their text, so
	// callers holding on to a shared_ptr<client_t> keep working across restarts.
	struct client_t
	{
		enum class state_t { stopped, starting, running, crashed, failed };

		using notification_cb_t = std::function<void(std::string const& method, std::string const& params_json)>;
		using response_cb_t     = std::function<void(std::string const& response_json)>;
		using state_cb_t        = std::function<void(state_t state)>;

		struct text_change_t
		{
			position_t start;
			position_t end;
			std::string text;
		};

		client_t (std::string const& command, std::vector<std::string> const& args, std::string const& workspace_root);
		~client_t ();

		bool start ();
		void stop ();
		bool is_running () const;
		state_t state () const;
		void set_state_handler (state_cb_t cb);

		void initialize (std::function<void(bool ok)> cb = nullptr);

		// ============
		// = Document =
		// ============

		void did_open (std::string const& uri, std::string const& language_id, int version, std::string const& text);
		void did_change (std::string const& uri, int version, std::string const& text); // full-document sync
		void did_save (std::string const& uri);
		void did_close (std::string const& uri);

		// Incremental sync. Falls back to a full-document change (computed from the client's
		// mirror of the text) when the server only supports full sync.
		bool supports_incremental_sync () const;

		// Size in bytes of the client's mirror of a document, or SIZE_MAX if the document isn't open.
		// Callers can compare it with their own buffer size to detect a drifted incremental sync.
		size_t document_size (std::string const& uri) const;
		void did_change_incremental (std::string const& uri, int version, std::vector<text_change_t> const& changes);

		// ============
		// = Requests =
		// ============

		// Positions are LSP positions (zero-based line, UTF-16 column).
		// Callbacks always fire exactly once, with an empty/invalid result on error.
		void completion (std::string const& uri, position_t position, std::string const& trigger_character, std::function<void(completion_list_t const&)> cb);
		void hover (std::string const& uri, position_t position, std::function<void(hover_t const&)> cb);
		void definition (std::string const& uri, position_t position, std::function<void(std::vector<location_t> const&)> cb);
		void references (std::string const& uri, position_t position, std::function<void(std::vector<location_t> const&)> cb);
		void document_symbols (std::string const& uri, std::function<void(std::vector<document_symbol_t> const&)> cb);
		void semantic_tokens_full (std::string const& uri, std::function<void(std::vector<semantic_token_t> const&)> cb);
		bool supports_document_symbols () const;
		bool supports_semantic_tokens () const;

		// ===========
		// = Generic =
		// ===========

		static std::string json_escape (std::string const& s);
		static std::string language_id_for_scope (std::string const& scope);

		// Returns the request id, or -1 when the request could not be sent (cb is then called with an error).
		int send_request (std::string const& method, std::string const& params_json, response_cb_t cb = nullptr);
		void send_notification (std::string const& method, std::string const& params_json);
		void set_notification_handler (notification_cb_t cb);

	private:
		struct open_document_t
		{
			std::string language_id;
			int version = 0;
			std::string text;
		};

		bool spawn ();
		void teardown ();
		bool ensure_running ();
		void set_state (state_t new_state);

		int send_request_impl (std::string const& method, std::string const& params_json, response_cb_t cb, bool lifecycle);
		void send_notification_impl (std::string const& method, std::string const& params_json, bool lifecycle);
		void send_response (std::string const& id_json, std::string const& result_json);
		void send_error_response (std::string const& id_json, int code, std::string const& message);
		void enqueue_locked (std::string const& payload);
		bool on_initialized (std::string const& response_json);
		void document_op (std::function<bool(std::string& method, std::string& params)> mutate_and_build);

		void read_loop ();
		void write_loop ();
		void dispatch_message (std::string const& json);
		void fail_pending (std::string const& message);

		std::string _command;
		std::vector<std::string> _args;
		std::string _workspace_root;

		pid_t _pid = -1;
		int _stdin_fd = -1;
		int _stdout_fd = -1;

		mutable std::mutex _mutex;
		std::mutex _lifecycle_mutex; // serializes start / stop / restart
		std::condition_variable _cv;
		std::thread _read_thread;
		std::thread _write_thread;
		std::deque<std::string> _outbox;
		bool _writer_done = false;
		std::atomic<bool> _reader_quit{false};

		int _next_id = 1;
		std::map<int, response_cb_t> _pending;
		state_t _state = state_t::stopped;
		bool _initialized = false;
		bool _stopping = false;
		bool _incremental = false;
		bool _supports_document_symbols = false;
		bool _supports_semantic_tokens = false;
		std::vector<std::string> _semantic_token_types;
		std::map<std::string, open_document_t> _open_documents;
		std::vector<std::chrono::steady_clock::time_point> _starts;

		notification_cb_t _notification_cb;
		state_cb_t _state_cb;
	};
}

#endif
