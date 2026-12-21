------------------------- MODULE DsNotifyProtocol --------------------------
EXTENDS Naturals, DsNotifyProtocolTable

CONSTANTS BufLen, AllowDoubleStop, AllowSpuriousZeroEob

VARIABLES
  playState,
  cursor,
  stopsSincePlay,
  spuriousZeroFired,
  invalidSetWhilePlaying

vars == <<playState, cursor, stopsSincePlay, spuriousZeroFired, invalidSetWhilePlaying>>

TypeOK ==
  /\ playState \in {"Stopped", "PlayingOneShot", "PlayingLoop"}
  /\ cursor \in 0..(BufLen - 1)
  /\ stopsSincePlay \in 0..3
  /\ spuriousZeroFired \in BOOLEAN
  /\ invalidSetWhilePlaying \in BOOLEAN

Init ==
  /\ playState = "Stopped"
  /\ cursor = 0
  /\ stopsSincePlay = 0
  /\ spuriousZeroFired = FALSE
  /\ invalidSetWhilePlaying = FALSE

PlayOneShot ==
  /\ playState' = DsNotifyNextState(playState, "PlayOneShot")
  /\ stopsSincePlay' = 0
  /\ UNCHANGED <<cursor, spuriousZeroFired, invalidSetWhilePlaying>>

PlayLoop ==
  /\ playState' = DsNotifyNextState(playState, "PlayLoop")
  /\ stopsSincePlay' = 0
  /\ UNCHANGED <<cursor, spuriousZeroFired, invalidSetWhilePlaying>>

AdvanceCursor ==
  /\ playState \in {"PlayingOneShot", "PlayingLoop"}
  /\ LET nextPos == (cursor + 1) % BufLen
     IN IF playState = "PlayingOneShot" /\ nextPos = 0
          THEN
            /\ playState' = DsNotifyNextState(playState, "OneShotEob")
            /\ cursor' = 0
            /\ stopsSincePlay' =
                 IF DsNotifyFiresOffsetStop(playState, "OneShotEob", AllowDoubleStop)
                   THEN IF stopsSincePlay < 3 THEN stopsSincePlay + 1 ELSE 3
                   ELSE stopsSincePlay
            /\ spuriousZeroFired' =
                 (spuriousZeroFired \/ ~DsNotifySuppressesZeroCross(playState, "OneShotEob", AllowSpuriousZeroEob))
            /\ UNCHANGED invalidSetWhilePlaying
          ELSE
            /\ playState' = DsNotifyNextState(playState, "Advance")
            /\ cursor' = nextPos
            /\ UNCHANGED <<stopsSincePlay, spuriousZeroFired, invalidSetWhilePlaying>>

StopCall ==
  /\ playState' = DsNotifyNextState(playState, "StopCall")
  /\ stopsSincePlay' =
       IF DsNotifyFiresOffsetStop(playState, "StopCall", AllowDoubleStop)
         THEN IF stopsSincePlay < 3 THEN stopsSincePlay + 1 ELSE 3
         ELSE stopsSincePlay
  /\ UNCHANGED <<cursor, spuriousZeroFired, invalidSetWhilePlaying>>

SetNotifiesCall ==
  /\ playState' = DsNotifyNextState(playState, "SetNotifies")
  /\ invalidSetWhilePlaying' =
       (invalidSetWhilePlaying \/ (playState # "Stopped" /\ DsNotifyAllowsSetNotifies(playState, "SetNotifies")))
  /\ UNCHANGED <<cursor, stopsSincePlay, spuriousZeroFired>>

Next ==
  \/ PlayOneShot
  \/ PlayLoop
  \/ AdvanceCursor
  \/ StopCall
  \/ SetNotifiesCall

Spec == Init /\ [][Next]_vars

NoDoubleOffsetStop == stopsSincePlay <= 1
NoSpuriousZeroOnOneShotEob == ~spuriousZeroFired
NoSetNotifiesWhilePlaying == ~invalidSetWhilePlaying

============================================================================
