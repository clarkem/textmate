TextMate 2 — Agent Instructions


Build System (rave + Ninja)

• This repo uses a custom Ruby build generator (bin/rave) that outputs build.ninja. Do not migrate to CMake or Xcode unless explicitly requested.
• Configure: ./configure (or ./configure && ninja when target files change).
• Full App Build: ninja TextMate (outputs build/Applications/TextMate/TextMate.app).
• Fast Sub-Library Tests: Prefer building and running targeted library tests before building the full .app bundle (e.g., ninja text/test, ninja OakAppKit/test, ninja document/test).
• Build Configuration Files: Each framework/library defines its sources, dependencies, and flags in a target file (Ruby DSL parsed by bin/rave).

Key Directory Layout

• Applications/TextMate/ — Main app entry point, app delegate, and bundle packaging.
• Frameworks/ — Modular C++14/17 and Objective-C++ libraries:
	• OakTextView/ — Core text view, gutter, and rendering.
	• OakAppKit/ — Custom macOS AppKit controls and UI helpers.
	• document/ — Document loading, encoding, and file watching.
	• buffer/ & text/ — Core text buffer (ng::buffer_t), undo stack, and indexing.
	• scm/ — Git/SCM status integration.
	• bundles/ — .tmbundle loading, scopes, and grammars.
• bin/rave — Build file generator.
• Shared/PCH/ — Precompiled headers.

Coding & Workflow Conventions

• Scope Edits: Keep changes small and isolated to one framework at a time.
• Objective-C++ Caution: This codebase mixes C++ value types/smart pointers with Objective-C ARC. Pay close attention to object lifetimes and thread dispatch when bridging C++ and Cocoa.
• Verification Loop: Always verify edits by running the relevant ninja <framework>/test target first, then ninja TextMate.
• Quota Conservation: Do not scan the entire repository when searching; target specific directories under Frameworks/ or Applications/.
