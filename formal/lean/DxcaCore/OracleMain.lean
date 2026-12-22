import DxcaCore.Oracle.Protocol
import DxcaCore.Oracle.CoreDispatch
import DxcaCore.Oracle.FrontendDispatch
import DxcaCore.Oracle.LoweringDispatch
import DxcaCore.Oracle.ResidualDispatch

/-!
# Executable Lean 4 Differential Oracle (`dxca-core-lean-oracle`)

Line-oriented stdin/stdout protocol used by `dxca-core-lean-differential-spec`
to cross-check production C++ protocols, binary validators, voice graph rules,
and semantic lowering specs against the formally proven Lean 4 specifications.
-/

open DxcaCore.Oracle

private def handleLine (sess : Session) (line : String) : Session × Option String :=
  let toks := (line.trimAscii.toString.splitOn " ").filter (· ≠ "") |>.toArray
  if toks.isEmpty then
    (sess, some "")
  else
    match toks[0]! with
    | "quit" => (sess, none)
    | "ping" => (sess, some "pong")
    | _ =>
      let res? :=
        tryDispatch dispatchCore sess toks <|>
        tryDispatch dispatchFrontend sess toks <|>
        tryDispatch dispatchLowering sess toks <|>
        tryDispatch dispatchResidual sess toks
      res?.getD (sess, some "error unknown_command")

partial def loop (stdin stdout : IO.FS.Stream) (sess : Session) : IO Unit := do
  let line ← stdin.getLine
  if line.isEmpty then
    return ()
  let (sess', resp?) := handleLine sess line
  match resp? with
  | none => return ()
  | some "" => loop stdin stdout sess'
  | some resp =>
    stdout.putStrLn resp
    stdout.flush
    loop stdin stdout sess'

def main : IO Unit := do
  let stdin ← IO.getStdin
  let stdout ← IO.getStdout
  loop stdin stdout initSession
