---
name: maixcam-pro-contest-vision
description: Design, select algorithms for, port, diagnose, optimize, test, package, and teach reproducible MaixCAM Pro vision systems with MaixPy or MaixCDK C++. Use for MaixCAM Pro camera and image-format decisions, classical or NPU vision, model deployment, moving-target tracking and reacquisition, frame-age and FPS analysis, OpenCV integration, board GPIO/UART/PWM and power safety, calibration, contest delivery, application packaging, public release, or feature-preserving migration of existing vision code.
---

# MaixCAM Pro Contest Vision

## Operating Principle

Turn MaixCAM Pro requirements and existing code into a measurable, version-aware, hardware-safe implementation. Optimize the complete sensing-to-control loop. Preserve required behavior, distinguish evidence from assumptions, and never claim unmeasured hardware performance.

## Required Workflow

1. Read the task statement, source, logs, MaixCAM Pro hardware revision, camera sensor, lens, board pin assignments, power path, application package, and prior tests before proposing changes.
2. Define the publication boundary. Exclude secrets, personal paths, device identifiers, private conversations, private datasets, and unlicensed assets from public output.
3. Build a feature-preservation matrix. Give every detector, threshold, filter, tracker, state, overlay, coordinate transform, board-output record, timeout, calibration value, failure path, and user workflow an owner in the new design.
4. Pin the target environment: board, sensor, OS image, MaixPy version, MaixCDK commit or tag, toolchain, model format, and model hash. Read [Official Source Map](references/official_source_map.md) and re-check current official material.
5. Probe capabilities before assuming an API exists. Read [API Capability Detection](references/api_capability_detection.md) and use `scripts/probe_maixpy_capabilities.py`. Separate symbol presence, successful construction, and hardware-functional verification.
6. Create an evidence matrix using [Evidence And Versioning](references/evidence_and_versioning.md). Label each claim as official fact, source fact, host result, board observation, calibrated measurement, or engineering hypothesis.
7. Define success numerically: configured camera mode, read throughput, vision throughput, display rate, result or board-output rate, frame age, P50/P95/P99 latency, maximum consecutive misses, reacquisition time, false locks, memory use, and output-quiesce deadlines.
8. Measure the baseline by stage before editing. Time `read`, conversion or copy, resize, vision, association, result computation, optional UART/GPIO/PWM update, drawing, display, and total wall time. Use `scripts/summarize_timing_csv.py` for structured logs.
9. Select the least fragile algorithm that uses the strongest available scene structure. Read [Algorithm Selection](references/algorithm_selection.md). Compare classical, fiducial, template or feature, tracker, NPU, and hybrid options; do not default to YOLO.
10. Choose MaixPy for fast feasibility and maintainability. Choose MaixCDK C++ only when measurements show Python, object, allocation, or copy overhead is material, or when a required API exists only in C++.
11. Design the capture and memory path using [Platform, Camera And Memory](references/platform_camera_memory.md). Specify format, resolution, FPS mode, buffers, exposure, gain, white balance, ROI, copies, ownership, channel order, and allocation lifetime.
12. Attach a monotonic timestamp and local frame ID to every consumed frame. Attach the source frame ID and result mode to every detector, tracker, or MaixCAM Pro board-output record. Read [Tracking, Frame Age And Recovery](references/tracking_frame_age_recovery.md).
13. Use explicit `SEARCH`, `TENTATIVE`, `MEASURED`, `PREDICTED`, `HOLD`, `RECOVERY`, `LOST`, and `FAULT` states as the task requires. Bound every prediction and hold by time and uncertainty. Never present an old rectangle as a new measurement.
14. Keep queues bounded and prefer current frames for control. Drop stale work explicitly. Associate NPU dual-buffer output with its source frame or disable dual buffering when same-frame semantics are required.
15. Treat MaixCAM Pro GPIO, UART, PWM, pin mapping, 3.3 V logic, power rails, and output ownership as board-safety boundaries. Read [MaixCAM Pro Board I/O, UART And Power](references/maixcam_pro_io_uart_power.md). Begin with read-only discovery, audit resource conflicts and backfeed paths, then verify explicit acquire, active, quiesce, close, and error-release behavior.
16. Add regression tests before tuning thresholds. Include positive, negative, motion, reversal, occlusion, multiple-candidate, boundary, stale-state, UART short-write or partial-read, pin conflict, timeout, thread-failure, and idempotent shutdown cases.
17. Optimize in this order unless measurements prove otherwise: native format and copies, processing resolution, ROI and multiscale design, candidate count, expensive-path scheduling, display and logging, memory reuse, then runtime or language changes.
18. Verify on equivalent hardware using [Benchmark And Acceptance](references/benchmark_and_acceptance.md). Keep host, replay, board, calibrated, and closed-loop evidence separate.
19. Package using official application conventions. Read [Packaging And Public Release](references/packaging_and_public_release.md), inspect the archive with `scripts/inspect_maix_app_package.py`, then scan public material with `scripts/scan_public_release.py`.
20. Deliver code, tests, raw measurement records, metric definitions, MaixCAM Pro pin and resource assignments, board-output lifecycle, installation steps, hashes, limitations, and a known-good rollback. Use [Teaching Workflows And Prompts](references/teaching_workflows_and_prompts.md) for public lessons and reusable prompts.

## Non-Negotiable Rules

- Keep throughput, latency, and frame age separate. More buffers may raise throughput while making control data older.
- Treat configured camera FPS and `camera.fps()` as configuration facts, not proof of end-to-end processing rate.
- Prefer grayscale for geometry that does not need color. Use YUV or RGB only when chroma is part of the decision.
- Treat zero-copy images as borrowed memory. Prove lifetime, channel order, mutability, stride, and thread ownership.
- Use low-resolution global search plus higher-resolution ROI verification when small targets disappear after downsampling.
- Restrict permissive thresholds and weak morphology to a predicted ROI. Retain strong negative filters.
- Run cheap detection, association, and control every frame when continuity matters. Decimate recovery, drawing, display, and logging independently.
- Disable MaixVision preview for formal benchmarks unless preview cost is part of the tested product.
- Do not transfer NPU `dual_buff` performance claims to pure CPU or OpenCV code.
- Treat every exposed MaixCAM Pro I/O as 3.3 V logic unless the current official hardware file explicitly says otherwise. Never use a GPIO pin or 3.3 V logic rail as a general-purpose power source.
- Establish one owner for every UART, GPIO, PWM channel, and pinmap assignment. Refuse startup on unresolved resource conflicts.
- Stop producing new board output on stale vision, output API failure, worker failure, or camera failure. Drive configured inactive values where the API remains usable, then close and release resources through one idempotent error path.
- Do not infer physical distance accuracy, board-output timing, or success rate from synthetic images or host tests.

## Evidence Rules

Use these labels in reports and code-review notes:

- `O`: official platform documentation, official API, official source, or hardware file;
- `S`: inspected project source or pinned dependency source;
- `H`: host or replay test result;
- `B`: target-board runtime observation;
- `C`: calibrated physical measurement;
- `E`: engineering hypothesis awaiting verification.

Record source, retrieval date, upstream revision, target environment, procedure, and raw artifact. If a value is not measured, provide the procedure and an empty record row. Never invent distance, acquisition time, latency, synchronization error, power, accuracy, or success rate.

## Implementation Output Contract

For implementation or migration work, deliver:

- requirements and feature-preservation matrix;
- environment and API-capability matrix;
- evidence and version matrix;
- algorithm decision record and alternatives;
- architecture, state machine, data ownership, and frame budget;
- focused source changes in repository style;
- host or replay regression tests and target-board test procedure;
- timing CSV plus summarized metrics;
- MaixCAM Pro pin/resource map, GPIO/UART/PWM configuration, output lifetime, timeout, quiesce, close, and error-release behavior;
- package, install, startup, hash, rollback, and public-scan results;
- known limitations and unverified hypotheses.

For a narrow diagnostic or design question, deliver only the relevant subset, but do not omit a capability, evidence, frame-age, or safety gate that can change the answer.

## Bundled Helpers

- Run `scripts/probe_maixpy_capabilities.py` for a privacy-preserving environment and API inventory. Hardware smoke tests require explicit flags.
- Run `scripts/summarize_timing_csv.py INPUT.csv` to validate timing records and calculate percentiles, throughput, frame age, source-frame lag, and miss runs.
- Run `scripts/validate_evidence_matrix.py MATRIX.csv` before publishing a performance or compatibility claim.
- Run `scripts/inspect_maix_app_package.py APP.zip` to inspect application metadata, entry points, archive safety, hashes, and obvious dependency mistakes.
- Run `scripts/scan_public_release.py PATH` before distribution. Review every finding manually; the script never deletes or rewrites files.

Keep all measurements, acceptance thresholds, project records, and project-specific values outside the Skill itself.
