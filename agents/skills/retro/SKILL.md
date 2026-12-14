---
name: "retro"
description: "Retrospect the current session and capture reusable learnings into agents/rules/ files. Use when the user says 'retro', 'retrospect', 'session review', 'what did we learn', or at the end of a work session when patterns, pitfalls, or conventions were discovered."
---

# Session Retrospective

Review what was done in the current session, identify reusable patterns and pitfalls, and persist them into `agents/rules/` files so future sessions benefit.

For what to record, how to write it, and what to skip, see [documentation_memory.rules.md](../../rules/documentation_memory.rules.md).

## Workflow

1. **Gather Session Context:** inspect `git log --oneline -20`, `git diff --stat`, and conversation history for root causes, newly discovered Wine/CoreAudio quirks, or design trade-offs.
2. **Filter for Rule-Worthy Learnings:** keep pitfalls, RT constraints, ABI invariants, and Wine behavioral caveats; skip code-derivable facts and one-off obvious fixes.
3. **Identify Target Rule File:** list `agents/rules/*.rules.md` and prefer extending an existing rule file over creating a new one.
4. **Write Concisely (English only):** keep each new section under ~30 lines with concrete problem, code/command, and rationale.
5. **Verify:** re-read edited rules and run `git diff --check`.
