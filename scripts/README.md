# Scripts Inventory

Repository automation scripts executed via `scripts/run_python.sh` (uv-owned Python) or POSIX shell:

| Path | Role |
|---|---|
| `scripts/run_python.sh` | Single entry point for running Python inside the locked uv environment. |
| `scripts/check/audit_python_environment.py` | Verifies `.python-version`, `.mise.toml`, `pyproject.toml`, `uv.lock`, and `.venv` parity. |
| `scripts/check/audit_specs_hygiene.py` | Audits `specs/` filenames, YAML frontmatter, relative Markdown links, `specs/index.md` coverage, untracked plans, `log.md` ADR grammar, and `gap.md` rules. |
