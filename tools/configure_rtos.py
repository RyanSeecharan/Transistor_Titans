"""Configure the installed, pinned FreeRTOS_SAMD21 port without changing its version.
PlatformIO installs lib_deps before this pre-build script. Only config values change.
"""
Import("env")
from pathlib import Path
import re

if env.subst("$PIOENV") != "native":
    config = Path(env.subst("$PROJECT_LIBDEPS_DIR")) / env.subst("$PIOENV") / "FreeRTOS_SAMD21" / "src" / "FreeRTOSConfig.h"
    if not config.is_file():
        raise RuntimeError(f"Missing pinned FreeRTOS config: {config}. Run PlatformIO dependency install first.")
    src = config.read_text()
    # 20 KiB for tasks and queues; actual free memory is reported by DIAG.
    changes = {"configTOTAL_HEAP_SIZE": "( ( size_t ) ( 20 * 1024 ) )",
               "configUSE_TIMERS": "0", "configGENERATE_RUN_TIME_STATS": "0",
               "configUSE_STATS_FORMATTING_FUNCTIONS": "0", "configPRIO_BITS": "2"}
    for name, value in changes.items():
        src, n = re.subn(r"(?m)^#define[ \t]+" + name + r"[ \t]+[^\n]*$", f"#define {name} {value}", src)
        if n != 1:
            raise RuntimeError(f"Expected one {name} in FreeRTOS 2.3.0, got {n}")
    src = re.sub(r"(?m)^#define[ \t]+portCONFIGURE_TIMER_FOR_RUN_TIME_STATS\(\)[^\n]*$", "\x23define portCONFIGURE_TIMER_FOR_RUN_TIME_STATS() ((void)0)", src)
    if src != config.read_text():
        config.write_text(src)
    # Allow the application to own failure hooks (sensor and buzzer off).
    hooks = config.with_name("error_hooks.cpp")
    hook_src = hooks.read_text()
    updated = hook_src
    for name in ("vApplicationMallocFailedHook", "vApplicationStackOverflowHook"):
        updated, n = re.subn(r"(?m)^void(?: __attribute__\(\(weak\)\))? " + name + r"\(", 
                             "void __attribute__((weak)) " + name + "(", updated)
        if n != 1:
            raise RuntimeError(f"Expected one vendor hook {name}, got {n}")
    if updated != hook_src:
        hooks.write_text(updated)
