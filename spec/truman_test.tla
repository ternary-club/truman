---- MODULE truman_test ----
EXTENDS truman

CONDITIONS == <<-5, -1, 0, 1, 5>>

ifRunsFirstTrueBranch ==
  \A i, j \in 1..Len(CONDITIONS) :
    runIf(CONDITIONS[i], CONDITIONS[j]) = ifBranch(<<CONDITIONS[i], CONDITIONS[j]>>) + 1

falseAndUnknownSkipBranch ==
  /\ ifBranch(<<-1, 0>>) = 2
  /\ ifBranch(<<0, 1>>) = 1
  /\ ifBranch(<<1, 1>>) = 0

whenSelectsArmBySign == \A i \in 1..Len(CONDITIONS) : runWhen(CONDITIONS[i]) = whenArm(CONDITIONS[i])

RECURSIVE sum(_)
sum(values) == IF values = <<>> THEN 0 ELSE Head(values) + sum(Tail(values))

forMatches(a, b, step) ==
  LET m == runFor3(a, b, step)
      values == forValues(a, b, step, 30)
  IN /\ m.mode = "exit"
     /\ T!Val(m.regs[ROW_D]) = Len(values)
     /\ T!Val(m.regs[ROW_C]) = sum(values)

forCountsLikeTheContract ==
  /\ forMatches(1, 5, 1)
  /\ forMatches(10, -2, -4)
  /\ forMatches(5, 1, 1)
  /\ forMatches(0, 0, 1)
  /\ forMatches(-3, 3, 2)
  /\ forMatches(3, 3, -1)

forNegativeStepValues == forValues(10, -2, -4, 30) = <<10, 6, 2, -2>>

conventionUnderTest == FOLLOWED

unsavedFramePointer == [saveFp |-> FALSE, releaseFrame |-> TRUE]

leakedFrame == [saveFp |-> TRUE, releaseFrame |-> FALSE]

callReturnsResultAndPreservesCalleeSaved == \A n \in 0..4 : conforms(n, 20, FOLLOWED)

recursiveCallConforms == conforms(3, 20, conventionUnderTest)

recursionDepth ==
  LET want == predictSum(4, 20)
  IN want.status = 0 /\ want.depth = 5 /\ want.result = 10

frameStackOverflowExits98 ==
  /\ predictSum(12, 20).status = OVERFLOW_STATUS
  /\ conforms(12, 20, FOLLOWED)

lastFrameThatFits ==
  /\ predictSum(9, 20).status = 0
  /\ predictSum(10, 20).status = OVERFLOW_STATUS
  /\ conforms(9, 20, FOLLOWED)
  /\ conforms(10, 20, FOLLOWED)

returnRestoresCallerFrame ==
  LET c0 == start(100, 30, 7, 3)
      c1 == clobberE(enter(enter(c0, 5), 4), 9)
      c2 == leave(c1)
  IN /\ consistent(c1)
     /\ consistent(c2)
     /\ depth(c2) = 1
     /\ c2.top = 105
     /\ c2.fp = 100
     /\ c2.e = 3
     /\ unwind(c1, 2) = [c0 EXCEPT !.maxDepth = 2, !.request = 4]

twoFrames == enter(enter(start(0, 30, -1, 0), 4), 4)

framesUnderTest == twoFrames

brokenContiguity == [twoFrames EXCEPT !.frames[2].base = 5]

framesConsistent == consistent(framesUnderTest)

VARIABLE checked

Init == checked = TRUE

Next == UNCHANGED checked
====
