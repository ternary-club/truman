module truman {
  import taylor as T from "../../taylor/spec/taylor"

  pure val ROW_A = 0
  pure val ROW_B = 1
  pure val ROW_C = 2
  pure val ROW_D = 3
  pure val ROW_E = 4
  pure val ROW_F = 5
  pure val ROW_G = 6
  pure val ROW_H = 7

  pure val ARGUMENT_ROWS = [ROW_A, ROW_B, ROW_C, ROW_D]
  pure val RESULT_ROW = ROW_A
  pure val CALLEE_SAVED_ROWS = Set(ROW_E, ROW_F)
  pure val FRAME_POINTER_ROW = ROW_F
  pure val OVERFLOW_STATUS = 98
  pure val MIN_FRAME = 3


  pure def isTrue(x: int): bool = x > 0

  pure def ifBranch(conds: List[int]): int =
    conds.indices().filter(i => isTrue(conds[i])).fold(conds.length(), (best, i) => if (i < best) i else best)

  pure def whenArm(x: int): int = T::sign(x)

  type Loop = { i: int, values: List[int], done: bool }

  pure def forValues(a: int, b: int, step: int, fuel: int): List[int] =
    range(0, fuel).foldl({ i: a, values: [], done: false }, (acc, k) =>
      if (acc.done) acc
      else if (if (step > 0) acc.i > b else acc.i < b) acc.with("done", true)
      else acc.with("values", acc.values.append(acc.i)).with("i", acc.i + step)
    ).values

  pure def frameSize(slots: int, temps: int): int = if (slots + temps < MIN_FRAME) MIN_FRAME else slots + temps


  type Frame = { base: int, size: int, savedFp: int, savedE: int }

  type Calls = {
    frames: List[Frame],
    base: int,
    top: int,
    limit: int,
    fp: int,
    e: int,
    mode: str,
    exitStatus: int,
    maxDepth: int,
    request: int
  }

  pure def start(base: int, capacity: int, fp: int, e: int): Calls =
    { frames: [], base: base, top: base, limit: base + capacity, fp: fp, e: e, mode: "run", exitStatus: 0, maxDepth: 0, request: 0 }

  pure def depth(c: Calls): int = c.frames.length()

  pure def enter(c: Calls, frame: int): Calls =
    if (c.mode != "run") c
    else if (c.top + frame > c.limit) c.with("mode", "exit").with("exitStatus", OVERFLOW_STATUS).with("request", frame)
    else {
      val f = { base: c.top, size: frame, savedFp: c.fp, savedE: c.e }
      val frames = c.frames.append(f)
      c.with("frames", frames).with("fp", c.top).with("top", c.top + frame).with("request", frame)
        .with("maxDepth", if (frames.length() > c.maxDepth) frames.length() else c.maxDepth)
    }

  pure def clobberE(c: Calls, value: int): Calls = if (c.mode != "run") c else c.with("e", value)

  pure def leave(c: Calls): Calls =
    if (c.mode != "run" or depth(c) == 0) c
    else {
      val f = c.frames[depth(c) - 1]
      c.with("frames", c.frames.slice(0, depth(c) - 1)).with("top", f.base).with("fp", f.savedFp).with("e", f.savedE)
    }

  pure def nest(c: Calls, frame: int, count: int): Calls = range(0, count).foldl(c, (acc, k) => enter(acc, frame))

  pure def unwind(c: Calls, count: int): Calls = range(0, count).foldl(c, (acc, k) => leave(acc))

  pure def contiguous(c: Calls): bool = and {
    depth(c) == 0 or c.frames[0].base == c.base,
    1.to(depth(c) - 1).forall(i => c.frames[i].base == c.frames[i - 1].base + c.frames[i - 1].size),
    1.to(depth(c) - 1).forall(i => c.frames[i].savedFp == c.frames[i - 1].base),
  }

  pure def consistent(c: Calls): bool = and {
    contiguous(c),
    c.top == c.base + c.frames.foldl(0, (s, f) => s + f.size),
    c.top <= c.limit,
    depth(c) == 0 or c.fp == c.frames[depth(c) - 1].base,
    c.frames.foldl(true, (ok, f) => ok and f.size >= MIN_FRAME),
    c.mode == "exit" implies c.exitStatus == OVERFLOW_STATUS,
  }


  pure def word(row: int): int = T::regField(row, 3)

  pure def ins(op: int, a: int, b: int, imm: int): int = T::encode(op, a, b, 0, imm)

  pure val NOP = ins(1, 0, 0, 0)
  pure val HALT_WORD = ins(2, 0, 0, 0)
  pure val COND_GREATER = 1 + 3 * 1
  pure val COND_AT_MOST = 1 + 3 * (-1)

  pure def br3(minus: int, zero: int, plus: int): List[int] =
    [T::encode(9, 0, 0, 1, 0), minus + zero * T::pow3(9) + plus * T::pow3(18)]

  type Convention = { saveFp: bool, releaseFrame: bool }

  pure val FOLLOWED = { saveFp: true, releaseFrame: true }

  pure val SUM_FRAME = 6
  pure val TOP_ADDRESS = 84
  pure val FRAMES_ADDRESS = 87
  pure val CALLER_E = 111
  pure val CALLER_F = 222

  pure def sumProgram(n: int, frameWords: int, conv: Convention): List[int] = {
    val limit = FRAMES_ADDRESS + 3 * frameWords
    val code = [
      ins(12, word(ROW_E), 0, CALLER_E),
      ins(12, word(ROW_F), 0, CALLER_F),
      ins(12, word(ROW_A), 0, n),
      ins(5, 0, 0, 3),
      HALT_WORD,
      if (conv.saveFp) ins(14, word(ROW_F), 0, 0) else NOP,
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
      if (conv.releaseFrame) ins(11, word(ROW_F), 0, TOP_ADDRESS) else NOP,
      if (conv.saveFp) ins(15, word(ROW_F), 0, 0) else NOP,
      ins(6, 0, 0, 0),
      ins(12, word(ROW_A), 0, OVERFLOW_STATUS),
      ins(3, 0, 0, 0),
      FRAMES_ADDRESS,
    ]
    code.concat(range(0, frameWords).foldl([], (acc, k) => acc.append(0)))
  }

  pure def runFor(m: T::Machine, steps: int): T::Machine = range(0, steps).foldl(m, (acc, k) => T::stepMachine(acc))

  pure def runSum(n: int, frameWords: int, conv: Convention): T::Machine = {
    val program = sumProgram(n, frameWords, conv)
    runFor(T::load(program, 3 * program.length() + 6 * (n + 4), 5000, []), 40 * (n + 2))
  }

  type Outcome = { status: int, result: int, depth: int }

  pure def predictSum(n: int, frameWords: int): Outcome = {
    val c = nest(start(FRAMES_ADDRESS, 3 * frameWords, CALLER_F, CALLER_E), SUM_FRAME, n + 1)
    if (c.mode == "exit") { status: c.exitStatus, result: 0, depth: depth(c) }
    else { status: 0, result: n * (n + 1) / 2, depth: c.maxDepth }
  }

  pure def conforms(n: int, frameWords: int, conv: Convention): bool = {
    val m = runSum(n, frameWords, conv)
    val want = predictSum(n, frameWords)
    if (want.status == OVERFLOW_STATUS) and {
      m.mode == "exit",
      m.exitStatus == OVERFLOW_STATUS,
      m.events.length() == 1,
    }
    else and {
      m.mode == "exit",
      m.exitStatus == 0,
      m.regs[RESULT_ROW] == want.result,
      m.regs[ROW_E] == CALLER_E,
      m.regs[ROW_F] == CALLER_F,
      T::cell(m, TOP_ADDRESS) == FRAMES_ADDRESS,
      m.sp == m.size,
    }
  }

  pure def ifProgram(c1: int, c2: int): List[int] =
    [ins(12, word(ROW_H), 0, c1)].concat(br3(6, 6, 0))
      .concat([ins(12, word(ROW_D), 0, 1), ins(4, 0, 0, 18), ins(12, word(ROW_H), 0, c2)])
      .concat(br3(6, 6, 0))
      .concat([ins(12, word(ROW_D), 0, 2), ins(4, 0, 0, 3), ins(12, word(ROW_D), 0, 3), HALT_WORD])

  pure def runIf(c1: int, c2: int): int = runFor(T::load(ifProgram(c1, c2), 81, 100, []), 20).regs[ROW_D]

  pure def whenProgram(x: int): List[int] =
    [ins(12, word(ROW_H), 0, x)].concat(br3(0, 6, 12))
      .concat([ins(12, word(ROW_D), 0, -1), ins(4, 0, 0, 9), ins(12, word(ROW_D), 0, 0), ins(4, 0, 0, 3),
               ins(12, word(ROW_D), 0, 1), HALT_WORD])

  pure def runWhen(x: int): int = runFor(T::load(whenProgram(x), 81, 100, []), 20).regs[ROW_D]

  pure def forProgram(a: int, b: int, step: int): List[int] =
    [ins(12, word(ROW_A), 0, a), ins(12, word(ROW_B), 0, b), ins(27, word(ROW_A), word(ROW_B), 0)]
      .concat(if (step > 0) br3(0, 0, 12) else br3(12, 0, 0))
      .concat([ins(24, word(ROW_D), 0, 0), ins(16, word(ROW_C), word(ROW_A), 0), ins(26, word(ROW_A), 0, step),
               ins(4, 0, 0, -21), HALT_WORD])

  pure def runFor3(a: int, b: int, step: int): T::Machine = runFor(T::load(forProgram(a, b, step), 243, 400, []), 200)


  pure val CAPACITY = 18

  var calls: Calls
  var previousCalls: Calls

  action init = {
    nondet e = (-5).to(5).oneOf()
    val c = start(0, CAPACITY, -1, e)
    all { calls' = c, previousCalls' = c }
  }

  action step = all {
    previousCalls' = calls,
    nondet frame = MIN_FRAME.to(9).oneOf()
    nondet value = (-5).to(5).oneOf()
    nondet choice = 0.to(2).oneOf()
    calls' = if (choice == 0) enter(calls, frame) else if (choice == 1) leave(calls) else clobberE(calls, value),
  }

  val invConsistent = consistent(calls)

  val invStoppedIsAbsorbing = previousCalls.mode != "run" implies calls == previousCalls

  val invReturnRestoresCaller = (calls.mode == "run" and depth(calls) < depth(previousCalls)) implies and {
    calls.top == previousCalls.frames[depth(previousCalls) - 1].base,
    calls.fp == previousCalls.frames[depth(previousCalls) - 1].savedFp,
    calls.e == previousCalls.frames[depth(previousCalls) - 1].savedE,
  }

  val invOverflowOnlyWhenFull = (calls.mode == "exit" and previousCalls.mode == "run") implies and {
    previousCalls.top + calls.request > previousCalls.limit,
    calls.frames == previousCalls.frames,
  }

  val invCallFitsOrExits = (calls.mode == "run" and depth(calls) > depth(previousCalls)) implies
    previousCalls.top + calls.request <= previousCalls.limit

  val invariants = and {
    invConsistent, invStoppedIsAbsorbing, invReturnRestoresCaller, invOverflowOnlyWhenFull, invCallFitsOrExits,
  }

  val witnessNoOverflow = calls.mode != "exit"
  val witnessNoDeepRecursion = calls.maxDepth < 4
  val witnessNoReturn = calls.maxDepth == depth(calls)
}
