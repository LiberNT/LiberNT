# Applications

How the larger LiberNT applications are built inside.

- [Capture](capture.md)

## Self-test

The tests of an application live in its own `apitests` directory. `add_self_test` in its `CMakeLists.txt` builds them into the application itself, in debug builds only, and `wWinMain` calls `SelfTest` before anything else.

- `<application> /selftest` runs every test, `<application> /selftest <test>` one of them. The exit code is the number of failures, and the results go to the standard output.
- A test that starts the application starts `GetModuleFileNameW(NULL)`, so it always tests the program it is part of.
- `START_TEST` registers a test by itself. There is no list to keep.
