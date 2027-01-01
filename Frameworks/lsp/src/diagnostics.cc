#include "diagnostics.h"
#include "json.h"
#include <cstdio>

namespace lsp
{
	diagnostics_store_t& diagnostics_store_t::shared ()
	{
		static diagnostics_store_t instance;
		return instance;
	}

	void diagnostics_store_t::handle_publish_diagnostics (std::string const& text)
	{
		json::value_t root;
		if(!json::parse(text, root))
			return;

		json::value_t const& params = root.has("params") ? root["params"] : root;
		std::string uri = params["uri"].str();
		if(uri.empty())
			return;

		int const version = params["version"].integer(-1); // optional: the document version this publish refers to

		std::vector<diagnostic_t> diags;
		for(auto const& v : params["diagnostics"].array)
		{
			diagnostic_t d;
			d.range.start.line      = v["range"]["start"]["line"].integer();
			d.range.start.character = v["range"]["start"]["character"].integer();
			d.range.end.line        = v["range"]["end"]["line"].integer();
			d.range.end.character   = v["range"]["end"]["character"].integer();
			d.severity = v["severity"].integer(1);
			d.message  = v["message"].str();
			d.source   = v["source"].str();
			if(v["code"].is_string())
			{
				d.code = v["code"].string;
			}
			else if(v["code"].is_number())
			{
				char buf[32];
				snprintf(buf, sizeof(buf), "%d", v["code"].integer());
				d.code = buf;
			}
			diags.push_back(std::move(d));
		}

		update_cb_t cb;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			_by_uri[uri] = std::move(diags);
			_version_by_uri[uri] = version;
			cb = _update_cb;
		}

		if(cb)
			cb(uri);
	}

	std::vector<diagnostic_t> diagnostics_store_t::diagnostics_for (std::string const& uri)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		auto it = _by_uri.find(uri);
		return it != _by_uri.end() ? it->second : std::vector<diagnostic_t>{};
	}

	void diagnostics_store_t::clear (std::string const& uri)
	{
		update_cb_t cb;
		bool had;
		{
			std::lock_guard<std::mutex> lock(_mutex);
			had = _by_uri.erase(uri) > 0;
			_version_by_uri.erase(uri);
			cb = _update_cb;
		}
		if(had && cb)
			cb(uri);
	}

	std::vector<std::string> diagnostics_store_t::uris_with_diagnostics ()
	{
		std::lock_guard<std::mutex> lock(_mutex);
		std::vector<std::string> result;
		for(auto const& pair : _by_uri) // std::map keeps the keys sorted
			if(!pair.second.empty())
				result.push_back(pair.first);
		return result;
	}

	diagnostics_store_t::snapshot_t diagnostics_store_t::snapshot (std::string const& uri)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		snapshot_t result;
		auto it = _by_uri.find(uri);
		if(it != _by_uri.end())
			result.diagnostics = it->second;
		auto vit = _version_by_uri.find(uri);
		if(vit != _version_by_uri.end())
			result.version = vit->second;
		return result;
	}

	int diagnostics_store_t::worst_severity (std::string const& uri)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		auto it = _by_uri.find(uri);
		if(it == _by_uri.end())
			return 0;

		int worst = 0;
		for(auto const& d : it->second)
		{
			if(worst == 0 || d.severity < worst)
				worst = d.severity;
		}
		return worst;
	}

	void diagnostics_store_t::set_update_handler (update_cb_t cb)
	{
		std::lock_guard<std::mutex> lock(_mutex);
		_update_cb = std::move(cb);
	}
}
