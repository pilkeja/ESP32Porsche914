Import("env")

import os
import subprocess


def merge_wokwi_image(source, target, env):
    build_dir = env.subst("$BUILD_DIR")
    board = env.BoardConfig()
    executable = "esptool.exe" if os.name == "nt" else "esptool"
    esptool = os.path.join(
        env.PioPlatform().get_package_dir("tool-esptool"), executable
    )
    merged_image = os.path.join(build_dir, "firmware.merged.bin")
    command = [
        esptool,
        "--chip",
        board.get("build.mcu", "esp32"),
        "merge-bin",
        "--flash-mode",
        board.get("build.flash_mode", "dio"),
        "--flash-size",
        board.get("upload.flash_size", "4MB"),
        "--output",
        merged_image,
        "0x0",
        os.path.join(build_dir, "bootloader.bin"),
        "0x8000",
        os.path.join(build_dir, "partitions.bin"),
        env.subst("$ESP32_APP_OFFSET"),
        str(target[0]),
    ]
    subprocess.check_call(command)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", merge_wokwi_image)
