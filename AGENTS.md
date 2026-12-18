# For AI agents

Kalagas takes Android apps apart, translates them, rebuilds them, and can port them to the web.

**Using it on an app**: start with [`skills/kalagas-start/SKILL.md`](skills/kalagas-start/SKILL.md). Run commands as `python -m kalagas ...` from this folder; nothing needs installing first. Add `--json` for structured output. Exit code 0 is success, 1 means problems were found, 2 means the command could not run.

**Changing Kalagas itself**

- Core code uses the Python standard library only. Optional packages are imported inside the function that needs them.
- Engines live in `kalagas/data/engines.json`, tools in `kalagas/data/tools.json`. Most additions are data, not code. Pin exact versions and link GitHub releases.
- After changing a data file, run `python scripts/make_docs.py`.
- The recompiler is in `rust/`, and its C runtime in `kalagas/templates/lift/`. After changing either, run `python tests/lift/check_instructions.py`. Read `docs/LIFT.md` first.
- Keep `docs/FEATURES.md` and `docs/STATUS.md` honest: "Done" means you tested it.
- Every archive path goes through `package.safe_join`. Treat all app content as hostile input.
- Raise `KalagasError` with a message that says what to do next.
- Run `python -m unittest discover -s tests`. With Emscripten on PATH it also compiles and runs the JNI bridge.
- Do not add anything that removes copy protection, licence checks, payments or online-game safeguards.
- Never commit an app, its assets or its decompiled code. Test fixtures must be original.
