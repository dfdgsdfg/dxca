// Canonical doorbell state transition table for SharedControlRing.
// Consumed by both C++ ControlRingModel and scripts/codegen/gen_tla_transition_table.py.
// Format: DXCA_DOORBELL_TRANSITION(FromPc, Event, SafeNextPc, UnsafeNextPc)
DXCA_DOORBELL_TRANSITION("Running", "TrySleep", "SetSleep", "SetSleep")
DXCA_DOORBELL_TRANSITION("SetSleep", "CommitSleep", "Recheck", "Asleep")
DXCA_DOORBELL_TRANSITION("Recheck", "QueueNonEmpty", "Running", "Running")
DXCA_DOORBELL_TRANSITION("Recheck", "QueueEmpty", "Asleep", "Asleep")
DXCA_DOORBELL_TRANSITION("Asleep", "ProdWake", "Running", "Running")
