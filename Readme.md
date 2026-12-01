# C Logger API
Logger project ported to VS Code with CMake, a Makefile and GitHub Actions.

## Using the library in your project

Logger builds as a static library (`Logger`) with its headers in `include/`.

CMake, from an installed copy (`cmake --install build/ubuntu/release --prefix <dir>`):
```cmake
find_package(Logger 1.0 REQUIRED)
target_link_libraries(my_app PRIVATE Logger::Logger)
```

CMake, as a subdirectory or via `FetchContent`:
```cmake
add_subdirectory(path/to/Logger)
target_link_libraries(my_app PRIVATE Logger::Logger)
```

Makefile / plain gcc: add `-I<Logger>/include` and link `build/make/ubuntu/release/lib/libLogger.a`.

The sample program in `test/sample/main.c` shows typical usage.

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
- `Logger - Install Release to ./install` installs the library and headers for other projects
- `Make: build Debug` / `Make: build Release` use the Makefile (Linux/WSL only)
- `Clean` removes `build/`

### Command line
CMake (Linux, macOS, Windows):
```
cmake -S . -B build/ubuntu/debug -DCMAKE_BUILD_TYPE=Debug
cmake --build build/ubuntu/debug --config Debug
ctest --test-dir build/ubuntu/debug -C Debug --output-on-failure
```

Makefile (Linux, WSL, macOS):
```
make debug      # or: make release, make test, make clean
```

The application writes `logs/output_logs.log` relative to its working directory, so it is run from its `bin` directory.

## Table of Contents
- [What is this?](#what-is-this)
- [Installation](#installation)
- [Platform](#platform)
- [Log format](#log-format)
- [Example](#example)


## What is this?
This is a simple logging library for C/C++.

This library's main features:
- Lightweight - only 500-line source code
- C89 support
- Thread-safe
- 2 logging types:
  - Console logging
  - File logging rotated by file size
- Custom with a configuration file


## Installation
```
./build.sh
cd build
make
sudo make install
```
or

```
build.bat
```
or

Copy files in src directory to your project


## Platform
- Windows (Visual Studio 2008+)
- Mac OS X (clang 3.6+)
- Linux (gcc 4.8.4+)

Note: Operations are confirmed on the above platforms


## Log format
```
[yy-MM-dd hh:mm:ss:uuuuuu] [LEVEL] [file: line]- message
```


## Example
#### Console logging
```c
logger_initConsoleLogger(stderr);
logger_setLevel(LogLevel_DEBUG);
LOG_INFO("console logging");
```

#### File logging
```c
logger_init(D_TRACE, "logs/log.txt");
log("%s", "debug message");
logger_initFileLogger("logs/log.txt", 1024 * 1024, 5);
logger_setLevel(LogLevel_DEBUG);
LOG_INFO("file logging");
LOG_DEBUG("format example: %d%c%s", 1, '2', "3");
```

The output of the file logger is the following:

```
I 15-11-10 00:32:43.771455 2854 filelogger.c:6: file logging
D 15-11-10 00:32:43.771564 2854 filelogger.c:7: format example: 123
```

#### Multi logging
```c
logger_initConsoleLogger(NULL);
logger_initFileLogger("logs/log.txt", 0, 0);
LOG_INFO("multi logging");
```
