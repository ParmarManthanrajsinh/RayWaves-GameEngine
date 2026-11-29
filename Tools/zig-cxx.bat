@echo off
:: zig-cxx.bat
:: Release binaries must run on x86-64-v2 CPUs. Zig defaults to the build host's
:: native CPU (CI runners have AVX-512), so pin the portable baseline here.
:: Callers can still override with a later -mcpu= flag.
if exist "%~dp0zig\zig.exe" (
    "%~dp0zig\zig.exe" c++ -mcpu=x86_64_v2 %*
) else (
    zig c++ -mcpu=x86_64_v2 %*
)
