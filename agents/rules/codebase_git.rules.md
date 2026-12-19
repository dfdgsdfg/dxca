---
description: Commit message conventions and the ADR abstraction boundary between commit bodies and specs/**/log.md
paths:
  - "**/*"
alwaysApply: false
---

# Git Commit Conventions

## Subject Line

Use concise conventional subjects:

- `<type>(<scope>): <imperative summary>` (e.g., `bridge: add SharedCursorTable layout`, `backend(dsp): add cubic resampler`, `docs(specs): clarify dsound wrap rules`)

## Commit Body (Optional)

For non-trivial code or design changes, prefer a concise ADR-style body:

```text
<type>(<scope>): <summary>

- Context: Code path, bug, invariant, or constraint requiring the change.
- Decision: Chosen implementation and why it fits; mention rejected option if relevant.
- Consequences: Effect on callers, RT/epoch ordering, edge cases, or verified tests.
```

- Name affected subsystems, symbols, failure modes, and exact verified test scope.
- Never commit unrelated dirty files; stage explicit paths (`git commit -m ... -- <paths>`).

## Commit Body vs. `specs/**/log.md`

| Boundary | Owns | Does NOT Own |
|---|---|---|
| **Commit body** | Code-level rationale: why this helper/branch/filter was written this way, caller assumptions, verified test scope | Spec-level contract history for trivial refactors |
| **`specs/<topic>/log.md`** | Durable ADR decisions at the contract, PE/Unix/CoreAudio boundary, ABI/wire format, or epoch-lifetime level | Per-commit implementation diffs or routine cleanup diaries |

## Shell-Safe Commit Messages

Use single-quoted heredoc `<<'EOF'` when passing multi-line commit messages in `zsh`/`bash`.
