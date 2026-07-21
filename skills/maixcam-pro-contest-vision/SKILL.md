---
name: maixcam-pro-contest-vision
description: Design, port, diagnose, optimize, test, package, and document high-frame-rate contest vision applications for Sipeed MaixCAM or MaixCAM Pro using MaixPy or MaixCDK C++. Use when work involves camera formats/FPS, grayscale or YUV pipelines, OpenCV geometry, moving-target tracking, ROI recovery, latency/FPS profiling, UART gimbal control, Maix application packaging, hardware-safe rollout, or migrating existing vision code without losing features.
---

# MaixCAM Pro Contest Vision

## Purpose

Use this skill to turn a contest requirement or existing vision program into a measurable, hardware-compatible MaixCAM Pro implementation. Optimize the whole sensing-to-control loop, not an isolated FPS number, and never trade away required detection behavior without making that tradeoff explicit.

## Required Workflow

1. Read the task statement, existing source, logs, hardware model, camera sensor, wiring, controller protocol, and prior test results before proposing changes.
2. Build a feature inventory: every detector, filter, tracker, state, overlay, communication frame, timeout, calibration value, failure path, and user workflow must have an owner in the port.
3. Verify discoverable platform facts against Sipeed official documentation. Read [official_platform_facts.md](references/official_platform_facts.md) for the starting points and re-check current APIs when implementation details matter.
4. Define success numerically: capture mode, real vision FPS, end-to-end latency, maximum consecutive misses, acquisition/reacquisition time, false locks, memory use, and safety timeouts.
5. Measure the current loop by stage before editing. Separate `read`, conversion/copy, resize, vision, control, draw, show, and total wall time. Camera FPS readback is not end-to-end FPS.
6. Choose MaixPy for fast feasibility work and MaixCDK C++ when measurements show Python/object/copy overhead or the requested latency requires it. Do not migrate merely because C++ sounds faster.
7. Optimize in this order unless evidence says otherwise: native image format and copies, processing resolution, ROI/multiscale design, candidate count, expensive-path scheduling, display/logging, memory reuse, then language/runtime changes.
8. Preserve moving-target continuity with per-frame cheap work, predicted ROI, association, bounded recovery, explicit measured/predicted/lost states, and a finite hold deadline. Never present an old rectangle as a new measurement.
9. Treat communication and control as safety-critical. Document coordinates, units, signs, voltage, UART pins, frame bytes, refresh rate, source watchdog, motor limits, and shutdown order. Both ends need timeout stopping.
10. Add regression tests before tuning thresholds. Include positive, negative, motion, reversal, occlusion, multiple-candidate, boundary, stale-state, protocol, short-write, and shutdown cases.
11. Build with a pinned SDK revision, package using official application conventions, verify architecture/dependencies/permissions/hashes, and retain a known-good rollback binary until equivalent hardware testing passes.

## Performance Rules

- Keep throughput and latency separate. More camera buffers may improve throughput while increasing age of the frame used for control.
- Prefer `FMT_GRAYSCALE` for geometry that does not use color. Use YUV/RGB only when chroma is part of the algorithm.
- Treat zero-copy as borrowed memory: prove source lifetime, channel order, mutability, and thread ownership before enabling it.
- Use low-resolution global search plus native-resolution ROI when small distant targets disappear after downsampling.
- Restrict weak thresholds or morphology to a predicted ROI and keep strong negative filters; full-frame permissive detection invites false locks.
- Run detection/control every frame when continuity matters. Decimate expensive recovery, drawing, display, and logging independently.
- Disconnect or disable MaixVision preview for formal performance measurements because display can also compress and transmit preview frames.
- Do not apply NPU `dual_buff` performance claims to a pure CPU/OpenCV detector.

## Evidence and Honesty

Label each statement as one of: official platform fact, source-code fact, host-test result, hardware-log observation, calibrated measurement, or engineering hypothesis. Do not infer physical accuracy from synthetic tests. A target being detected at 2 m does not prove laser alignment at 2 m. Do not claim a contest trajectory function exists unless code and tests implement it.

When a requested number is not measured, provide the exact measurement procedure and a blank record table. Never invent D1/D2, acquisition time, loop time, synchronization error, power, laser power, or success rate.

## Output Contract

For an implementation task, deliver:

- compatibility and feature-preservation matrix;
- architecture and frame budget;
- source changes using the existing repository style;
- focused host tests plus hardware test script;
- deployment/install/start instructions;
- performance report with metric definitions;
- known limitations and rollback path.

For prompt patterns and acceptance checklists, read [workflow_and_prompts.md](references/workflow_and_prompts.md). Load only the sections needed for the current task.
