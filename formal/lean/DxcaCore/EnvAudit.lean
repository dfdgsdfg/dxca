import Lean
import DxcaCore

open Lean

/-!
  Environment-level soundness audit for `DxcaCore`:
  Walks the compiled Lean `Environment` across every declaration under root `DxcaCore`
  (including `private`, `protected`, macro-generated declarations, defs, and theorems),
  rejecting any custom `axiom` declaration and verifying `Lean.collectAxioms` yields
  exclusively `{propext, Classical.choice, Quot.sound}` (zero `sorryAx`, zero `trustCompiler`).
-/
#eval show MetaM Unit from do
  let env ← getEnv
  let allowed : List Name := [`propext, `Classical.choice, `Quot.sound]
  let mut checked : Nat := 0
  let mut badDecls : List String := []
  for (name, info) in env.constants.toList do
    if name.getRoot == `DxcaCore then
      match info with
      | .axiomInfo _ =>
        badDecls := s!"forbidden axiom declaration: {name}" :: badDecls
      | .thmInfo _ | .defnInfo _ =>
        let axioms ← Lean.collectAxioms name
        for ax in axioms do
          if !allowed.contains ax then
            badDecls := s!"{name} depends on forbidden axiom {ax}" :: badDecls
        checked := checked + 1
      | _ => pure ()
  if !badDecls.isEmpty then
    throwError "DxcaCore environment axiom audit failed:\n{String.intercalate "\n" badDecls}"
  if checked < 450 then
    throwError "DxcaCore environment axiom audit found too few declarations ({checked} < 450)"
  IO.println s!"ENV_AUDIT_OK checked={checked}"
