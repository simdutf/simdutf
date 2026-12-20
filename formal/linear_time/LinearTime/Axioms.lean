import Lean.Elab.Command
import LinearTime.ScalarKernel
import LinearTime.Transcode
/-! The build fails if a main theorem depends on `sorry` or on a new axiom. -/
open Lean in
run_cmd do
  for t in [``LinearTime.safe_linear, ``LinearTime.safe_spec, ``LinearTime.atomic_linear,
      ``LinearTime.scalarKernel, ``LinearTime.latin1_linear, ``LinearTime.utf16_linear,
      ``LinearTime.utf16_details_spec, ``LinearTime.replacement_linear] do
    for a in ← collectAxioms t do
      unless [``propext, ``Quot.sound, ``Classical.choice].contains a do
        throwError "{t} depends on {a}"
