#!/usr/bin/env python3
"""Privacy-preserving, side-effect-free-by-default MaixPy capability probe."""

from __future__ import annotations

import argparse
import hashlib
import importlib.metadata
import json
import platform
import re
import sys
import time
from pathlib import Path
from typing import Any, Dict, Iterable, List, Optional


MODULE_SYMBOLS = {
    "camera": [
        "list_devices",
        "get_device_name",
        "get_sensor_size",
        "Camera",
        "AeMode",
        "AwbMode",
    ],
    "image": [
        "Format",
        "Image",
        "image2cv",
        "cv2image",
        "QRCodeDetector",
    ],
    "nn": [
        "NN",
        "Classifier",
        "YOLOv5",
        "YOLOv8",
        "YOLO11",
        "YOLO26",
        "NanoTrack",
    ],
    "tracker": ["ByteTracker"],
    "sys": [
        "memory_info",
        "cpu_freq",
        "cpu_temp",
        "cpu_usage",
        "npu_freq",
        "npu_usage",
        "disk_usage",
        "is_support",
    ],
    "uart": ["list_devices", "UART"],
    "pinmap": ["set_pin_function", "get_pin_functions", "get_pin_function"],
    "gpio": ["GPIO"],
    "pwm": ["PWM"],
    "wdt": ["WDT"],
    "app": [
        "get_app_path",
        "get_apps_info",
        "get_start_param",
        "get_sys_config_kv",
    ],
    "time": ["ticks_ms", "ticks_us", "sleep_ms"],
}

IMAGE_METHODS = [
    "binary",
    "erode",
    "dilate",
    "open",
    "close",
    "histeq",
    "resize",
    "crop",
    "to_format",
    "find_blobs",
    "get_regression",
    "find_lines",
    "find_line_segments",
    "find_circles",
    "find_rects",
    "find_template",
    "find_keypoints",
    "find_displacement",
    "find_apriltags",
    "find_qrcodes",
    "find_barcodes",
    "find_datamatrices",
    "search_line_path",
]

CAMERA_METHODS = [
    "read",
    "read_raw",
    "close",
    "is_opened",
    "width",
    "height",
    "fps",
    "format",
    "buff_num",
    "set_fps",
    "set_resolution",
    "skip_frames",
    "exposure",
    "gain",
    "exp_mode",
    "awb_mode",
    "set_wb_gain",
    "hmirror",
    "vflip",
    "add_channel",
]


def _redact(value: Any) -> Any:
    if not isinstance(value, str):
        return value
    value = re.sub(r"(?i)[A-Z]:\\Users\\[^\\\s<>]+", "<USER_HOME>", value)
    value = re.sub(r"/(?:home|Users)/[^/\s<>]+", "/<USER_HOME>", value)
    value = re.sub(r"\b(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}\b", "<MAC>", value)
    value = re.sub(r"\b(?:\d{1,3}\.){3}\d{1,3}\b", "<IP>", value)
    value = re.sub(r"(?i)\b(?:sk|ghp|github_pat)-?[A-Za-z0-9_\-]{16,}\b", "<TOKEN>", value)
    return value


def _error_text(exc: BaseException) -> str:
    return _redact(f"{type(exc).__name__}: {exc}")


def _package_version(names: Iterable[str]) -> Optional[str]:
    for name in names:
        try:
            return importlib.metadata.version(name)
        except importlib.metadata.PackageNotFoundError:
            continue
    return None


def _symbol_inventory(module: Any, names: Iterable[str]) -> Dict[str, bool]:
    return {name: hasattr(module, name) for name in names}


def _safe_call(obj: Any, name: str) -> Any:
    member = getattr(obj, name, None)
    if member is None:
        return None
    try:
        value = member() if callable(member) else member
        if isinstance(value, (str, int, float, bool)) or value is None:
            return _redact(value)
        return _redact(str(value))
    except Exception as exc:  # A probe must report API variance, not crash.
        return {"error": _error_text(exc)}


def _sha256(path: Path) -> str:
    digest = hashlib.sha256()
    with path.open("rb") as handle:
        for chunk in iter(lambda: handle.read(1024 * 1024), b""):
            digest.update(chunk)
    return digest.hexdigest()


def _load_maix() -> tuple[Optional[Any], Dict[str, Any]]:
    result: Dict[str, Any] = {"status": "unavailable", "modules": {}}
    try:
        import maix  # type: ignore
    except Exception as exc:
        result["error"] = _error_text(exc)
        return None, result

    result["status"] = "present"
    result["package_version"] = _package_version(("MaixPy", "maixpy", "maix"))
    for version_attr in ("__version__", "version", "VERSION"):
        value = getattr(maix, version_attr, None)
        if isinstance(value, (str, int, float)):
            result["reported_version"] = str(value)
            break

    for module_name, symbols in MODULE_SYMBOLS.items():
        module = getattr(maix, module_name, None)
        if module is None and module_name in ("uart", "pinmap", "gpio", "pwm", "wdt"):
            peripheral = getattr(maix, "peripheral", None)
            module = getattr(peripheral, module_name, None) if peripheral else None
        entry: Dict[str, Any] = {"present": module is not None, "symbols": {}}
        if module is not None:
            entry["symbols"] = _symbol_inventory(module, symbols)
            if module_name == "image" and hasattr(module, "Image"):
                entry["image_methods"] = _symbol_inventory(module.Image, IMAGE_METHODS)
            if module_name == "camera" and hasattr(module, "Camera"):
                entry["camera_methods"] = _symbol_inventory(module.Camera, CAMERA_METHODS)
        result["modules"][module_name] = entry
    return maix, result


def _camera_smoke(maix: Any, width: int, height: int, frames: int) -> Dict[str, Any]:
    result: Dict[str, Any] = {
        "requested": {"width": width, "height": height, "frames": frames},
        "status": "failed",
    }
    camera = getattr(maix, "camera", None)
    if camera is None or not hasattr(camera, "Camera"):
        result["error"] = "camera.Camera is unavailable"
        return result

    cam = None
    samples: List[Dict[str, Any]] = []
    try:
        cam = camera.Camera(width, height)
        result["status"] = "constructible"
        result["camera"] = {
            name: _safe_call(cam, name)
            for name in ("width", "height", "fps", "format", "buff_num", "device")
        }
        for index in range(frames):
            start_ns = time.monotonic_ns()
            image = cam.read()
            elapsed_ms = (time.monotonic_ns() - start_ns) / 1_000_000.0
            if image is None:
                raise RuntimeError(f"camera returned no image at sample {index}")
            samples.append(
                {
                    "index": index,
                    "read_ms": round(elapsed_ms, 3),
                    "width": _safe_call(image, "width"),
                    "height": _safe_call(image, "height"),
                    "format": _safe_call(image, "format"),
                }
            )
        result["status"] = "functional"
        result["samples"] = samples
    except Exception as exc:
        result["error"] = _error_text(exc)
        result["samples"] = samples
    finally:
        if cam is not None:
            try:
                cam.close()
            except Exception as exc:
                result["close_error"] = _error_text(exc)
    return result


def _npu_load_smoke(maix: Any, model_path: Path) -> Dict[str, Any]:
    result: Dict[str, Any] = {"status": "failed", "model_name": model_path.name}
    if not model_path.is_file():
        result["error"] = "model path is not a file"
        return result
    result["sha256"] = _sha256(model_path)
    nn = getattr(maix, "nn", None)
    if nn is None or not hasattr(nn, "NN"):
        result["error"] = "nn.NN is unavailable"
        return result

    model = None
    try:
        model = nn.NN(str(model_path))
        result["status"] = "constructible"
        for name in ("input_width", "input_height", "input_format", "inputs_info", "outputs_info"):
            if hasattr(model, name):
                result[name] = _safe_call(model, name)
        result["note"] = "Model load passed; inference output was not tested."
    except Exception as exc:
        result["error"] = _error_text(exc)
    finally:
        if model is not None and hasattr(model, "close"):
            try:
                model.close()
            except Exception as exc:
                result["close_error"] = _error_text(exc)
    return result


def _uart_inventory(maix: Any) -> Dict[str, Any]:
    uart = getattr(maix, "uart", None)
    if uart is None:
        peripheral = getattr(maix, "peripheral", None)
        uart = getattr(peripheral, "uart", None) if peripheral else None
    if uart is None or not hasattr(uart, "list_devices"):
        return {"status": "unavailable", "devices": []}
    try:
        devices = uart.list_devices()
        return {
            "status": "present",
            "devices": [Path(str(device)).name for device in devices],
            "note": "Only basenames are reported; no port was opened or written.",
        }
    except Exception as exc:
        return {"status": "failed", "devices": [], "error": _error_text(exc)}


def _parse_args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(
        description=(
            "Inspect MaixPy modules without opening hardware by default. "
            "Hardware probes require explicit flags."
        )
    )
    parser.add_argument("--output", type=Path, help="Write JSON to this explicit path instead of stdout.")
    parser.add_argument("--camera-smoke", action="store_true", help="Open the camera, read finite frames, then close it.")
    parser.add_argument("--camera-width", type=int, default=320)
    parser.add_argument("--camera-height", type=int, default=240)
    parser.add_argument("--camera-frames", type=int, default=3)
    parser.add_argument("--npu-model", type=Path, help="Explicitly load this .mud model; no inference is run.")
    parser.add_argument("--list-uart", action="store_true", help="List UART basenames; never open or write a port.")
    return parser.parse_args()


def main() -> int:
    args = _parse_args()
    if args.camera_width <= 0 or args.camera_height <= 0:
        raise SystemExit("camera dimensions must be positive")
    if not 1 <= args.camera_frames <= 100:
        raise SystemExit("camera frames must be between 1 and 100")

    maix, maix_result = _load_maix()
    report: Dict[str, Any] = {
        "schema_version": 1,
        "target_board": "MaixCAM Pro",
        "generated_at_utc": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "privacy": "No hostname, user, IP, MAC, SSID, serial number, or unique device ID collected.",
        "host": {
            "python": platform.python_version(),
            "implementation": platform.python_implementation(),
            "system": platform.system(),
            "machine": platform.machine(),
        },
        "dependencies": {
            "numpy": _package_version(("numpy",)),
            "opencv": _package_version(("opencv-python", "opencv-python-headless")),
        },
        "maix": maix_result,
    }

    requested_hardware = args.camera_smoke or args.npu_model is not None or args.list_uart
    if maix is None:
        if requested_hardware:
            report["hardware_probe_error"] = "MaixPy is unavailable; explicit hardware probes were not run."
    else:
        if args.camera_smoke:
            report["camera_smoke"] = _camera_smoke(
                maix, args.camera_width, args.camera_height, args.camera_frames
            )
        if args.npu_model is not None:
            report["npu_load_smoke"] = _npu_load_smoke(maix, args.npu_model)
        if args.list_uart:
            report["uart_inventory"] = _uart_inventory(maix)

    text = json.dumps(report, ensure_ascii=False, indent=2, sort_keys=True) + "\n"
    if args.output:
        args.output.write_text(text, encoding="utf-8")
        print(f"Wrote capability report: {args.output.name}")
    else:
        sys.stdout.write(text)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
