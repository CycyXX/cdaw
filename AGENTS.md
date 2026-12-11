# Instructions for agents

## Version number

With every change, increase the third number of the version by one (0.1.0 becomes 0.1.1), in the same commit as the change.
The version is set in one place: `project(CDAW VERSION ...)` in `CMakeLists.txt`.
Leave the first two numbers alone unless asked.

## Don't overload the user's machine

The user works on this machine while you do: a 30 GB laptop, often with CDAW and its Wine-bridged plugins (several GB) running. An unrestricted build once ran it out of memory and it had to be rebooted (about 25 `cc1plus` jobs of JUCE/Tracktion code; `nice` limits CPU, not memory).

- Never run a build with the default parallelism. `scripts/build.sh` sets no job limit, so set one: `CMAKE_BUILD_PARALLEL_LEVEL=4 ./scripts/build.sh ...`. Use fewer on request, more only if the user says so.
- Before a build, look at `free -h` and `ps` for what is already running. If memory is under about 8 GB available, or a CDAW session is loading plugins, wait or ask.
- Build only the target you need. The first build after a fresh checkout or a header change touches about 200 files: say so and ask before starting it.
- Run the tests that cover your change first (`CDAW_Tests "<test name>"` or a category). Ask before the full suite, and run it once, not repeatedly. Run it at `nice -n 19`.
- Don't start CDAW, Wine or audio sessions, and don't stop processes you didn't start.
- Don't run several heavy jobs at once (build and tests, or parallel agents building).

## Commit when the tests are green

When you have changed something, run the tests (within the limits above: the ones that cover your change, the full suite only after asking). Once they are green, commit the change without being asked.
Commit only the files you changed, with the version bump above in the same commit; other uncommitted work in the tree isn't yours to commit.
If tests fail, say which ones and don't commit until they pass, unless the user tells you to commit anyway.
Pushing is separate: don't push unless asked.
