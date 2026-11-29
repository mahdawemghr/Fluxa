# Skills installed for Fluxa

| Skill | Type | Source | Why | Installed |
| --- | --- | --- | --- | --- |
| `qt-qml` | skill | github.com/theqtcompanyrnd/agent-skills (official Qt Company, BSD-3 / Qt commercial) | QML best practices when writing or changing QML (file structure, imports, bindings, performance). Needed for M6 (UI). | 2026-11-29 |
| `qt-qml-review` | skill | same repo | Reviews QML against a checklist; includes a local `qmllint` wrapper script (reads files only). | 2026-11-29 |

Security read before install: no downloads, no network calls, no secrets access, no git commands in either skill.
The review skill's script (`references/lint-scripts/qt_qml_lint.py`) only runs `qmllint` from the local Qt install.

## Considered, not installed
- `cpp-pro` (jeffallan): forces C++20/23 and "no raw new/delete", which fights Chiaki-ng's C-heavy and Qt-parent-ownership style.
- `cmake`, `msvc-cl` (mohitmishra786): generic, low value over what Claude already knows.
- Vulkan, FFmpeg skills: all tiny (under 10 installs) or about video editing, not decoding/streaming. Not vetted, not installed.

## Update / check
`npx skills check`, `npx skills update`. Commit `.claude/skills/`, `skills-lock.json` and `.squad/`.
