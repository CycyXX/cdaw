# Instructions for agents

## Version number

With every change, increase the third number of the version by one (0.1.0 becomes 0.1.1), in the same commit as the change.
The version is set in one place: `project(CDAW VERSION ...)` in `CMakeLists.txt`.
Leave the first two numbers alone unless asked.

## Commit when the tests are green

When you have changed something, run the tests. Once they are green, commit the change without being asked.
Commit only the files you changed, with the version bump above in the same commit; other uncommitted work in the tree isn't yours to commit.
If tests fail, say which ones and don't commit until they pass, unless the user tells you to commit anyway.
Pushing is separate: don't push unless asked.
