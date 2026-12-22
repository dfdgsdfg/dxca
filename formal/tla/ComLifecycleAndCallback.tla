----------------------- MODULE ComLifecycleAndCallback -----------------------
EXTENDS Naturals, ComLifecycleTransitionTable

CONSTANTS AllowUnsafeResurrection, AllowLockHeldCallback, AllowTimedOutJoin

VARIABLES refCount, objState, registryLock, inCallback, workerState

vars == <<refCount, objState, registryLock, inCallback, workerState>>

ObjStates == {"Alive", "Destroying", "Freed"}
WorkerStates == {"Stopped", "Running", "Joining"}

TypeOK ==
  /\ refCount \in 0..2
  /\ objState \in ObjStates
  /\ registryLock \in BOOLEAN
  /\ inCallback \in BOOLEAN
  /\ workerState \in WorkerStates

Init ==
  /\ refCount = 1
  /\ objState = "Alive"
  /\ registryLock = FALSE
  /\ inCallback = FALSE
  /\ workerState = "Running"

AcquireRegistryLock ==
  /\ ~registryLock
  /\ ~inCallback
  /\ registryLock' = TRUE
  /\ UNCHANGED <<refCount, objState, inCallback, workerState>>

ReleaseRegistryLock ==
  /\ registryLock
  /\ ~inCallback
  /\ registryLock' = FALSE
  /\ UNCHANGED <<refCount, objState, inCallback, workerState>>

\* Safe TryAddRef: CAS succeeds strictly when refCount > 0 (never resurrects 0 -> 1).
TryAddRefSnapshot ==
  /\ registryLock
  /\ refCount > 0
  /\ refCount < 2
  /\ objState = "Alive"
  /\ refCount' = refCount + 1
  /\ UNCHANGED <<objState, registryLock, inCallback, workerState>>

\* Mutant unsafe AddRef during Destroying (resurrects refCount 0 -> 1).
UnsafeResurrectAddRef ==
  /\ AllowUnsafeResurrection
  /\ registryLock
  /\ objState = "Destroying"
  /\ refCount = 0
  /\ refCount' = 1
  /\ UNCHANGED <<objState, registryLock, inCallback, workerState>>

ReleaseToZero ==
  /\ refCount = 1
  /\ objState = "Alive"
  /\ ~inCallback
  /\ refCount' = 0
  /\ objState' = ComObjNextState(objState, "ReleaseToZero")
  /\ UNCHANGED <<registryLock, inCallback, workerState>>

ReleaseNonZero ==
  /\ refCount = 2
  /\ objState = "Alive"
  /\ refCount' = 1
  /\ UNCHANGED <<objState, registryLock, inCallback, workerState>>

BeginJoinWorker ==
  /\ objState = "Destroying"
  /\ workerState = "Running"
  /\ workerState' = ComWorkerNextState(workerState, "BeginJoin")
  /\ UNCHANGED <<refCount, objState, registryLock, inCallback>>

WorkerExits ==
  /\ workerState = "Joining"
  /\ workerState' = ComWorkerNextState(workerState, "WorkerExits")
  /\ UNCHANGED <<refCount, objState, registryLock, inCallback>>

FinishDestroy ==
  /\ objState = "Destroying"
  /\ ComFinishDestroyAllowed(registryLock, inCallback, workerState, AllowTimedOutJoin)
  /\ objState' = ComObjNextState(objState, "FinishDestroy")
  /\ UNCHANGED <<refCount, registryLock, inCallback, workerState>>

EnterCallbackSafe ==
  /\ ~registryLock
  /\ ~inCallback
  /\ objState = "Alive"
  /\ inCallback' = TRUE
  /\ UNCHANGED <<refCount, objState, registryLock, workerState>>

EnterCallbackWhileLocked ==
  /\ AllowLockHeldCallback
  /\ registryLock
  /\ ~inCallback
  /\ objState = "Alive"
  /\ inCallback' = TRUE
  /\ UNCHANGED <<refCount, objState, registryLock, workerState>>

ExitCallback ==
  /\ inCallback
  /\ inCallback' = FALSE
  /\ UNCHANGED <<refCount, objState, registryLock, workerState>>

Done ==
  /\ objState = "Freed"
  /\ UNCHANGED vars

Next ==
  \/ AcquireRegistryLock
  \/ ReleaseRegistryLock
  \/ TryAddRefSnapshot
  \/ UnsafeResurrectAddRef
  \/ ReleaseToZero
  \/ ReleaseNonZero
  \/ BeginJoinWorker
  \/ WorkerExits
  \/ FinishDestroy
  \/ EnterCallbackSafe
  \/ EnterCallbackWhileLocked
  \/ ExitCallback
  \/ Done

Spec == Init /\ [][Next]_vars

NoResurrection ==
  ~(objState \in {"Destroying", "Freed"} /\ refCount > 0)

NoLockHeldCallback ==
  ~(inCallback /\ registryLock)

NoWorkerUaf ==
  ~(objState = "Freed" /\ workerState \in {"Running", "Joining"})

================================================================================
