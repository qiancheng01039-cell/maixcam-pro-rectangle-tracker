# Parallel development workflow

The hardware-tested baseline is commit `65329a2`, tagged
`v1.2.0-hardware-baseline`. Never rewrite or move this tag.

## Work ownership

| Area | Branch | Primary files |
| --- | --- | --- |
| Vision and long-range detection | `vision/long-range-v13` | `main/include/vision_config.hpp`, `main/include/vision.hpp`, `main/src/vision.cpp`, `tests/vision_host_test.cpp` |
| Gimbal tuning and control | `gimbal/tuning-v13` | `main/include/control_config.hpp`, `main/include/control.hpp`, `main/src/control.cpp`, `tests/control_host_test.cpp` |
| Integration and hardware interfaces | `integration/v1.3` | `main/src/main.cpp`, `main/include/runtime.hpp`, `main/src/runtime.cpp`, `main/include/platform_config.hpp`, `main/include/config.hpp`, build/package scripts |

Do not edit another owner's files without agreeing on the change first. Keep
each commit limited to one area. Do not exchange whole source directories;
exchange commit hashes or branches.

If the gimbal work only changes the car controller and consumes the existing
UART protocol, it does not need a branch in this repository. Keep the camera
running the tagged v1.2.0 binary while that work is tested.

## Device deployment

Keep the known-good program at:

```text
/root/rectangle_tracker_cpp_v120_release/rectangle_tracker_cpp
```

Upload development builds under different directories and filenames. Only one
program may own the MaixCAM Pro camera at a time, so hardware tests are
scheduled, not concurrent.

## Integration gate

1. Commit and test work on the owning branch.
2. Merge the vision and gimbal branches into `integration/v1.3`.
3. Run both host regression suites.
4. Build the MaixCAM Pro Release package.
5. Test detection, UART fail-safe behavior, and gimbal movement on hardware.
6. Tag the integrated release only after the hardware test passes.

Never upload a development binary over the v1.2.0 stable directory before the
new integrated version passes the full gate.
