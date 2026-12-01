# C Logger API
Logger project ported to VS Code with CMake, a Makefile and GitHub Actions.

## What is this?
A small logging library for C/C++ with a configuration file that is re-read while
the application runs. Change the level, the output, the file size or the rotation
in the file and the application picks it up on the next message: no rebuild and
no restart.

Features:
- Static (`libLogger.a`) and shared (`libLogger.so` / `Logger.dll`) builds
- Runtime configuration: level, outputs, file, size limit, backups, reload interval
- Automatic reload when the configuration file changes, or on demand
- Console and/or file output, file rotation by size
- Thread-safe (one mutex guards all state)

## Building

Requirements:
- **Linux / WSL (Ubuntu):** `sudo apt install build-essential cmake ninja-build` (gcc, make, cmake)
- **Windows:** Visual Studio 2022 with the "Desktop development with C++" workload (or MinGW-w64), plus CMake

### VS Code
Open the folder in VS Code (on WSL, use *Remote - WSL* so the Linux tasks run inside Ubuntu).
Install the recommended extensions, then use **Terminal > Run Task**:

- `CMake: build Debug` / `CMake: build Release` (default build task)
- `CMake: test Debug` runs the CTest suite
- `Logger - Run Sample Debug` / `Logger - Run Sample Release` start `LoggerSample` from `build/ubuntu/<buildtype>/bin` (Linux) or `build/windows/<buildtype>/bin` (Windows)
- `Logger - Install Release to ./install` installs the libraries and headers for other projects
- `Make: build Debug` / `Make: build Release` use the Makefile (Linux/WSL only)
- `Clean` removes `build/`

### Command line
CMake (Linux, macOS, Windows):
```
cmake -S . -B build/ubuntu/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/ubuntu/debug --config Debug
ctest --test-dir build/ubuntu/debug -C Debug --output-on-failure
```

To build only the static library, add `-DLOGGER_BUILD_SHARED=OFF`.

Makefile (Linux, WSL, macOS):
```
make debug      # or: make release, make test, make clean
```

The programs write `logs/` and read `logconfig.conf` relative to their working directory,
so they are run from their `bin` directory (the build prepares both).

## Using the library in your project

CMake, from an installed copy (`cmake --install build/ubuntu/release --prefix <dir>`):
```cmake
find_package(Logger 1.1 REQUIRED)
target_link_libraries(my_app PRIVATE Logger::Logger)         # static
# or
target_link_libraries(my_app PRIVATE Logger::LoggerShared)   # shared
```

CMake, as a subdirectory or via `FetchContent`:
```cmake
add_subdirectory(path/to/Logger)
target_link_libraries(my_app PRIVATE Logger::LoggerShared)
```

Makefile / plain gcc:
- static: add `-I<Logger>/include` and link `build/make/ubuntu/release/lib/libLogger.a -lpthread`
- shared: add `-I<Logger>/include` and link `-L<...>/lib -lLogger -lpthread`, and make `libLogger.so` findable at run time

On Windows, a program using the shared library is built with `LOGGER_SHARED` defined. CMake does this automatically through `Logger::LoggerShared`.

## Configuration file

The file is `key = value`, one per line. `#` and `;` start comments, keys are case-insensitive.
`configs/logconfig.conf` is a fully commented example.

| Key | Default | Meaning |
|---|---|---|
| `level` | `INFO` | Minimum level printed: `OFF`, `FATAL`, `ERROR`, `WARN`, `INFO`, `DEBUG`, `TRACE` (or `0`..`6`) |
| `output` | `file` | `file`, `console` or `both` |
| `file` | `logs/output_logs.log` | Log file, relative to the working directory |
| `console` | `stderr` | `stdout` or `stderr` |
| `max_file_size` | `0` | Rotate before the file exceeds this size. `0` = never. Accepts `K`, `M`, `G` suffixes (1024 based) |
| `max_backup_files` | `5` | Rotated files kept: `file.1` (newest) ... `file.N` (oldest) |
| `reload_interval` | `2` | Seconds between automatic checks of this file for changes. `0` = disabled |

Invalid lines produce a warning on `stderr` (with file and line number) and are skipped; the other settings still apply.

## Log format
```
[HH:MM:SS] [LEVEL] [file: line]- message
```

## Example

```c
#include <logger.h>

int main(void)
{
    if (logger_init_from_config("logconfig.conf") != 0)
        return 1;

    log_info("application started");
    log_debug("value = %d", 42);
    log_error("something failed: %s", "reason");

    logger_close();
    return 0;
}
```

Level functions (`log_fatal`, `log_error`, `log_warn`, `log_info`, `log_debug`, `log_trace`) print a message only when its level is at or below the configured level. `log(...)` is kept as an alias of `log_debug(...)` for existing code.

### Changing the configuration at runtime
```c
logger_reload();              /* re-read the file now (0 = ok, -1 = error)   */
logger_set_level(LOG_TRACE);  /* override the level in code; the next reload from the file replaces it */
logger_get_level();
```

### Plain setup without a file
```c
logger_init(LOG_DEBUG, "logs/app.log");   /* file output, fixed level, no reload */
log_debug("hello");
logger_close();
```

## Tests
- `LoggerSample` / `LoggerSampleShared`: the sample program with the static and the shared library
- `LoggerReloadTest`: changes the level and the rotation settings while the program runs, and checks the result

## Platform
- Windows (Visual Studio 2015+, MinGW-w64)
- Mac OS X (clang)
- Linux (gcc)

Operations are confirmed on Linux (gcc 13, Makefile and sanitizers). CMake and Windows builds need confirming on those platforms.
