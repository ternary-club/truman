module truman_test {
  import truman.* from "./truman"

  pure val CONDITIONS = [-5, -1, 0, 1, 5]

  run ifRunsFirstTrueBranchTest = assert(CONDITIONS.indices().forall(i => CONDITIONS.indices().forall(j =>
    runIf(CONDITIONS[i], CONDITIONS[j]) == ifBranch([CONDITIONS[i], CONDITIONS[j]]) + 1)))

  run falseAndUnknownSkipBranchTest = assert(and {
    ifBranch([-1, 0]) == 2,
    ifBranch([0, 1]) == 1,
    ifBranch([1, 1]) == 0,
  })

  run whenSelectsArmBySignTest = assert(CONDITIONS.foldl(true, (ok, x) => ok and runWhen(x) == whenArm(x)))

  pure def forMatches(a: int, b: int, step: int): bool = {
    val m = runFor3(a, b, step)
    val values = forValues(a, b, step, 30)
    and {
      m.mode == "exit",
      m.regs[ROW_D] == values.length(),
      m.regs[ROW_C] == values.foldl(0, (s, v) => s + v),
    }
  }

  run forCountsLikeTheContractTest = assert(and {
    forMatches(1, 5, 1),
    forMatches(10, -2, -4),
    forMatches(5, 1, 1),
    forMatches(0, 0, 1),
    forMatches(-3, 3, 2),
    forMatches(3, 3, -1),
  })

  run forNegativeStepValuesTest = assert(forValues(10, -2, -4, 30) == [10, 6, 2, -2])

  run callReturnsResultAndPreservesCalleeSavedTest = assert(0.to(4).forall(n => conforms(n, 20, FOLLOWED)))

  run recursionDepthTest = {
    val want = predictSum(4, 20)
    assert(want.status == 0 and want.depth == 5 and want.result == 10)
  }

  run frameStackOverflowExits98Test = assert(and {
    predictSum(12, 20).status == OVERFLOW_STATUS,
    conforms(12, 20, FOLLOWED),
  })

  run lastFrameThatFitsTest = assert(and {
    predictSum(9, 20).status == 0,
    predictSum(10, 20).status == OVERFLOW_STATUS,
    conforms(9, 20, FOLLOWED),
    conforms(10, 20, FOLLOWED),
  })

  run returnRestoresCallerFrameTest = {
    val c0 = start(100, 30, 7, 3)
    val c1 = clobberE(enter(enter(c0, 5), 4), 9)
    val c2 = leave(c1)
    assert(and {
      consistent(c1), consistent(c2),
      depth(c2) == 1, c2.top == 105, c2.fp == 100, c2.e == 3,
      unwind(c1, 2) == c0.with("maxDepth", 2).with("request", 4),
    })
  }

  run harnessDetectsUnsavedFramePointerTest = assert(not(conforms(3, 20, { saveFp: false, releaseFrame: true })))

  run harnessDetectsLeakedFrameTest = assert(not(conforms(3, 20, { saveFp: true, releaseFrame: false })))

  run modelDetectsBrokenContiguityTest = {
    val c = enter(enter(start(0, 30, -1, 0), 4), 4)
    val broken = c.with("frames", c.frames.replaceAt(1, c.frames[1].with("base", 5)))
    assert(consistent(c) and not(consistent(broken)))
  }
}
