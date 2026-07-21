# Parallel development workflow

The hardware-tested baseline is commit `65329a2`, tagged
`v1.2.0-hardware-baseline`. Never rewrite or move this tag.
The current rollback candidate is commit `dce2c7b`, tagged `v1.3.0-rc1`.

## Work ownership

| Area | Branch | Primary files |
| --- | --- | --- |
| Vision and long-range detection | `vision/long-range-v13` | `main/include/vision_config.hpp`, `main/include/vision.hpp`, `main/src/vision.cpp`, `tests/vision_host_test.cpp` |
| Gimbal tuning and control | `gimbal/tuning-v13` | `main/include/control_config.hpp`, `main/include/control.hpp`, `main/src/control.cpp`, `tests/control_host_test.cpp` |
| Integration and hardware interfaces | `integration/v1.3` | `main/src/main.cpp`, `main/include/runtime.hpp`, `main/src/runtime.cpp`, `main/include/platform_config.hpp`, `main/include/config.hpp`, build/package scripts |
| Final v1.4 stabilization | `vision/final-stability-v14` | integrated vision, telemetry, and user-approved gimbal tuning |

Do not edit another owner's files without agreeing on the change first. Keep
each commit limited to one area. Do not exchange whole source directories;
exchange commit hashes or branches.

The following contracts cross ownership boundaries and must be agreed on in
`integration/v1.3` before either side changes them:

- capture resolution and the vision/control coordinate system;
- UART frame bytes, addresses, baud rate, pins, and checksum;
- command refresh, source timeout, and fail-safe timing;
- RPM limits, acceleration, and the meaning of STOP/PREDICT/LOST.

If the gimbal work only changes the car controller and consumes the existing
UART protocol, it does not need a branch in this repository. Keep the camera
running the tagged v1.2.0 binary while that work is tested.

## Local worktrees

Use these directories. Before editing, run both checks and confirm the expected
branch is shown and the status is clean.

```powershell
cd C:\Users\Qiancheng\Documents\Codex\2026-07-18\miaxcam-pro\outputs\maixcam_pro_rectangle_cpp_vision
git branch --show-current
git status --short
```

The vision directory must show `vision/long-range-v13`. The gimbal developer
uses the same commands in `maixcam_pro_rectangle_cpp_gimbal`, which must show
`gimbal/tuning-v13`. Do not develop directly in
`maixcam_pro_rectangle_cpp`, because that directory is the integration branch.

The private remote is
`https://github.com/qiancheng01039-cell/maixcam-pro-rectangle-tracker.git`.
Exchange commit hashes or branches; never copy a partially modified worktree
as the handoff.

## Device deployment

Keep the known-good program at:

```text
/root/rectangle_tracker_cpp_v130_rc1/rectangle_tracker_cpp
```

Upload development builds under different directories and filenames. Only one
program may own the MaixCAM Pro camera at a time, so hardware tests are
scheduled, not concurrent.

## Integration gate

1. Commit and test work on the owning branch.
2. Merge reviewed work into the next integration branch.
3. Run both host regression suites.
4. Build the MaixCAM Pro Release package.
5. Test detection, UART fail-safe behavior, and gimbal movement on hardware.
6. Tag the integrated release only after the hardware test passes.

Never upload a development binary over the v1.2.0 stable directory before the
new integrated version passes the full gate.
