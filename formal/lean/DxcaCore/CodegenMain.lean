import DxcaCore.Codegen.IdSpaceGen
import DxcaCore.Codegen.PcmFormatGen
import DxcaCore.Codegen.MidiTablesGen
import DxcaCore.Codegen.WireValidateGen
import DxcaCore.Codegen.FrontendMathGen
import DxcaCore.Codegen.EfxSchemaGen
import DxcaCore.Codegen.SpatialCaGen
import DxcaCore.Codegen.PeripheralSemGen
import DxcaCore.Codegen.WasapiGuardsGen
import DxcaCore.Codegen.Xa2GuardsGen
import DxcaCore.Codegen.PeripheralGuardsGen
import DxcaCore.Codegen.SystemGuardsGen

open DxcaCore.Codegen

def main (args : List String) : IO UInt32 := do
  match args with
  | ["id_space"] =>
    IO.print renderIdSpaceHeader
    return 0
  | ["pcm_format"] =>
    IO.print renderPcmFormatHeader
    return 0
  | ["midi_tables"] =>
    IO.print renderMidiTablesHeader
    return 0
  | ["wire_validate"] =>
    IO.print renderWireValidateHeader
    return 0
  | ["frontend_math"] =>
    IO.print renderFrontendMathHeader
    return 0
  | ["efx_schema"] =>
    IO.print renderEfxSchemaHeader
    return 0
  | ["spatial_ca"] =>
    IO.print renderSpatialCaHeader
    return 0
  | ["peripheral_sem"] =>
    IO.print renderPeripheralSemHeader
    return 0
  | ["wasapi_guards"] =>
    IO.print renderWasapiGuardsHeader
    return 0
  | ["xa2_guards"] =>
    IO.print renderXa2GuardsHeader
    return 0
  | ["peripheral_guards"] =>
    IO.print renderPeripheralGuardsHeader
    return 0
  | ["system_guards"] =>
    IO.print renderSystemGuardsHeader
    return 0
  | _ =>
    IO.eprintln "usage: dxca-core-lean-codegen <id_space|pcm_format|midi_tables|wire_validate|frontend_math|efx_schema|spatial_ca|peripheral_sem|wasapi_guards|xa2_guards|peripheral_guards|system_guards>"
    return 2
