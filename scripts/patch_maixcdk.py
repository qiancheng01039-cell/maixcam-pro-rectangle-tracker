#!/usr/bin/env python3

# 对固定 MaixCDK 提交应用两项经过验证的兼容补丁。
# 补丁修复显示错误码未向上传播、UART 正错误码/字节数混淆。它不是任意修改 SDK：
# 脚本先核对 commit，再要求旧代码片段恰好出现一次；SDK 变化时宁可停止，也不盲目替换。

from pathlib import Path
import subprocess
import sys


EXPECTED_COMMIT = "2a0502ecb20e5695b28580b3689492b7a228f9e4"


def replace_once(path: Path, old: str, new: str, label: str) -> None:
    # 幂等替换一个已知片段；已存在新片段时不重复修改。
    text = path.read_text(encoding="utf-8")
    if new in text:
        print(f"-- MaixCDK patch already present: {label}")
        return
    count = text.count(old)
    if count != 1:
        raise RuntimeError(
            f"MaixCDK source signature mismatch for {label}: {path} "
            f"(expected one match, found {count})"
        )
    path.write_text(text.replace(old, new, 1), encoding="utf-8")
    print(f"-- applied MaixCDK patch: {label}")


def verify_commit(sdk: Path) -> None:
    # 确认 SDK 正好是已测试提交，防止补丁套到不兼容版本。
    try:
        result = subprocess.run(
            ["git", "-C", str(sdk), "rev-parse", "HEAD"],
            check=True,
            capture_output=True,
            text=True,
        )
    except (FileNotFoundError, subprocess.CalledProcessError):
        print("-- warning: MaixCDK git commit could not be verified")
        return
    actual = result.stdout.strip()
    if actual != EXPECTED_COMMIT:
        raise RuntimeError(
            f"unsupported MaixCDK commit {actual}; expected {EXPECTED_COMMIT}"
        )


def main() -> None:
    if len(sys.argv) != 2:
        raise SystemExit(f"usage: {Path(sys.argv[0]).name} <MaixCDK path>")
    sdk = Path(sys.argv[1]).resolve()
    verify_commit(sdk)

    display = sdk / "components" / "vision" / "src" / "maix_display.cpp"
    uart = (
        sdk
        / "components"
        / "peripheral"
        / "port"
        / "linux_common"
        / "maix_uart.cpp"
    )
    replace_once(
        display,
        "            _impl->show(*show_img, fit);",
        "            e = _impl->show(*show_img, fit);",
        "propagate converted-image display errors",
    )
    replace_once(
        display,
        "            _impl->show(img, fit);",
        "            e = _impl->show(img, fit);",
        "propagate native-image display errors",
    )
    replace_once(
        uart,
        "\t\tif (!is_open())\n\t\t\treturn err::ERR_NOT_OPEN;\n\t\tint remain_len = len;",
        "\t\tif (!is_open())\n\t\t\treturn -err::ERR_NOT_OPEN;\n\t\tint remain_len = len;",
        "make UART not-open write errors unambiguous",
    )
    replace_once(
        uart,
        "\t\t\t\tlog::error(\"uart write failed, fd: %d, ret: %d\\r\\n\", _fd, len);\n\t\t\t\treturn err::ERR_IO;",
        "\t\t\t\tlog::error(\"uart write failed, fd: %d, ret: %d\\r\\n\", _fd, len);\n\t\t\t\treturn -err::ERR_IO;",
        "make UART I/O write errors unambiguous",
    )


if __name__ == "__main__":
    main()
