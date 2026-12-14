# PlatformIO post-build step: copy firmware.bin to ota/firmware.bin after each build,
# ready to upload on the ElegantOTA page (http://192.168.42.99/update, mode Firmware).
# Hooked in by extra_scripts in platformio.ini. ota/ is gitignored.
import os
import shutil

Import("env")


def copy_firmware(source, target, env):
    src = target[0].get_abspath()
    ota_dir = os.path.join(env.subst("$PROJECT_DIR"), "ota")
    os.makedirs(ota_dir, exist_ok=True)
    dst = os.path.join(ota_dir, "firmware.bin")
    shutil.copy2(src, dst)
    print("OTA image copied to " + dst)


env.AddPostAction("$BUILD_DIR/${PROGNAME}.bin", copy_firmware)
