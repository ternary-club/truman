---- MODULE truman ----
EXTENDS Integers, Sequences, FiniteSets

T == INSTANCE taylor

ROW_A == 0
ROW_B == 1
ROW_C == 2
ROW_D == 3
ROW_E == 4
ROW_F == 5
ROW_G == 6
ROW_H == 7

ARGUMENT_ROWS == <<ROW_A, ROW_B, ROW_C, ROW_D>>
RESULT_ROW == ROW_A
CALLEE_SAVED_ROWS == {ROW_E, ROW_F}
FRAME_POINTER_ROW == ROW_F
OVERFLOW_STATUS == 98
MIN_FRAME == 3

isTrue(x) == x > 0

ifBranch(conds) ==
  LET taken == {i \in 0..(Len(conds) - 1) : isTrue(conds[i + 1])}
  IN IF taken = {} THEN Len(conds) ELSE CHOOSE i \in taken : \A j \in taken : i <= j

whenArm(x) == IF x > 0 THEN 1 ELSE IF x < 0 THEN -1 ELSE 0

RECURSIVE forValues(_, _, _, _)
forValues(a, b, step, fuel) ==
  IF fuel = 0 \/ (IF step > 0 THEN a > b ELSE a < b) THEN <<>>
  ELSE <<a>> \o forValues(a + step, b, step, fuel - 1)

frameSize(slots, temps) == IF slots + temps < MIN_FRAME THEN MIN_FRAME ELSE slots + temps

start(base, capacity, fp, e) ==
  [frames |-> <<>>, base |-> base, top |-> base, limit |-> base + capacity, fp |-> fp, e |-> e,
   mode |-> "run", exitStatus |-> 0, maxDepth |-> 0, request |-> 0]

depth(c) == Len(c.frames)

enter(c, frame) ==
  IF c.mode # "run" THEN c
  ELSE IF c.top + frame > c.limit THEN [c EXCEPT !.mode = "exit", !.exitStatus = OVERFLOW_STATUS, !.request = frame]
  ELSE LET frames == Append(c.frames, [base |-> c.top, size |-> frame, savedFp |-> c.fp, savedE |-> c.e])
       IN [c EXCEPT !.frames = frames, !.fp = c.top, !.top = c.top + frame, !.request = frame,
                    !.maxDepth = IF Len(frames) > c.maxDepth THEN Len(frames) ELSE c.maxDepth]

clobberE(c, value) == IF c.mode # "run" THEN c ELSE [c EXCEPT !.e = value]

leave(c) ==
  IF c.mode # "run" \/ depth(c) = 0 THEN c
  ELSE LET f == c.frames[depth(c)]
       IN [c EXCEPT !.frames = SubSeq(c.frames, 1, depth(c) - 1), !.top = f.base, !.fp = f.savedFp, !.e = f.savedE]

RECURSIVE nest(_, _, _)
nest(c, frame, count) == IF count = 0 THEN c ELSE nest(enter(c, frame), frame, count - 1)

RECURSIVE unwind(_, _)
unwind(c, count) == IF count = 0 THEN c ELSE unwind(leave(c), count - 1)

RECURSIVE totalSize(_)
totalSize(frames) == IF frames = <<>> THEN 0 ELSE Head(frames).size + totalSize(Tail(frames))

contiguous(c) ==
  /\ depth(c) = 0 \/ c.frames[1].base = c.base
  /\ \A i \in 2..depth(c) : c.frames[i].base = c.frames[i - 1].base + c.frames[i - 1].size
  /\ \A i \in 2..depth(c) : c.frames[i].savedFp = c.frames[i - 1].base

consistent(c) ==
  /\ contiguous(c)
  /\ c.top = c.base + totalSize(c.frames)
  /\ c.top <= c.limit
  /\ depth(c) = 0 \/ c.fp = c.frames[depth(c)].base
  /\ \A i \in 1..depth(c) : c.frames[i].size >= MIN_FRAME
  /\ c.mode = "exit" => c.exitStatus = OVERFLOW_STATUS

word(row) == T!regField(row, 3)

ins(op, a, b, imm) == T!encode(op, a, b, 0, imm)

NOP == ins(1, 0, 0, 0)
HALT_WORD == ins(2, 0, 0, 0)
COND_GREATER == 1 + 3 * 1
COND_AT_MOST == 1 + 3 * (-1)

br3(minus, zero, plus) == <<T!encode(9, 0, 0, 1, 0), T!fromTrytes(<<minus, zero, plus>>)>>

FOLLOWED == [saveFp |-> TRUE, releaseFrame |-> TRUE]

SUM_FRAME == 6
TOP_ADDRESS == 84
FRAMES_ADDRESS == 87
CALLER_E == 111
CALLER_F == 222

sumProgram(n, frameWords, conv) ==
  LET limit == FRAMES_ADDRESS + 3 * frameWords
      code == <<
        ins(12, word(ROW_E), 0, CALLER_E),
        ins(12, word(ROW_F), 0, CALLER_F),
        ins(12, word(ROW_A), 0, n),
        ins(5, 0, 0, 3),
        HALT_WORD,
        IF conv.saveFp THEN ins(14, word(ROW_F), 0, 0) ELSE NOP,
        ins(10, word(ROW_F), 0, TOP_ADDRESS),
        ins(13, word(ROW_G), word(ROW_F), 0),
        ins(26, word(ROW_G), 0, SUM_FRAME),
        ins(11, word(ROW_G), 0, TOP_ADDRESS),
        ins(28, word(ROW_G), 0, limit),
        ins(8, COND_GREATER, 0, 3 * (26 - 12)),
        ins(11, word(ROW_A), word(ROW_F), 0),
        ins(28, word(ROW_A), 0, 0),
        ins(8, COND_AT_MOST, 0, 3 * (22 - 15)),
        ins(26, word(ROW_A), 0, -1),
        ins(5, 0, 0, 3 * (5 - 17)),
        ins(11, word(ROW_A), word(ROW_F), 3),
        ins(10, word(ROW_A), word(ROW_F), 0),
        ins(10, word(ROW_B), word(ROW_F), 3),
        ins(16, word(ROW_A), word(ROW_B), 0),
        ins(4, 0, 0, 3 * (23 - 22)),
        ins(12, word(ROW_A), 0, 0),
        IF conv.releaseFrame THEN ins(11, word(ROW_F), 0, TOP_ADDRESS) ELSE NOP,
        IF conv.saveFp THEN ins(15, word(ROW_F), 0, 0) ELSE NOP,
        ins(6, 0, 0, 0),
        ins(12, word(ROW_A), 0, OVERFLOW_STATUS),
        ins(3, 0, 0, 0),
        T!Big(FRAMES_ADDRESS)
      >>
  IN code \o [k \in 1..frameWords |-> T!Zero]

runSum(n, frameWords, conv) ==
  LET program == sumProgram(n, frameWords, conv)
  IN T!runFor(T!load(program, 3 * Len(program) + 6 * (n + 4), 5000, <<>>), 40 * (n + 2))

predictSum(n, frameWords) ==
  LET c == nest(start(FRAMES_ADDRESS, 3 * frameWords, CALLER_F, CALLER_E), SUM_FRAME, n + 1)
  IN IF c.mode = "exit" THEN [status |-> c.exitStatus, result |-> 0, depth |-> depth(c)]
     ELSE [status |-> 0, result |-> (n * (n + 1)) \div 2, depth |-> c.maxDepth]

conforms(n, frameWords, conv) ==
  LET m == runSum(n, frameWords, conv)
      want == predictSum(n, frameWords)
  IN IF want.status = OVERFLOW_STATUS THEN
       /\ m.mode = "exit"
       /\ T!Val(m.exitStatus) = OVERFLOW_STATUS
       /\ Len(m.events) = 1
     ELSE
       /\ m.mode = "exit"
       /\ T!Val(m.exitStatus) = 0
       /\ T!Val(m.regs[RESULT_ROW]) = want.result
       /\ T!Val(m.regs[ROW_E]) = CALLER_E
       /\ T!Val(m.regs[ROW_F]) = CALLER_F
       /\ T!cell(m, TOP_ADDRESS) = FRAMES_ADDRESS
       /\ m.sp = m.size

ifProgram(c1, c2) ==
  <<ins(12, word(ROW_H), 0, c1)>> \o br3(6, 6, 0)
    \o <<ins(12, word(ROW_D), 0, 1), ins(4, 0, 0, 18), ins(12, word(ROW_H), 0, c2)>>
    \o br3(6, 6, 0)
    \o <<ins(12, word(ROW_D), 0, 2), ins(4, 0, 0, 3), ins(12, word(ROW_D), 0, 3), HALT_WORD>>

runIf(c1, c2) == T!Val(T!runFor(T!load(ifProgram(c1, c2), 81, 100, <<>>), 20).regs[ROW_D])

whenProgram(x) ==
  <<ins(12, word(ROW_H), 0, x)>> \o br3(0, 6, 12)
    \o <<ins(12, word(ROW_D), 0, -1), ins(4, 0, 0, 9), ins(12, word(ROW_D), 0, 0), ins(4, 0, 0, 3),
         ins(12, word(ROW_D), 0, 1), HALT_WORD>>

runWhen(x) == T!Val(T!runFor(T!load(whenProgram(x), 81, 100, <<>>), 20).regs[ROW_D])

forProgram(a, b, step) ==
  <<ins(12, word(ROW_A), 0, a), ins(12, word(ROW_B), 0, b), ins(27, word(ROW_A), word(ROW_B), 0)>>
    \o (IF step > 0 THEN br3(0, 0, 12) ELSE br3(12, 0, 0))
    \o <<ins(24, word(ROW_D), 0, 0), ins(16, word(ROW_C), word(ROW_A), 0), ins(26, word(ROW_A), 0, step),
         ins(4, 0, 0, -21), HALT_WORD>>

runFor3(a, b, step) == T!runFor(T!load(forProgram(a, b, step), 243, 400, <<>>), 200)
====
