# Debuggerd: Android Native Crash Handling and Diagnostic Tools

## Overview

`debuggerd` is the set of tools and daemons responsible for handling native
process crashes in Android. It provides diagnostic information (tombstones and
backtraces) to assist in debugging.

It consists of:

-   **`tombstoned`**: Daemon managing tombstone file lifecycle and output FDs.
-   **`crash_dump`**: Architecture-specific helper binary spawned during a
    crash.
-   **`debuggerd`**: CLI tool to manually trigger process dumps.
-   **`pbtombstone`**: CLI tool to parse protobuf-formatted tombstones.
-   **`crasher`**: Testing tool to trigger deliberate crashes.

## Key Directories

-   [`client/`](client/): Implementation of debuggerd clients.
-   [`common/`](common/): Shared utilities and headers.
-   [`crasher/`](crasher/): Source for the `crasher` testing tool.
-   [`handler/`](handler/): Signal handlers for Bionic integration.
-   [`include/`](include/): Public and internal headers.
-   [`libdebuggerd/`](libdebuggerd/): Core crash dumping logic and tombstone
    generation.
-   [`proto/`](proto/): Protobuf definitions for tombstones.
-   [`seccomp_policy/`](seccomp_policy/): Security policies for `crash_dump` and
    `tombstoned`.
-   [`tombstoned/`](tombstoned/): Implementation of the `tombstoned` daemon.

## Core Components

-   **Signal Handling:** Integrates with Bionic via `debuggerd_signal_handler`
    and `debuggerd_fallback_handler`.
-   **Crash Dump Generation:** `crash_dump` attaches via `ptrace` and reads
    process state.
-   **Tombstone Management:** `tombstoned` rotates and manages files in
    `/data/tombstones/`.
-   **Protobuf Support:** Modern tombstones use the protobuf format defined in
    [`proto/`](proto/).

## Guidance for Agents

### Code Style

-   **C++:** Adheres to standard Android C++ conventions. Uses smart pointers,
    RAII, and `absl`/`android-base` libraries.

### Common Tasks

-   **Modifying Tombstone Output:** Focus on
    [`libdebuggerd/tombstone.cpp`](libdebuggerd/tombstone.cpp) and related files
    in `libdebuggerd/`.
-   **Updating Signal Handling:** Focus on
    [`handler/debuggerd_handler.cpp`](handler/debuggerd_handler.cpp).
-   **Adding Crash Types:** Add to [`crasher/crasher.cpp`](crasher/crasher.cpp).

### Build & Test

-   **MANDATORY Build Rule:** All builds MUST be executed strictly using the
    `build_sdk` tool (e.g., `build_sdk build '{"targets": ["debuggerd",
    "crash_dump", "tombstoned"]}'`).
-   **Persistent Environment:** If `$TARGET_PRODUCT` is not set, source
    `build/envsetup.sh` and run `lunch <target>` in a persistent terminal.
-   **C++ Tests:** Run tests via `atest debuggerd_test` (or with `--host` for
    host-supported tests).

### Documentation Mandates

-   **Documentation Synchronization (MANDATORY):** Anytime functional code
    modifications (new features, bug fixes, or API changes) are made in this
    repository, you **MUST** review and update both `README.md` and `AGENTS.md`.
-   You **MUST** invoke the **`agent-doc-sync-gate`** skill to verify parity
    between code and documentation before submitting a diff or committing
    changes.

### Code Coverage Mandates

-   **100% Coverage:** All CLs must have 100% code coverage.

## Custom Skills

-   **`agent-doc-sync-gate`**: Validates synchronization between functional code
    changes and documentation (`README.md`, `AGENTS.md`, or `GEMINI.md`).

## Key Symbols

-   `debuggerd_signal_handler`
    ([`handler/debuggerd_handler.cpp`](handler/debuggerd_handler.cpp)): Primary
    signal handler in Bionic.
-   `tombstoned_crash`
    ([`tombstoned/tombstoned.cpp`](tombstoned/tombstoned.cpp)): Socket for crash
    connections.
-   `libdebuggerd` ([`libdebuggerd/`](libdebuggerd/)): Core library for
    tombstone generation.
