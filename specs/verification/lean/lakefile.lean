import Lake
open Lake DSL

package dxca_core where
  moreLeanArgs := #["-DwarningAsError=true"]

@[default_target]
lean_lib DxcaCore where

lean_exe «dxca-core-lean-oracle» where
  root := `DxcaCore.OracleMain

lean_exe «dxca-core-lean-codegen» where
  root := `DxcaCore.CodegenMain
