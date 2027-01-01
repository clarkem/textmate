# Language Server Protocol (LSP) Configuration

TextMate 2 includes built-in LSP support (`Frameworks/lsp`) for diagnostics, hover tooltips, completions, and go-to-definition over stdio JSON-RPC 2.0.

## Preferences UI

Open **Preferences → Language Servers** to:

- Toggle **Enable language servers** (`lspEnabled`).
- Edit **Server overrides** (`lspServers`) as a JSON object. Invalid JSON (or a non-object value) is rejected inline and not saved.

## User Defaults

Settings are stored under the `com.macromates.TextMate` defaults domain (defined in `Frameworks/Preferences/src/Keys.h` and `Keys.mm`, and applied in `Frameworks/document/src/OakDocument.mm`).

| Key | Type | Default | Description |
| --- | --- | --- | --- |
| `lspEnabled` | Boolean | `YES` (`1`) | Enables or disables all language server integration. |
| `lspServers` | String (JSON) | *(unset)* | JSON object mapping LSP language IDs to server override objects (`{"command", "args"}`), or `null` to disable a built-in server. |

### Command-line examples

Enable or disable LSP:

```sh
defaults write com.macromates.TextMate lspEnabled -bool YES
defaults write com.macromates.TextMate lspEnabled -bool NO
```

Override a server (for example, switching Python from `pylsp` to `pyright-langserver`) and disable Zig:

```sh
defaults write com.macromates.TextMate lspServers -string '{
  "python": { "command": "pyright-langserver", "args": ["--stdio"] },
  "zig": null
}'
```

Remove custom overrides and revert to built-in defaults:

```sh
defaults delete com.macromates.TextMate lspServers
```

### `lspServers` schema

- The root value must be a JSON object.
- Each key is an LSP `languageId` (matching the table below).
- Each value is either:
  - An object with a required non-empty string `"command"` and an optional `"args"` array of strings, or
  - `null` to remove the configured server for that language ID.
- Malformed JSON or invalid entries are ignored without modifying the currently loaded table (logged via `NSLog` from `OakDocument.mm`).
- Changes to `lspServers` are picked up when `SetupLanguageServerSupport()` runs (when a document syncs) if the JSON string differs from the previously applied value.

## Per-Project `.tm_properties`

Both keys can also be set per project (or per scope) in `.tm_properties`:

```ini
lspEnabled = false
lspServers = '{"python": {"command": "pyright-langserver", "args": ["--stdio"]}}'
```

When present, `.tm_properties` `lspEnabled` takes precedence over the `NSUserDefaults` value, and `lspServers` overrides are loaded after the global defaults (defined as `kSettingsLSPEnabledKey` and `kSettingsLSPServersKey` in `Frameworks/settings/src/keys.h`).

## Built-in Language Servers

Registered in `manager_t::manager_t()` (`Frameworks/lsp/src/manager.cc`) and matched from the document's root TextMate scope in `client_t::language_id_for_scope()` (`Frameworks/lsp/src/client.cc`). Root scopes match on whole scope segments (so `source.c` does not match `source.css` or `source.cs`).

| TextMate Root Scope | LSP `languageId` | Default Command | Default Args |
| --- | --- | --- | --- |
| `source.c` | `c` | `clangd` | `[]` |
| `source.c++` | `cpp` | `clangd` | `[]` |
| `source.objc` | `objective-c` | `clangd` | `[]` |
| `source.rust` | `rust` | `rust-analyzer` | `[]` |
| `source.python` | `python` | `pylsp` | `[]` |
| `source.tsx` | `typescriptreact` | `typescript-language-server` | `["--stdio"]` |
| `source.ts` | `typescript` | `typescript-language-server` | `["--stdio"]` |
| `source.jsx`, `source.js.jsx` | `javascriptreact` | `typescript-language-server` | `["--stdio"]` |
| `source.js` | `javascript` | `typescript-language-server` | `["--stdio"]` |
| `source.zig` | `zig` | `zls` | `[]` |
| `source.go` | `go` | `gopls` | `[]` |

## Executable Lookup & Workspace Roots

- **Binary search:** Commands containing `/` are checked directly for executability (`access(cmd, X_OK)`). Bare command names are searched in `$PATH` plus:
  - `/opt/homebrew/bin`
  - `/usr/local/bin`
  - `~/.cargo/bin`
  - `~/go/bin`
  - `~/.local/bin`
  - `~/.npm-global/bin`
- **Workspace root:** One server process is started per `(workspaceRoot, languageId)` pair. `lsp::find_workspace_root()` walks up from the file's directory looking for:
  - `.git`, `.hg`
  - `Cargo.toml`, `package.json`, `tsconfig.json`, `go.mod`, `compile_commands.json`
  - `pyproject.toml`, `setup.py`, `build.zig`, `CMakeLists.txt`, `Package.swift`
  - Falls back to the file's own directory if no marker is found.
- **Missing server backoff:** If a configured server fails to launch, TextMate waits 30 seconds before retrying for that `(workspaceRoot, languageId)`.

## Editor Features

- **Status bar:** Displays `LSP: <status>` next to the grammar name (`Starting…`, `Running`, `Restarting…`, `Failed`, or `Not installed`).
- **Diagnostics:** Inline underlines in the editor and severity icons in the gutter (SF Symbols on macOS 11+); clicking a gutter diagnostic icon opens a popover with the messages for that line.
- **Hover:** Shows hover info and matching diagnostics at the hovered location.
- **Completion:** `complete:` queries the language server first and falls back to TextMate's built-in word completion.
- **Go to Definition:** Bound to plain `F12` (and the `goToDefinition:` action) when a document has an active language server URI.
- **Find References:** Bound to `Shift-F12` (and the `findReferences:` action) when a document has an active language server URI; jumps directly for a single result or shows a popup menu for multiple results.
- **Document Symbols:** When the server advertises `documentSymbolProvider`, `OakDocument` requests `textDocument/documentSymbol` (hierarchical or flat) and serves those symbols from `enumerateSymbolsUsingBlock:` (feeding both the status bar symbol popup and the Symbol Chooser), falling back to TextMate grammar symbols when unavailable.
- **Semantic Tokens:** When the server advertises `semanticTokensProvider.full`, `OakDocument` requests `textDocument/semanticTokens/full` and layers mapped TextMate scopes onto `ng::buffer_t::scopes()` (valid only for the matching buffer revision, so stale tokens are never drawn after edits).

## Related Source Files

- [Keys.h](Frameworks/Preferences/src/Keys.h), [Keys.mm](Frameworks/Preferences/src/Keys.mm) — user defaults keys and default values
- [LSPPreferences.mm](Frameworks/Preferences/src/LSPPreferences.mm) — Preferences pane UI
- [manager.h](Frameworks/lsp/src/manager.h), [manager.cc](Frameworks/lsp/src/manager.cc) — server registry, JSON config loader, executable search, workspace root detection
- [client.cc](Frameworks/lsp/src/client.cc) — scope-to-language-ID mapping and JSON-RPC transport
- [OakDocument.mm](Frameworks/document/src/OakDocument.mm) — defaults loading, document sync, and server status
- [OakDocumentView.mm](Frameworks/OakTextView/src/OakDocumentView.mm), [OakTextView.mm](Frameworks/OakTextView/src/OakTextView.mm) — gutter diagnostics, status bar, underlines, hover, completion, and go-to-definition
