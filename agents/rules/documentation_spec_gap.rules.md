---
description: Known gap authoring rules for concise active-only divergence tracking in specs/**/gap.md
paths:
  - "specs/**/gap.md"
  - "specs/gap.md"
globs: "specs/**/gap.md"
alwaysApply: false
---

# Known Gaps (`gap.md`)

Read [documentation_spec.rules.md](documentation_spec.rules.md) alongside this rule.

**Purpose:** commit a concise snapshot of verified, **currently open** differences between accepted `requirements.md`/`spec.md` contracts and current implementation or qualification evidence. `gap.md` is not a delivery plan, run log, or history of closed work.

## Rules

- **Require both sides:** every gap row must identify the requirement/spec expectation (`Requirements` column) and the current implementation/evidence shortfall (`Missing work / evidence`).
- **Active only:** remove a row once implementation and verification close the divergence. Qualifying architectural changes belong in `log.md`, not in closed `gap.md` rows.
- **Concise cells:** keep table rows telegraphic (`<= 500` characters per row).
- **Allowed active statuses:** `partial`, `not started`, `ongoing`, `optional`, `implemented (bounded)`. Never leave `✅`, `done`, `closed`, `resolved`, `complete`, `completed`, or bare `implemented` in topic `gap.md` `Status` cells (`audit_specs_hygiene.py --strict-gaps` rejects them).
- **Root vs. topic ownership:** update the owning `specs/<topic>/gap.md` whenever a spec adds a requirement that is not fully evidenced; keep `specs/gap.md` strictly as a root domain rollup.
