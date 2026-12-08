---- MODULE random_calls ----
EXTENDS truman

CAPACITY == 18

VARIABLES calls, previousCalls

Init == \E e \in -5..5 : calls = start(0, CAPACITY, -1, e) /\ previousCalls = calls

Enter == \E frame \in MIN_FRAME..9 : calls' = enter(calls, frame)

Leave == calls' = leave(calls)

ClobberE == \E value \in -5..5 : calls' = clobberE(calls, value)

Next == previousCalls' = calls /\ (Enter \/ Leave \/ ClobberE)

invConsistent == consistent(calls)

invStoppedIsAbsorbing == previousCalls.mode # "run" => calls = previousCalls

invReturnRestoresCaller ==
  (calls.mode = "run" /\ depth(calls) < depth(previousCalls)) =>
    LET f == previousCalls.frames[depth(previousCalls)]
    IN calls.top = f.base /\ calls.fp = f.savedFp /\ calls.e = f.savedE

invOverflowOnlyWhenFull ==
  (calls.mode = "exit" /\ previousCalls.mode = "run") =>
    previousCalls.top + calls.request > previousCalls.limit /\ calls.frames = previousCalls.frames

invCallFitsOrExits ==
  (calls.mode = "run" /\ depth(calls) > depth(previousCalls)) =>
    previousCalls.top + calls.request <= previousCalls.limit

witnessNoOverflow == calls.mode # "exit"
witnessNoDeepRecursion == calls.maxDepth < 4
witnessNoReturn == calls.maxDepth = depth(calls)
====
