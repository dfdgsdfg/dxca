import Lean

/-!
# Lean 4 Kernel-`Expr` -> C++23 `constexpr` Direct Extractor

Ported from `dxmt9`'s `Dxmt9Semantics/Codegen/CppExtract.lean`: compiles
**actual Lean kernel `ConstantInfo.defnInfo.value` (`Lean.Expr`)** directly into
`[[nodiscard]] inline constexpr` C++23 functions at `lake build` elaboration
time.

Guarantees:
1. **Single kernel definition**: The exact `Lean.Expr` over which `DxcaCore`
   theorems are proved is compiled directly into the emitted C++ header.
2. **Compile-time arity & definition check**: Missing constants, non-`def`
   names, arity mismatches, or unsupported constructs fail `lake build`.
3. **Zero runtime overhead**: Emits pure header-only C++23 `constexpr` code with
   zero Lean runtime / `lean_object*` dependency (safe for WoW64 PE DLLs and
   hard-RT `AUHAL` IOProc paths).
4. **Pure proof hygiene**: Imported ONLY by `DxcaCore/CodegenMain.lean`, never
   by `DxcaCore.lean` or any proof module.
5. **Audit traceability**: Every extracted function is stamped with
   `// @lean-extracted: <FullLeanConstName>` for `check_formal_bindings.py`.
-/

namespace DxcaCore.Codegen.CppExtract

open Lean Meta Elab Term

structure ExtractOptions where
  callMap : List (Name × String) := []
  ctorMap : List (Name × String) := []
  structMap : List (Name × String) := []
  wideUint64 : Bool := false

private structure CompileCtx where
  vars : List (FVarId × String × String) := []
  opts : ExtractOptions := {}
  retType : String := ""
  depth : Nat := 0

private def isSignedCppType (ty : String) : Bool :=
  ty == "std::int8_t" || ty == "std::int16_t" || ty == "std::int32_t" ||
  ty == "std::int64_t" || ty == "int8_t" || ty == "int16_t" ||
  ty == "int32_t" || ty == "int64_t" || ty == "int" || ty == "long"

private def isScalarIntCppType (ty : String) : Bool :=
  ty == "std::uint8_t" || ty == "std::uint16_t" || ty == "std::uint32_t" ||
  ty == "std::uint64_t" || ty == "std::int8_t" || ty == "std::int16_t" ||
  ty == "std::int32_t" || ty == "std::int64_t" ||
  ty == "uint8_t" || ty == "uint16_t" || ty == "uint32_t" || ty == "uint64_t" ||
  ty == "int8_t" || ty == "int16_t" || ty == "int32_t" || ty == "int64_t"

private def isNarrowUnsignedCppType (ty : String) : Bool :=
  ty == "std::uint8_t" || ty == "std::uint16_t" || ty == "std::uint32_t" ||
  ty == "uint8_t" || ty == "uint16_t" || ty == "uint32_t"

private def isWide64CppType (ty : String) : Bool :=
  ty == "std::uint64_t" || ty == "uint64_t" ||
  ty == "std::int64_t" || ty == "int64_t"

private def formatNatLit (n : Nat) (signed : Bool) (wide64 : Bool) : String :=
  if signed then
    s!"{n}ll"
  else if wide64 || n > 0xFFFFFFFF then
    s!"{n}ull"
  else
    s!"{n}u"

private partial def extractRawNatLit? (e : Expr) : Option Nat :=
  match e.consumeMData with
  | .lit (.natVal n) => some n
  | _ =>
    let (fn, args) := e.consumeMData.getAppFnArgs
    if fn == ``OfNat.ofNat && args.size >= 2 then
      match args[1]!.consumeMData with
      | .lit (.natVal n) => some n
      | _ => none
    else if fn == ``Nat.zero then
      some 0
    else if fn == ``Nat.succ && args.size == 1 then
      (extractRawNatLit? args[0]!).map (· + 1)
    else
      none

private partial def extractRawIntLit? (e : Expr) : Option Int :=
  let (fn, args) := e.consumeMData.getAppFnArgs
  if fn == ``OfNat.ofNat && args.size >= 2 then
    (extractRawNatLit? args[1]!).map Int.ofNat
  else if fn == ``Int.ofNat && args.size == 1 then
    (extractRawNatLit? args[0]!).map Int.ofNat
  else if fn == ``Int.negSucc && args.size == 1 then
    (extractRawNatLit? args[0]!).map fun n => Int.negSucc n
  else if fn == ``Neg.neg && args.size >= 3 then
    (extractRawIntLit? args[2]!).map (- ·)
  else
    none

private def formatSignedIntLit (k : Int) : String :=
  if k < 0 then s!"({k}ll)" else s!"{k}ll"

private def lookupFVar (vars : List (FVarId × String × String)) (id : FVarId) :
    Option (String × String) :=
  match vars.find? (fun p => p.1 == id) with
  | some (_, name, ty) => some (name, ty)
  | none => none

private def sanitizeLocalName (n : Name) (depth : Nat) : String :=
  let base := match n with
    | .str _ s => s
    | _ => "v"
  let clean := base.replace "'" "_" |>.replace "." "_"
  let clean := if clean.isEmpty || clean == "_" then "v" else clean
  s!"{clean}_{depth}"

private def isCasesOnName (n : Name) : Bool :=
  match n with
  | .str _ "casesOn" => true
  | _ => false

private def isRecName (n : Name) : Bool :=
  match n with
  | .str _ "rec" => true
  | _ => false

/-- Lightweight constructor/projection reduction without unfolding user helpers in `callMap`. -/
private partial def reduceProjAndBeta (ctx : CompileCtx) (fuel : Nat) (e : Expr) : MetaM Expr := do
  if fuel == 0 then return e
  let e := e.consumeMData.headBeta
  match e with
  | .app .. =>
    if e.getAppFn.consumeMData.isLambda then
      return ← reduceProjAndBeta ctx (fuel - 1) (e.getAppFn.consumeMData.beta e.getAppArgs)
    let (fnName, args) := e.getAppFnArgs
    if (fnName == ``Eq.ndrec || fnName == ``Eq.rec || fnName == ``Eq.ndrec_symm) && args.size >= 6 then
      let inner := args[3]!
      let extra := args.extract 6 args.size
      return ← reduceProjAndBeta ctx (fuel - 1) (inner.beta extra)
    let fn := e.getAppFn.consumeMData
    if fn.isProj then
      let fn' ← reduceProjAndBeta ctx (fuel - 1) fn
      if fn' != fn then
        return ← reduceProjAndBeta ctx (fuel - 1) (fn'.beta e.getAppArgs)
    return e
  | .proj structName idx s =>
    let s' ← reduceProjAndBeta ctx (fuel - 1) s
    let (fn, args) := s'.consumeMData.getAppFnArgs
    let env ← getEnv
    if let some (.ctorInfo ci) := env.find? fn then
      if ci.induct == structName && ci.numParams + idx < args.size then
        return ← reduceProjAndBeta ctx (fuel - 1) args[ci.numParams + idx]!
    if ctx.opts.callMap.all (fun p => p.1 != fn) &&
       ctx.opts.ctorMap.all (fun p => p.1 != fn) &&
       ctx.opts.structMap.all (fun p => p.1 != fn) then
      if let some (.defnInfo di) := env.find? fn then
        let unfolded := di.value.beta args
        let s'' ← reduceProjAndBeta ctx (fuel - 1) unfolded
        let (fn2, args2) := s''.consumeMData.getAppFnArgs
        if let some (.ctorInfo ci2) := env.find? fn2 then
          if ci2.induct == structName && ci2.numParams + idx < args2.size then
            return ← reduceProjAndBeta ctx (fuel - 1) args2[ci2.numParams + idx]!
    return .proj structName idx s'
  | _ =>
    return e

private def isSignedLeanType (ty : Expr) : Bool :=
  ty.consumeMData.isConstOf ``Int ||
  ty.consumeMData.isConstOf ``Int8 ||
  ty.consumeMData.isConstOf ``Int16 ||
  ty.consumeMData.isConstOf ``Int32 ||
  ty.consumeMData.isConstOf ``Int64

/-- Strip a single pair of balanced enclosing parentheses `( ... )` to avoid
    Clang `-Wparentheses-equality` inside `if (...)`. -/
private def stripOuterParens (s : String) : String :=
  let cs := s.toList
  match cs with
  | '(' :: rest =>
    match rest.reverse with
    | ')' :: innerRev =>
      let inner := innerRev.reverse
      let rec balanced (depth : Int) : List Char → Bool
        | [] => depth == 0
        | c :: tail =>
          let d := if c == '(' then depth + 1 else if c == ')' then depth - 1 else depth
          if d < 0 then false else balanced d tail
      if balanced 0 inner then String.ofList inner else s
    | _ => s
  | _ => s

private def formatIfCond (c : String) : String :=
  stripOuterParens (stripOuterParens c)

private def wrapReturnExpr (retType : String) (expr : String) : String :=
  if isScalarIntCppType retType then
    s!"static_cast<{retType}>({expr})"
  else
    expr

private def formatFVar (ctx : CompileCtx) (name : String) (ty : String) (signedHint : Bool) : String :=
  if signedHint && isNarrowUnsignedCppType ty then
    s!"static_cast<std::int64_t>({name})"
  else if ctx.opts.wideUint64 && !signedHint && isNarrowUnsignedCppType ty then
    s!"static_cast<std::uint64_t>({name})"
  else
    name

private def formatEuclideanDiv (a b : String) : String :=
  s!"([](std::int64_t a_, std::int64_t b_) constexpr noexcept -> std::int64_t \{ if (b_ == 0ll) return 0ll; if (a_ == (-9223372036854775807ll - 1ll) && b_ == -1ll) return 9223372036854775807ll; const std::int64_t q_ = a_ / b_; const std::int64_t r_ = a_ % b_; return (r_ < 0ll) ? (b_ > 0ll ? q_ - 1ll : q_ + 1ll) : q_; }(({a}), ({b})))"

private def formatEuclideanMod (a b : String) : String :=
  s!"([](std::int64_t a_, std::int64_t b_) constexpr noexcept -> std::int64_t \{ if (b_ == 0ll) return a_; if (a_ == (-9223372036854775807ll - 1ll) && b_ == -1ll) return 0ll; const std::int64_t r_ = a_ % b_; return (r_ < 0ll) ? (b_ > 0ll ? r_ + b_ : r_ - b_) : r_; }(({a}), ({b})))"

mutual

/-- Compile a Lean `Prop` (inside `Decidable.decide` or `ite`/`dite`) to a C++ `bool` expression. -/
private partial def compileProp (ctx : CompileCtx) (fuel : Nat) (e : Expr) : MetaM String := do
  if fuel == 0 then
    throwError "dxca_cpp_fn%: fuel exhausted compiling Prop: {e}"
  let e ← reduceProjAndBeta ctx fuel e
  let (fn, args) := e.getAppFnArgs
  if fn == ``True then return "true"
  if fn == ``False then return "false"
  if let .fvar id := e then
    if let some (name, _) := lookupFVar ctx.vars id then
      return name
  if fn == ``Not && args.size == 1 then
    return s!"(!({← compileProp ctx (fuel - 1) args[0]!}))"
  if fn == ``And && args.size == 2 then
    let a ← compileProp ctx (fuel - 1) args[0]!
    let b ← compileProp ctx (fuel - 1) args[1]!
    return s!"(({a}) && ({b}))"
  if fn == ``Or && args.size == 2 then
    let a ← compileProp ctx (fuel - 1) args[0]!
    let b ← compileProp ctx (fuel - 1) args[1]!
    return s!"(({a}) || ({b}))"
  if fn == ``Eq && args.size == 3 then
    if args[0]!.consumeMData.isConstOf ``Bool then
      if args[2]!.consumeMData.isConstOf ``Bool.true then
        return ← compileExpr ctx (fuel - 1) false args[1]!
      if args[2]!.consumeMData.isConstOf ``Bool.false then
        return s!"(!({← compileExpr ctx (fuel - 1) false args[1]!}))"
      if args[1]!.consumeMData.isConstOf ``Bool.true then
        return ← compileExpr ctx (fuel - 1) false args[2]!
      if args[1]!.consumeMData.isConstOf ``Bool.false then
        return s!"(!({← compileExpr ctx (fuel - 1) false args[2]!}))"
    let signed := isSignedLeanType args[0]!
    let a ← compileExpr ctx (fuel - 1) signed args[1]!
    let b ← compileExpr ctx (fuel - 1) signed args[2]!
    return s!"(({a}) == ({b}))"
  if fn == ``Ne && args.size == 3 then
    let signed := isSignedLeanType args[0]!
    let a ← compileExpr ctx (fuel - 1) signed args[1]!
    let b ← compileExpr ctx (fuel - 1) signed args[2]!
    return s!"(({a}) != ({b}))"
  if fn == ``LT.lt && args.size == 4 then
    let signed := isSignedLeanType args[0]!
    let a ← compileExpr ctx (fuel - 1) signed args[2]!
    let b ← compileExpr ctx (fuel - 1) signed args[3]!
    return s!"(({a}) < ({b}))"
  if fn == ``LE.le && args.size == 4 then
    let signed := isSignedLeanType args[0]!
    let a ← compileExpr ctx (fuel - 1) signed args[2]!
    let b ← compileExpr ctx (fuel - 1) signed args[3]!
    return s!"(({a}) <= ({b}))"
  if fn == ``GT.gt && args.size == 4 then
    let signed := isSignedLeanType args[0]!
    let a ← compileExpr ctx (fuel - 1) signed args[2]!
    let b ← compileExpr ctx (fuel - 1) signed args[3]!
    return s!"(({a}) > ({b}))"
  if fn == ``GE.ge && args.size == 4 then
    let signed := isSignedLeanType args[0]!
    let a ← compileExpr ctx (fuel - 1) signed args[2]!
    let b ← compileExpr ctx (fuel - 1) signed args[3]!
    return s!"(({a}) >= ({b}))"
  if fn == ``Nat.lt && args.size == 2 then
    let a ← compileExpr ctx (fuel - 1) false args[0]!
    let b ← compileExpr ctx (fuel - 1) false args[1]!
    return s!"(({a}) < ({b}))"
  if fn == ``Nat.le && args.size == 2 then
    let (lfn, largs) := args[0]!.consumeMData.getAppFnArgs
    if lfn == ``Nat.succ && largs.size == 1 then
      let a ← compileExpr ctx (fuel - 1) false largs[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      return s!"(({a}) < ({b}))"
    let a ← compileExpr ctx (fuel - 1) false args[0]!
    let b ← compileExpr ctx (fuel - 1) false args[1]!
    return s!"(({a}) <= ({b}))"
  if fn == ``Int.lt && args.size == 2 then
    let a ← compileExpr ctx (fuel - 1) true args[0]!
    let b ← compileExpr ctx (fuel - 1) true args[1]!
    return s!"(({a}) < ({b}))"
  if fn == ``Int.le && args.size == 2 then
    let a ← compileExpr ctx (fuel - 1) true args[0]!
    let b ← compileExpr ctx (fuel - 1) true args[1]!
    return s!"(({a}) <= ({b}))"
  let env ← getEnv
  if let some (.defnInfo di) := env.find? fn then
    return ← compileProp ctx (fuel - 1) (di.value.beta args)
  throwError "dxca_cpp_fn%: unsupported Prop construct `{fn}` in: {e}"

/-- Compile a Lean value `Expr` into a C++23 `constexpr` expression string. -/
private partial def compileExpr (ctx : CompileCtx) (fuel : Nat) (signedHint : Bool) (e : Expr) :
    MetaM String := do
  if fuel == 0 then
    throwError "dxca_cpp_fn%: fuel exhausted compiling Expr: {e}"
  let e ← reduceProjAndBeta ctx fuel e
  match e with
  | .fvar id =>
    match lookupFVar ctx.vars id with
    | some (name, ty) => return formatFVar ctx name ty signedHint
    | none => throwError "dxca_cpp_fn%: unbound fvar in expression: {e}"
  | .lit (.natVal n) =>
    return formatNatLit n signedHint ctx.opts.wideUint64
  | .letE n ty val body _ =>
    let vName := sanitizeLocalName n ctx.depth
    let valCpp ←
      if ty.isProp then compileProp ctx (fuel - 1) val
      else compileExpr ctx (fuel - 1) (isSignedLeanType ty) val
    withLocalDeclD n ty fun fv => do
      let bodyInst := body.instantiate1 fv
      let ctx' := { ctx with
        vars := (fv.fvarId!, vName, if ty.isProp then "bool" else if isSignedLeanType ty then "std::int64_t" else "auto") :: ctx.vars
        depth := ctx.depth + 1
      }
      let bodyCpp ← compileExpr ctx' (fuel - 1) signedHint bodyInst
      return s!"([&]() constexpr noexcept \{ const auto {vName} = {valCpp}; return {bodyCpp}; }())"
  | _ =>
    if signedHint then
      if let some k := extractRawIntLit? e then
        return formatSignedIntLit k
    else
      if let some n := extractRawNatLit? e then
        return formatNatLit n false ctx.opts.wideUint64

    let (fn, args) := e.getAppFnArgs
    let env ← getEnv

    if let some (_, mapped) := ctx.opts.ctorMap.find? (fun p => p.1 == fn) then
      return mapped

    if let some (_, structCpp) := ctx.opts.structMap.find? (fun p => p.1 == fn) then
      let numParams := match env.find? fn with
        | some (.ctorInfo ci) => ci.numParams
        | _ => 0
      let mut fieldExprs : List String := []
      for i in [numParams:args.size] do
        let argTy ← inferType args[i]!
        let fCpp ← compileExpr ctx (fuel - 1) (isSignedLeanType argTy) args[i]!
        fieldExprs := fieldExprs ++ [fCpp]
      return s!"{structCpp}\{{String.intercalate ", " fieldExprs}}"

    if let some (_, cppFn) := ctx.opts.callMap.find? (fun p => p.1 == fn) then
      let mut callArgs : List String := []
      for arg in args do
        let argTy ← inferType arg
        if argTy.isProp || argTy.isType then
          continue
        let aCpp ← compileExpr ctx (fuel - 1) (isSignedLeanType argTy) arg
        callArgs := callArgs ++ [aCpp]
      return s!"{cppFn}({String.intercalate ", " callArgs})"

    if fn == ``Bool.true then return "true"
    if fn == ``Bool.false then return "false"
    if (fn == ``Bool.not || fn == ``not) && args.size == 1 then
      return s!"(!({← compileExpr ctx (fuel - 1) false args[0]!}))"
    if (fn == ``Bool.and || fn == ``and) && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      return s!"(({a}) && ({b}))"
    if (fn == ``Bool.or || fn == ``or) && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      return s!"(({a}) || ({b}))"
    if fn == ``Decidable.decide && args.size >= 1 then
      return ← compileProp ctx (fuel - 1) args[0]!

    if fn == ``OfNat.ofNat && args.size >= 2 then
      let s := isSignedLeanType args[0]!
      if let some n := extractRawNatLit? args[1]! then
        return formatNatLit n s ctx.opts.wideUint64
    if fn == ``Int.ofNat && args.size == 1 then
      if let some n := extractRawNatLit? args[0]! then
        return formatSignedIntLit (Int.ofNat n)
      let x ← compileExpr ctx (fuel - 1) false args[0]!
      return s!"static_cast<std::int64_t>({x})"
    if fn == ``Int.negSucc && args.size == 1 then
      if let some n := extractRawNatLit? args[0]! then
        return formatSignedIntLit (Int.negSucc n)
      let x ← compileExpr ctx (fuel - 1) false args[0]!
      return s!"(-static_cast<std::int64_t>({x}) - 1ll)"
    if fn == ``Int.toNat && args.size == 1 then
      let x ← compileExpr ctx (fuel - 1) true args[0]!
      let zeroLit := if ctx.opts.wideUint64 then "0ull" else "0u"
      let dstTy := if ctx.opts.wideUint64 then "std::uint64_t" else "std::uint32_t"
      return s!"(({x}) < 0ll ? {zeroLit} : static_cast<{dstTy}>({x}))"
    if fn == ``Neg.neg && args.size >= 3 then
      let x ← compileExpr ctx (fuel - 1) true args[2]!
      return s!"(-({x}))"

    if fn == ``BEq.beq && args.size == 4 then
      let s := isSignedLeanType args[0]!
      let a ← compileExpr ctx (fuel - 1) s args[2]!
      let b ← compileExpr ctx (fuel - 1) s args[3]!
      return s!"(({a}) == ({b}))"
    if fn == ``bne && args.size == 4 then
      let s := isSignedLeanType args[0]!
      let a ← compileExpr ctx (fuel - 1) s args[2]!
      let b ← compileExpr ctx (fuel - 1) s args[3]!
      return s!"(({a}) != ({b}))"
    if fn == ``Nat.beq && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      return s!"(({a}) == ({b}))"
    if fn == ``Nat.ble && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      return s!"(({a}) <= ({b}))"
    if fn == ``Nat.blt && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      return s!"(({a}) < ({b}))"

    if fn == ``HAdd.hAdd && args.size == 6 then
      let s := isSignedLeanType args[2]!
      let a ← compileExpr ctx (fuel - 1) s args[4]!
      let b ← compileExpr ctx (fuel - 1) s args[5]!
      return s!"(({a}) + ({b}))"
    if fn == ``Nat.succ && args.size == 1 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let oneLit := if ctx.opts.wideUint64 then "1ull" else "1u"
      return s!"(({a}) + {oneLit})"
    if fn == ``Nat.add && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      return s!"(({a}) + ({b}))"
    if fn == ``Int.add && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) true args[0]!
      let b ← compileExpr ctx (fuel - 1) true args[1]!
      return s!"(({a}) + ({b}))"
    if fn == ``HSub.hSub && args.size == 6 then
      let s := isSignedLeanType args[2]!
      let a ← compileExpr ctx (fuel - 1) s args[4]!
      let b ← compileExpr ctx (fuel - 1) s args[5]!
      if s then
        return s!"(({a}) - ({b}))"
      else
        let zeroLit := if ctx.opts.wideUint64 then "0ull" else "0u"
        return s!"(({a}) > ({b}) ? (({a}) - ({b})) : {zeroLit})"
    if fn == ``Nat.sub && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      let zeroLit := if ctx.opts.wideUint64 then "0ull" else "0u"
      return s!"(({a}) > ({b}) ? (({a}) - ({b})) : {zeroLit})"
    if fn == ``Int.sub && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) true args[0]!
      let b ← compileExpr ctx (fuel - 1) true args[1]!
      return s!"(({a}) - ({b}))"
    if fn == ``HMul.hMul && args.size == 6 then
      let s := isSignedLeanType args[2]!
      let a ← compileExpr ctx (fuel - 1) s args[4]!
      let b ← compileExpr ctx (fuel - 1) s args[5]!
      return s!"(({a}) * ({b}))"
    if fn == ``Nat.mul && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      return s!"(({a}) * ({b}))"
    if fn == ``HDiv.hDiv && args.size == 6 then
      let s := isSignedLeanType args[2]!
      let a ← compileExpr ctx (fuel - 1) s args[4]!
      let b ← compileExpr ctx (fuel - 1) s args[5]!
      if s then
        return formatEuclideanDiv a b
      let zeroLit := formatNatLit 0 false ctx.opts.wideUint64
      return s!"(({b}) == {zeroLit} ? {zeroLit} : (({a}) / ({b})))"
    if fn == ``Nat.div && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      let zeroLit := formatNatLit 0 false ctx.opts.wideUint64
      return s!"(({b}) == {zeroLit} ? {zeroLit} : (({a}) / ({b})))"
    if fn == ``HMod.hMod && args.size == 6 then
      let s := isSignedLeanType args[2]!
      let a ← compileExpr ctx (fuel - 1) s args[4]!
      let b ← compileExpr ctx (fuel - 1) s args[5]!
      if s then
        return formatEuclideanMod a b
      let zeroLit := formatNatLit 0 false ctx.opts.wideUint64
      return s!"(({b}) == {zeroLit} ? ({a}) : (({a}) % ({b})))"
    if fn == ``Nat.mod && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) false args[0]!
      let b ← compileExpr ctx (fuel - 1) false args[1]!
      let zeroLit := formatNatLit 0 false ctx.opts.wideUint64
      return s!"(({b}) == {zeroLit} ? ({a}) : (({a}) % ({b})))"
    if fn == ``Int.emod && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) true args[0]!
      let b ← compileExpr ctx (fuel - 1) true args[1]!
      return formatEuclideanMod a b
    if fn == ``Int.tmod && args.size == 2 then
      let a ← compileExpr ctx (fuel - 1) true args[0]!
      let b ← compileExpr ctx (fuel - 1) true args[1]!
      return s!"(({b}) == 0ll ? ({a}) : (({a}) % ({b})))"
    if (fn == ``HAnd.hAnd && args.size == 6) || (fn == ``Nat.land && args.size == 2) then
      let (ae, be) := if args.size == 6 then (args[4]!, args[5]!) else (args[0]!, args[1]!)
      let a ← compileExpr ctx (fuel - 1) false ae
      let b ← compileExpr ctx (fuel - 1) false be
      return s!"(({a}) & ({b}))"
    if (fn == ``HOr.hOr && args.size == 6) || (fn == ``Nat.lor && args.size == 2) then
      let (ae, be) := if args.size == 6 then (args[4]!, args[5]!) else (args[0]!, args[1]!)
      let a ← compileExpr ctx (fuel - 1) false ae
      let b ← compileExpr ctx (fuel - 1) false be
      return s!"(({a}) | ({b}))"
    if (fn == ``HXor.hXor && args.size == 6) || (fn == ``Nat.xor && args.size == 2) then
      let (ae, be) := if args.size == 6 then (args[4]!, args[5]!) else (args[0]!, args[1]!)
      let a ← compileExpr ctx (fuel - 1) false ae
      let b ← compileExpr ctx (fuel - 1) false be
      return s!"(({a}) ^ ({b}))"
    if (fn == ``HShiftLeft.hShiftLeft && args.size == 6) || (fn == ``Nat.shiftLeft && args.size == 2) then
      let (ae, be) := if args.size == 6 then (args[4]!, args[5]!) else (args[0]!, args[1]!)
      let a ← compileExpr ctx (fuel - 1) false ae
      let b ← compileExpr ctx (fuel - 1) false be
      return s!"(({a}) << ({b}))"
    if (fn == ``HShiftRight.hShiftRight && args.size == 6) || (fn == ``Nat.shiftRight && args.size == 2) then
      let (ae, be) := if args.size == 6 then (args[4]!, args[5]!) else (args[0]!, args[1]!)
      let a ← compileExpr ctx (fuel - 1) false ae
      let b ← compileExpr ctx (fuel - 1) false be
      return s!"(({a}) >> ({b}))"
    if fn == ``Min.min && args.size == 4 then
      let s := isSignedLeanType args[0]!
      let a ← compileExpr ctx (fuel - 1) s args[2]!
      let b ← compileExpr ctx (fuel - 1) s args[3]!
      return s!"(({a}) < ({b}) ? ({a}) : ({b}))"
    if fn == ``Max.max && args.size == 4 then
      let s := isSignedLeanType args[0]!
      let a ← compileExpr ctx (fuel - 1) s args[2]!
      let b ← compileExpr ctx (fuel - 1) s args[3]!
      return s!"(({a}) > ({b}) ? ({a}) : ({b}))"

    if fn == ``ite && args.size == 5 then
      let c ← compileProp ctx (fuel - 1) args[1]!
      let s := signedHint || isSignedLeanType args[0]!
      let t ← compileExpr ctx (fuel - 1) s args[3]!
      let f ← compileExpr ctx (fuel - 1) s args[4]!
      return s!"(({c}) ? ({t}) : ({f}))"
    if fn == ``cond && args.size == 4 then
      let c ← compileExpr ctx (fuel - 1) false args[1]!
      let s := signedHint || isSignedLeanType args[0]!
      let t ← compileExpr ctx (fuel - 1) s args[2]!
      let f ← compileExpr ctx (fuel - 1) s args[3]!
      return s!"(({c}) ? ({t}) : ({f}))"
    if fn == ``dite && args.size == 5 then
      let c ← compileProp ctx (fuel - 1) args[1]!
      let s := signedHint || isSignedLeanType args[0]!
      let t ← withLocalDeclD `_hT args[1]! fun h =>
        compileExpr ctx (fuel - 1) s (args[3]!.beta #[h])
      let f ← withLocalDeclD `_hF (mkApp (mkConst ``Not) args[1]!) fun h =>
        compileExpr ctx (fuel - 1) s (args[4]!.beta #[h])
      return s!"(({c}) ? ({t}) : ({f}))"

    if fn == ``Option.none then
      return "std::nullopt"
    if fn == ``Option.some && args.size == 2 then
      let s := isSignedLeanType args[0]!
      return ← compileExpr ctx (fuel - 1) s args[1]!
    if fn == ``Option.isSome && args.size == 2 then
      let inner ← reduceProjAndBeta ctx (fuel - 1) args[1]!
      let (ifn, iargs) := inner.getAppFnArgs
      if ifn == ``Option.some then return "true"
      if ifn == ``Option.none then return "false"
      if ifn == ``ite && iargs.size == 5 then
        let c ← compileProp ctx (fuel - 1) iargs[1]!
        let t ← compileExpr ctx (fuel - 1) false (mkApp2 (mkConst ``Option.isSome [Level.zero]) args[0]! iargs[3]!)
        let f ← compileExpr ctx (fuel - 1) false (mkApp2 (mkConst ``Option.isSome [Level.zero]) args[0]! iargs[4]!)
        if t == "true" && f == "false" then return c
        return s!"(({c}) ? ({t}) : ({f}))"
      if let some (.defnInfo di) := env.find? ifn then
        return ← compileExpr ctx (fuel - 1) false
          (mkApp2 (mkConst ``Option.isSome [Level.zero]) args[0]! (di.value.beta iargs))
      let x ← compileExpr ctx (fuel - 1) false inner
      return s!"(({x}).has_value())"

    if isRecName fn && fn.getPrefix != ``Eq && fn.getPrefix != ``Nat && fn.getPrefix != ``Int then
      let indName := fn.getPrefix
      if let some (.inductInfo indInfo) := env.find? indName then
        let minorStart := indInfo.numParams + 1
        let majorIdx := minorStart + indInfo.ctors.length + indInfo.numIndices
        if majorIdx < args.size then
          let scrut ← reduceProjAndBeta ctx (fuel - 1) args[majorIdx]!
          let (sfn, sargs) := scrut.getAppFnArgs
          let extra := args.extract (majorIdx + 1) args.size
          if let some ctorPos := indInfo.ctors.idxOf? sfn then
            let ctorFields := sargs.extract indInfo.numParams sargs.size
            let minor := args[minorStart + ctorPos]!
            return ← compileExpr ctx (fuel - 1) signedHint (minor.beta (ctorFields ++ extra))
          if sfn == ``ite && sargs.size == 5 then
            let c ← compileProp ctx (fuel - 1) sargs[1]!
            let tCpp ← compileExpr ctx (fuel - 1) signedHint (mkAppN (e.getAppFn) (args.set! majorIdx sargs[3]!))
            let fCpp ← compileExpr ctx (fuel - 1) signedHint (mkAppN (e.getAppFn) (args.set! majorIdx sargs[4]!))
            return s!"(({c}) ? ({tCpp}) : ({fCpp}))"
          if sfn == ``dite && sargs.size == 5 then
            let c ← compileProp ctx (fuel - 1) sargs[1]!
            let tCpp ← withLocalDeclD `_hT sargs[1]! fun h =>
              compileExpr ctx (fuel - 1) signedHint (mkAppN (e.getAppFn) (args.set! majorIdx (sargs[3]!.beta #[h])))
            let fCpp ← withLocalDeclD `_hF (mkApp (mkConst ``Not) sargs[1]!) fun h =>
              compileExpr ctx (fuel - 1) signedHint (mkAppN (e.getAppFn) (args.set! majorIdx (sargs[4]!.beta #[h])))
            return s!"(({c}) ? ({tCpp}) : ({fCpp}))"
          if sfn == ``Bool.rec && sargs.size >= 4 then
            let c ← compileExpr ctx (fuel - 1) false sargs[3]!
            let bextra := sargs.extract 4 sargs.size
            let fCpp ← compileExpr ctx (fuel - 1) signedHint (mkAppN (e.getAppFn) (args.set! majorIdx (sargs[1]!.beta bextra)))
            let tCpp ← compileExpr ctx (fuel - 1) signedHint (mkAppN (e.getAppFn) (args.set! majorIdx (sargs[2]!.beta bextra)))
            return s!"(({c}) ? ({tCpp}) : ({fCpp}))"
          if isCasesOnName sfn && sfn.getPrefix == ``Decidable then
            if let some (.inductInfo dInfo) := env.find? ``Decidable then
              let dMajor := dInfo.numParams + 1 + dInfo.numIndices
              if dMajor + 2 < sargs.size then
                let c ← compileProp ctx (fuel - 1) sargs[0]!
                let fCpp ← lambdaBoundedTelescope sargs[dMajor + 1]! 1 fun _ fb =>
                  compileExpr ctx (fuel - 1) signedHint (mkAppN (e.getAppFn) (args.set! majorIdx fb))
                let tCpp ← lambdaBoundedTelescope sargs[dMajor + 2]! 1 fun _ tb =>
                  compileExpr ctx (fuel - 1) signedHint (mkAppN (e.getAppFn) (args.set! majorIdx tb))
                return s!"(({c}) ? ({tCpp}) : ({fCpp}))"
          if let some (.defnInfo di) := env.find? sfn then
            return ← compileExpr ctx (fuel - 1) signedHint (mkAppN (e.getAppFn) (args.set! majorIdx (di.value.beta sargs)))
          if indName == ``Bool then
            let c ← compileExpr ctx (fuel - 1) false scrut
            let fCpp ← compileExpr ctx (fuel - 1) signedHint (args[minorStart]!.beta extra)
            let tCpp ← compileExpr ctx (fuel - 1) signedHint (args[minorStart + 1]!.beta extra)
            return s!"(({c}) ? ({tCpp}) : ({fCpp}))"
          throwError "dxca_cpp_fn%: unsupported {indName}.rec scrutinee `{sfn}` in: {scrut}"

    if isCasesOnName fn then
      let indName := fn.getPrefix
      if let some (.inductInfo indInfo) := env.find? indName then
        let majorIdx := indInfo.numParams + 1 + indInfo.numIndices
        if majorIdx < args.size then
          let scrut ← reduceProjAndBeta ctx (fuel - 1) args[majorIdx]!
          let (sfn, sargs) := scrut.getAppFnArgs
          if let some ctorPos := indInfo.ctors.idxOf? sfn then
            let minorIdx := majorIdx + 1 + ctorPos
            if minorIdx < args.size then
              let ctorFields := sargs.extract indInfo.numParams sargs.size
              return ← compileExpr ctx (fuel - 1) signedHint (args[minorIdx]!.beta ctorFields)
          if sfn == ``ite && sargs.size == 5 then
            let c ← compileProp ctx (fuel - 1) sargs[1]!
            let tApp := mkAppN (e.getAppFn) (args.set! majorIdx sargs[3]!)
            let fApp := mkAppN (e.getAppFn) (args.set! majorIdx sargs[4]!)
            let tCpp ← compileExpr ctx (fuel - 1) signedHint tApp
            let fCpp ← compileExpr ctx (fuel - 1) signedHint fApp
            return s!"(({c}) ? ({tCpp}) : ({fCpp}))"
          if ctx.opts.callMap.all (fun p => p.1 != sfn) &&
             ctx.opts.ctorMap.all (fun p => p.1 != sfn) then
            if let some (.defnInfo di) := env.find? sfn then
              let newApp := mkAppN (e.getAppFn) (args.set! majorIdx (di.value.beta sargs))
              return ← compileExpr ctx (fuel - 1) signedHint newApp
          if indName == ``Decidable && majorIdx + 2 < args.size then
            let c ← compileProp ctx (fuel - 1) args[0]!
            let fCpp ← lambdaBoundedTelescope args[majorIdx + 1]! 1 fun _ fb =>
              compileExpr ctx (fuel - 1) signedHint fb
            let tCpp ← lambdaBoundedTelescope args[majorIdx + 2]! 1 fun _ tb =>
              compileExpr ctx (fuel - 1) signedHint tb
            return s!"(({c}) ? ({tCpp}) : ({fCpp}))"
          if indName == ``Bool && majorIdx + 2 < args.size then
            let c ← compileExpr ctx (fuel - 1) false scrut
            let fCpp ← compileExpr ctx (fuel - 1) signedHint args[majorIdx + 1]!
            let tCpp ← compileExpr ctx (fuel - 1) signedHint args[majorIdx + 2]!
            return s!"(({c}) ? ({tCpp}) : ({fCpp}))"
          let scrutCpp ← compileExpr ctx (fuel - 1) false scrut
          let mut branches : List (String × String) := []
          let mut ctorIdx := 0
          for ctorName in indInfo.ctors do
            let minorIdx := majorIdx + 1 + ctorIdx
            if minorIdx < args.size then
              let tagCpp := match ctx.opts.ctorMap.find? (fun p => p.1 == ctorName) with
                | some (_, m) => m
                | none => s!"{ctorIdx}u"
              let armCpp ← compileExpr ctx (fuel - 1) signedHint args[minorIdx]!
              branches := branches ++ [(tagCpp, armCpp)]
            ctorIdx := ctorIdx + 1
          match branches.reverse with
          | [] => throwError "dxca_cpp_fn%: empty casesOn for {indName}"
          | (_, lastArm) :: rest =>
            return rest.foldl (fun acc (tag, arm) =>
              s!"((({scrutCpp}) == {tag}) ? ({arm}) : ({acc}))") lastArm

    if let some (.defnInfo di) := env.find? fn then
      return ← compileExpr ctx (fuel - 1) signedHint (di.value.beta args)

    throwError "dxca_cpp_fn%: unsupported Expr head `{fn}` in: {e}"

/-- Compile a Lean body `Expr` into idiomatic indented C++23 statements returning `ctx.retType`. -/
private partial def compileReturn (ctx : CompileCtx) (fuel : Nat) (indent : String) (e : Expr) :
    MetaM (List String) := do
  if fuel == 0 then
    throwError "dxca_cpp_fn%: fuel exhausted compiling return body: {e}"
  let e ← reduceProjAndBeta ctx fuel e
  match e with
  | .letE n ty val body _ =>
    let vName := sanitizeLocalName n ctx.depth
    let valCpp ←
      if ty.isProp then compileProp ctx (fuel - 1) val
      else compileExpr ctx (fuel - 1) (isSignedLeanType ty) val
    withLocalDeclD n ty fun fv => do
      let bodyInst := body.instantiate1 fv
      let ctx' := { ctx with
        vars := (fv.fvarId!, vName, if ty.isProp then "bool" else if isSignedLeanType ty then "std::int64_t" else "auto") :: ctx.vars
        depth := ctx.depth + 1
      }
      let rest ← compileReturn ctx' (fuel - 1) indent bodyInst
      return (s!"{indent}const auto {vName} = {valCpp};") :: rest
  | _ =>
    let (fn, args) := e.getAppFnArgs
    let env ← getEnv
    if fn == ``ite && args.size == 5 then
      let c ← compileProp ctx (fuel - 1) args[1]!
      let tLines ← compileReturn ctx (fuel - 1) (indent ++ "  ") args[3]!
      let fLines ← compileReturn ctx (fuel - 1) (indent ++ "  ") args[4]!
      return [s!"{indent}if ({formatIfCond c}) \{"] ++ tLines ++ [s!"{indent}} else \{"] ++ fLines ++ [s!"{indent}}"]
    if fn == ``cond && args.size == 4 then
      let c ← compileExpr ctx (fuel - 1) false args[1]!
      let tLines ← compileReturn ctx (fuel - 1) (indent ++ "  ") args[2]!
      let fLines ← compileReturn ctx (fuel - 1) (indent ++ "  ") args[3]!
      return [s!"{indent}if ({formatIfCond c}) \{"] ++ tLines ++ [s!"{indent}} else \{"] ++ fLines ++ [s!"{indent}}"]
    if fn == ``dite && args.size == 5 then
      let c ← compileProp ctx (fuel - 1) args[1]!
      let tLines ← withLocalDeclD `_hT args[1]! fun h =>
        compileReturn ctx (fuel - 1) (indent ++ "  ") (args[3]!.beta #[h])
      let fLines ← withLocalDeclD `_hF (mkApp (mkConst ``Not) args[1]!) fun h =>
        compileReturn ctx (fuel - 1) (indent ++ "  ") (args[4]!.beta #[h])
      return [s!"{indent}if ({formatIfCond c}) \{"] ++ tLines ++ [s!"{indent}} else \{"] ++ fLines ++ [s!"{indent}}"]
    if fn == ``Option.rec && args.size >= 5 then
      let scrut ← reduceProjAndBeta ctx (fuel - 1) args[4]!
      let (sfn, sargs) := scrut.getAppFnArgs
      let extra := args.extract 5 args.size
      if sfn == ``Option.none then
        return ← compileReturn ctx (fuel - 1) indent (args[2]!.beta extra)
      if sfn == ``Option.some && sargs.size >= 2 then
        return ← compileReturn ctx (fuel - 1) indent (args[3]!.beta (#[sargs[1]!] ++ extra))
      if sfn == ``ite && sargs.size == 5 then
        let c ← compileProp ctx (fuel - 1) sargs[1]!
        let tLines ← compileReturn ctx (fuel - 1) (indent ++ "  ") (mkAppN (e.getAppFn) (args.set! 4 sargs[3]!))
        let fLines ← compileReturn ctx (fuel - 1) (indent ++ "  ") (mkAppN (e.getAppFn) (args.set! 4 sargs[4]!))
        return [s!"{indent}if ({formatIfCond c}) \{"] ++ tLines ++ [s!"{indent}} else \{"] ++ fLines ++ [s!"{indent}}"]
      if let some (.defnInfo di) := env.find? sfn then
        return ← compileReturn ctx (fuel - 1) indent (mkAppN (e.getAppFn) (args.set! 4 (di.value.beta sargs)))
      let exprCpp ← compileExpr ctx fuel (isSignedCppType ctx.retType) e
      return [s!"{indent}return {wrapReturnExpr ctx.retType exprCpp};"]

    if isCasesOnName fn then
      let indName := fn.getPrefix
      if let some (.inductInfo indInfo) := env.find? indName then
        let majorIdx := indInfo.numParams + 1 + indInfo.numIndices
        if majorIdx < args.size then
          let scrut ← reduceProjAndBeta ctx (fuel - 1) args[majorIdx]!
          let (sfn, sargs) := scrut.getAppFnArgs
          if let some ctorPos := indInfo.ctors.idxOf? sfn then
            let minorIdx := majorIdx + 1 + ctorPos
            if minorIdx < args.size then
              let ctorFields := sargs.extract indInfo.numParams sargs.size
              return ← compileReturn ctx (fuel - 1) indent (args[minorIdx]!.beta ctorFields)
          if sfn == ``ite && sargs.size == 5 then
            let c ← compileProp ctx (fuel - 1) sargs[1]!
            let tApp := mkAppN (e.getAppFn) (args.set! majorIdx sargs[3]!)
            let fApp := mkAppN (e.getAppFn) (args.set! majorIdx sargs[4]!)
            let tLines ← compileReturn ctx (fuel - 1) (indent ++ "  ") tApp
            let fLines ← compileReturn ctx (fuel - 1) (indent ++ "  ") fApp
            return [s!"{indent}if ({formatIfCond c}) \{"] ++ tLines ++ [s!"{indent}} else \{"] ++ fLines ++ [s!"{indent}}"]
          if ctx.opts.callMap.all (fun p => p.1 != sfn) &&
             ctx.opts.ctorMap.all (fun p => p.1 != sfn) then
            if let some (.defnInfo di) := env.find? sfn then
              let newApp := mkAppN (e.getAppFn) (args.set! majorIdx (di.value.beta sargs))
              return ← compileReturn ctx (fuel - 1) indent newApp
          if indName == ``Decidable && majorIdx + 2 < args.size then
            let c ← compileProp ctx (fuel - 1) args[0]!
            let fLines ← lambdaBoundedTelescope args[majorIdx + 1]! 1 fun _ fb =>
              compileReturn ctx (fuel - 1) (indent ++ "  ") fb
            let tLines ← lambdaBoundedTelescope args[majorIdx + 2]! 1 fun _ tb =>
              compileReturn ctx (fuel - 1) (indent ++ "  ") tb
            return [s!"{indent}if ({formatIfCond c}) \{"] ++ tLines ++ [s!"{indent}} else \{"] ++ fLines ++ [s!"{indent}}"]
          if indName == ``Bool && majorIdx + 2 < args.size then
            let c ← compileExpr ctx (fuel - 1) false scrut
            let fLines ← compileReturn ctx (fuel - 1) (indent ++ "  ") args[majorIdx + 1]!
            let tLines ← compileReturn ctx (fuel - 1) (indent ++ "  ") args[majorIdx + 2]!
            return [s!"{indent}if ({formatIfCond c}) \{"] ++ tLines ++ [s!"{indent}} else \{"] ++ fLines ++ [s!"{indent}}"]
          let scrutCpp ← compileExpr ctx (fuel - 1) false scrut
          let mut switchLines : List String := [s!"{indent}switch ({scrutCpp}) \{"]
          let mut ctorIdx := 0
          for ctorName in indInfo.ctors do
            let minorIdx := majorIdx + 1 + ctorIdx
            if minorIdx < args.size then
              let tagCpp := match ctx.opts.ctorMap.find? (fun p => p.1 == ctorName) with
                | some (_, m) => m
                | none => s!"{ctorIdx}u"
              let armLines ← compileReturn ctx (fuel - 1) (indent ++ "    ") args[minorIdx]!
              if ctorIdx + 1 == indInfo.ctors.length then
                switchLines := switchLines ++ [s!"{indent}  case {tagCpp}:", s!"{indent}  default:"] ++ armLines
              else
                switchLines := switchLines ++ [s!"{indent}  case {tagCpp}:"] ++ armLines
            ctorIdx := ctorIdx + 1
          return switchLines ++ [s!"{indent}}"]

    if ctx.opts.callMap.all (fun p => p.1 != fn) &&
       ctx.opts.ctorMap.all (fun p => p.1 != fn) &&
       ctx.opts.structMap.all (fun p => p.1 != fn) &&
       fn != ``Bool.true && fn != ``Bool.false && fn != ``Bool.not && fn != ``not &&
       fn != ``Bool.and && fn != ``and && fn != ``Bool.or && fn != ``or &&
       fn != ``Decidable.decide && fn != ``BEq.beq && fn != ``bne &&
       fn != ``Nat.beq && fn != ``Nat.ble && fn != ``Nat.blt &&
       fn != ``HAdd.hAdd && fn != ``HSub.hSub && fn != ``HMul.hMul &&
       fn != ``HDiv.hDiv && fn != ``HMod.hMod &&
       fn != ``Nat.add && fn != ``Nat.sub && fn != ``Nat.mul &&
       fn != ``Nat.div && fn != ``Nat.mod && fn != ``Nat.succ &&
       fn != ``Int.add && fn != ``Int.sub && fn != ``Int.emod && fn != ``Int.tmod &&
       fn != ``HAnd.hAnd && fn != ``HOr.hOr && fn != ``HXor.hXor &&
       fn != ``HShiftLeft.hShiftLeft && fn != ``HShiftRight.hShiftRight &&
       fn != ``Min.min && fn != ``Max.max &&
       fn != ``OfNat.ofNat && fn != ``Int.ofNat && fn != ``Int.negSucc &&
       fn != ``Int.toNat && fn != ``Neg.neg &&
       fn != ``Option.none && fn != ``Option.some && fn != ``Option.isSome then
      if let some (.defnInfo di) := env.find? fn then
        return ← compileReturn ctx (fuel - 1) indent (di.value.beta args)

    let exprCpp ← compileExpr ctx fuel (isSignedCppType ctx.retType) e
    return [s!"{indent}return {wrapReturnExpr ctx.retType exprCpp};"]

end

/-- Extract a Lean `def` from the kernel `Environment` into a C++23 `constexpr` function. -/
def extractCppFunction (leanName : Name) (cppName : String)
    (params : List (String × String)) (retType : String)
    (opts : ExtractOptions := {}) : MetaM String := do
  let env ← getEnv
  let some (.defnInfo di) := env.find? leanName
    | throwError "dxca_cpp_fn%: `{leanName}` is not a Lean definition in the current environment"
  let wide64 := opts.wideUint64 || isWide64CppType retType ||
                params.any (fun p => isWide64CppType p.2)
  let effOpts := { opts with wideUint64 := wide64 }
  lambdaBoundedTelescope di.value params.length fun fvars body => do
    if fvars.size != params.length then
      throwError "dxca_cpp_fn%: `{leanName}` arity mismatch: expected {params.length} params, found {fvars.size}"
    let mut varBindings : List (FVarId × String × String) := []
    for i in [0:params.length] do
      let (pName, pTy) := params[i]!
      varBindings := varBindings ++ [(fvars[i]!.fvarId!, pName, pTy)]
    let ctx : CompileCtx := {
      vars := varBindings
      opts := effOpts
      retType := retType
      depth := 0
    }
    let bodyLines ← compileReturn ctx 96 "  " body
    let paramDecls := params.map fun (pName, pTy) => s!"{pTy} {pName}"
    let sig := s!"[[nodiscard]] inline constexpr {retType} {cppName}({String.intercalate ", " paramDecls}) noexcept \{"
    let lines :=
      [ s!"// @lean-extracted: {leanName}"
      , sig
      ] ++ bodyLines ++ [ "}" ]
    return String.intercalate "\n" lines

-- ============================================================================
-- Compile-time Term Elaborator Syntax: `dxca_cpp_fn%`
-- ============================================================================

declare_syntax_cat dxcaCppParam
syntax ident ":" str : dxcaCppParam

declare_syntax_cat dxcaCppMapEntry
syntax ident "=>" str : dxcaCppMapEntry

declare_syntax_cat dxcaCppClause
syntax "using" "(" dxcaCppMapEntry,* ")" : dxcaCppClause
syntax "ctors" "(" dxcaCppMapEntry,* ")" : dxcaCppClause
syntax "structs" "(" dxcaCppMapEntry,* ")" : dxcaCppClause
syntax "wide64" : dxcaCppClause

syntax "dxca_cpp_fn%" ident "as" str "(" dxcaCppParam,* ")" "->" str dxcaCppClause* : term

private def parseMapEntries (entries : Array (TSyntax `dxcaCppMapEntry)) :
    TermElabM (List (Name × String)) := do
  let mut out : List (Name × String) := []
  for entry in entries do
    match entry with
    | `(dxcaCppMapEntry| $id:ident => $cpp:str) =>
      let nm ← realizeGlobalConstNoOverloadWithInfo id
      out := out ++ [(nm, cpp.getString)]
    | _ => throwUnsupportedSyntax
  return out

elab_rules : term
  | `(dxca_cpp_fn% $fnId:ident as $cppName:str ( $ps,* ) -> $retTy:str $clauses:dxcaCppClause*) => do
    let leanName ← realizeGlobalConstNoOverloadWithInfo fnId
    let mut params : List (String × String) := []
    for p in ps.getElems do
      match p with
      | `(dxcaCppParam| $pId:ident : $pTy:str) =>
        params := params ++ [(pId.getId.toString, pTy.getString)]
      | _ => throwUnsupportedSyntax
    let mut callMap : List (Name × String) := []
    let mut ctorMap : List (Name × String) := []
    let mut structMap : List (Name × String) := []
    let mut wideUint64 : Bool := false
    for clause in clauses do
      match clause with
      | `(dxcaCppClause| using ( $entries,* )) =>
        callMap := callMap ++ (← parseMapEntries entries.getElems)
      | `(dxcaCppClause| ctors ( $entries,* )) =>
        ctorMap := ctorMap ++ (← parseMapEntries entries.getElems)
      | `(dxcaCppClause| structs ( $entries,* )) =>
        structMap := structMap ++ (← parseMapEntries entries.getElems)
      | `(dxcaCppClause| wide64) =>
        wideUint64 := true
      | _ => throwUnsupportedSyntax
    let extracted ← extractCppFunction leanName cppName.getString params retTy.getString
      { callMap, ctorMap, structMap, wideUint64 }
    return mkStrLit extracted

end DxcaCore.Codegen.CppExtract
