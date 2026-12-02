# C Logger API
Logger project ported to VS Code with CMake, a Makefile and GitHub Actions.

A small logging library for C with a configuration file that is re-read while
the application runs: change the level, the outputs, the file size or the
rotation, and the application picks the change up. No rebuild, no restart.

## Features

- Static (`libLogger.a`) and shared (`libLogger.so`, `libLogger.dylib`, `Logger.dll`) builds
- Configuration file, re-read on change, on `SIGHUP`, or on demand
- Log directory and file created at launch; an existing file is appended to
- Levels, with per-module overrides (`level.<source file>`)
- Outputs: file, console, syslog (POSIX), any combination
- Text lines (timestamp, level, pid, file, line, message) or JSON lines
- Rotation by size and/or when the day changes, with numbered backups
- Optional async writing from a background thread, with a bounded queue
- Compile-time level stripping for release builds
- Thread-safe; SIGINT/SIGTERM end the session cleanly, with a final `fsync`

## Building

Requirements:
- **Linux / WSL (Ubuntu):** `sudo apt install build-essential cmake ninja-build` (gcc, make, cmake)
- **Windows:** Visual Studio 2022 with the "Desktop development with C++" workload (or MinGW-w64), plus CMake

### VS Code
Open the folder (on Windows/WSL, use the Remote extensions so the Linux tasks run in Ubuntu),
then **Terminal > Run Task**: `Logger - Build Debug (CMake)`, `Logger - Test Debug (CTest)`,
`Logger - Build Release (CMake)`, `Logger - Install Release`, and the Make tasks on Linux/WSL.

### Command line
```
cmake -S . -B build/ubuntu/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/ubuntu/debug --config Debug
ctest --test-dir build/ubuntu/debug -C Debug --output-on-failure
```
Add `-DLOGGER_BUILD_SHARED=OFF` to build only the static library.

Makefile (Linux, WSL, macOS):
```
make test     # build debug, run every sample and test
make release  # release build
```

Requirements: a C11 compiler (gcc, clang, MSVC) and CMake 3.20 or newer, or `make`.

## Using the library

CMake, from an installed copy (`cmake --install build/... --prefix <dir>`):
```cmake
find_package(Logger 1.1 REQUIRED)
target_link_libraries(my_app PRIVATE Logger::Logger)          # static
target_link_libraries(my_app PRIVATE Logger::LoggerShared)    # shared
```

## Configuration file

`key = value`, one per line. `#` and `;` start a comment. Keys are case-insensitive.
`configs/logconfig.conf` is a fully commented example.

| Key | Default | Meaning |
|---|---|---|
| `level` | `INFO` | Minimum level: `OFF`, `FATAL`, `ERROR`, `WARN`, `INFO`, `DEBUG`, `TRACE` (or `0`..`6`) |
| `level.<module>` | — | Level for one source file (name with or without extension), overriding `level` |
| `output` | `file` | Comma-separated: `file`, `console`, `syslog`; or `both`, `none` |
| `format` | `text` | `text` or `json` |
| `file` | `logs/output_logs.log` | Log file, relative to the working directory |
| `console` | `stderr` | `stdout` or `stderr` |
| `syslog_ident` | `logger` | Identity in syslog (POSIX) |
| `max_file_size` | `0` | Rotate before the file exceeds this size. `0` = never. Suffixes `K`, `M`, `G` |
| `max_backup_files` | `5` | Rotated files kept: `file.1` (newest) ... `file.N` (oldest) |
| `rotate_daily` | `no` | Rotate when the day changes |
| `reload_interval` | `2` | Seconds between automatic checks of the file. `0` = off |
| `reload_on_sighup` | `no` | Reload when the process receives `SIGHUP` (POSIX) |
| `async` | `no` | Write from a background thread |
| `async_queue_size` | `4096` | Messages waiting in async mode; beyond this, messages are dropped and counted |

Invalid lines produce a warning with the file name and line number, and the other settings still apply.

Configuration file location: the path given to `logger_init_from_config()`, else `$LOGGER_CONFIG`, else `logconfig.conf`.

### Launch behaviour

When the logger starts, it creates the directory of the log file (and any missing
parents), then creates the file if it does not exist. If the file exists, new
messages are appended; nothing is truncated or replaced.

## Text and JSON lines

Text (default):
```
[2026-12-02 08:47:03.487502 | info      | P.313   | main.c | 54 | message]
```
JSON (`format = json`):
```
{"time":"2026-12-02 08:47:03.487502","level":"info","pid":313,"file":"main.c","line":54,"msg":"message"}
```

## Example

```c
#include <logger.h>

int main(void)
{
    if (logger_init_from_config(NULL) != 0)   /* $LOGGER_CONFIG or logconfig.conf */
        return 1;

    log_info("application started");
    log_debug("value = %d", 42);
    log_error("something failed: %s", "reason");

    /* In the main loop, handle signals from normal code (not in a handler). */
    /* if (logger_process_pending_signal()) break; */

    logger_close();
    return 0;
}
```

## API

| Function | Purpose |
|---|---|
| `logger_init_from_config(path)` | Start from a configuration file (`NULL` = default search) |
| `logger_init(level, file)` | Start with a fixed level and file, no configuration file |
| `logger_reload()` | Re-read the configuration now |
| `logger_set_level(level)` / `logger_get_level()` | Change or read the global level |
| `logger_process_pending_signal()` | Handle `SIGHUP` (reload) or `SIGINT`/`SIGTERM` (session end); returns 1 on termination |
| `logger_close()` | Flush the async queue, write the session end, `fsync`, close |
| `log_fatal` `log_error` `log_warn` `log_info` `log_debug` `log_trace` | Log at a level, printf-style |

`LOGGER_COMPILE_LEVEL` (for example `-DLOGGER_COMPILE_LEVEL=LOG_INFO`) removes the
calls above that level from the build. `-DLOGGER_LEGACY_LOG_MACRO` enables the old
`log(...)` name; it is off by default because it shadows `math.h`'s `log()`.

## Platform support

- Linux (gcc, clang): full feature set, tested in CI and locally
- macOS (clang): CI stage added (builds and runs the tests); syslog available
- Windows (MSVC, MinGW-w64): CI stage runs the tests; no syslog, no `SIGHUP`

## Tests

- `LoggerSample`, `LoggerSampleShared`: sample program with the static and the shared library (`--once` exits after logging)
- `LoggerReloadTest`: changes the level and rotation settings while the program runs
- `LoggerRuntimeTest`: directory creation and append, module levels, JSON, async, daily rotation, `SIGHUP` reload
