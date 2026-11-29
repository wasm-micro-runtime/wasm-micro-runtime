# Legacy exception handling regression tests

These tests cover normal execution, a typed catch across a function call,
`catch_all` returning a value, and `catch_all` rethrowing an uncaught exception.
Each invocation has a timeout so a dispatch-loop regression fails rather than
hanging the test runner.

Build `iwasm` with `WAMR_BUILD_INTERP=1`, `WAMR_BUILD_FAST_INTERP=0`, and
`WAMR_BUILD_EXCE_HANDLING=1`. Run with Python 3 and WABT's `wat2wasm`:

```sh
python test_exception_handling.py --iwasm /path/to/iwasm
```

Use `--wat2wasm /path/to/wat2wasm` if WABT is not on `PATH`.

Run against both dispatch configurations. MSVC uses switch-based dispatch;
for GCC/Clang, configure with
`-DCMAKE_C_FLAGS=-DWASM_ENABLE_LABELS_AS_VALUES=0` to exercise that path,
and without that override to exercise computed-goto dispatch.
