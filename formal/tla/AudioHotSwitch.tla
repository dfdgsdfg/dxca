---------------------------- MODULE AudioHotSwitch -----------------------------
EXTENDS Naturals, HotSwitchTransitionTable

CONSTANTS Rates, MaxSwitches, AllowStaleMix

VARIABLES unitRunning, configuredRate, pendingRate, reconfigCount, lastMixedRate, inCallback

vars == <<unitRunning, configuredRate, pendingRate, reconfigCount, lastMixedRate, inCallback>>

TypeOK ==
  /\ unitRunning \in BOOLEAN
  /\ configuredRate \in Rates
  /\ pendingRate \in Rates
  /\ reconfigCount \in 0..MaxSwitches
  /\ lastMixedRate \in Rates
  /\ inCallback \in BOOLEAN

Init ==
  /\ unitRunning = TRUE
  /\ configuredRate = 48000
  /\ pendingRate = 48000
  /\ reconfigCount = 0
  /\ lastMixedRate = 48000
  /\ inCallback = FALSE

EnterCallback ==
  /\ unitRunning
  /\ ~inCallback
  /\ inCallback' = TRUE
  /\ lastMixedRate' = configuredRate
  /\ UNCHANGED <<unitRunning, configuredRate, pendingRate, reconfigCount>>

ExitCallback ==
  /\ inCallback
  /\ inCallback' = FALSE
  /\ UNCHANGED <<unitRunning, configuredRate, pendingRate, reconfigCount, lastMixedRate>>

RequestSwitch(r) ==
  /\ r \in Rates
  /\ r # configuredRate
  /\ reconfigCount < MaxSwitches
  /\ pendingRate' = r
  /\ IF HotSwitchDirectUpdateOnRequest(AllowStaleMix)
     THEN /\ configuredRate' = r
          /\ reconfigCount' = reconfigCount + 1
          /\ UNCHANGED <<unitRunning, lastMixedRate, inCallback>>
     ELSE /\ UNCHANGED <<unitRunning, configuredRate, reconfigCount, lastMixedRate, inCallback>>

CompleteSwitchBarrier ==
  /\ pendingRate # configuredRate
  /\ HotSwitchCanCompleteBarrier(inCallback)
  /\ unitRunning' = HotSwitchNextRunning(unitRunning, "CompleteSwitchBarrier")
  /\ configuredRate' = pendingRate
  /\ lastMixedRate' = pendingRate
  /\ reconfigCount' = reconfigCount + 1
  /\ UNCHANGED <<pendingRate, inCallback>>

PauseForSwitch ==
  /\ pendingRate # configuredRate
  /\ HotSwitchCanPause(unitRunning, inCallback)
  /\ unitRunning' = HotSwitchNextRunning(unitRunning, "PauseForSwitch")
  /\ UNCHANGED <<configuredRate, pendingRate, reconfigCount, lastMixedRate, inCallback>>

Done ==
  /\ reconfigCount = MaxSwitches
  /\ ~inCallback
  /\ UNCHANGED vars

Next ==
  \/ EnterCallback
  \/ ExitCallback
  \/ (\E r \in Rates : RequestSwitch(r))
  \/ PauseForSwitch
  \/ CompleteSwitchBarrier
  \/ Done

Spec == Init /\ [][Next]_vars

NoStaleRateMix ==
  ~inCallback \/ lastMixedRate = configuredRate

================================================================================
