# PlatformIO extra script of env esp32s3_bridge_ota: gives espota the update password written in src/bridge/wifi_secrets.h,
# so that it is not in platformio.ini (which is committed).
import os
import re

Import("env")  # noqa: F821  (provided by PlatformIO)

secrets = os.path.join(env.subst("$PROJECT_DIR"), "src", "bridge", "wifi_secrets.h")
try:
    with open(secrets, encoding="utf-8") as file:
        found = re.search(r'#define\s+OTA_PASSWORD\s+"([^"]*)"', file.read())
except OSError:
    found = None
if found:
    env.Append(UPLOAD_FLAGS=["--auth=" + found.group(1)])  # noqa: F821
else:
    print("ota_auth: no OTA_PASSWORD in src/bridge/wifi_secrets.h, the update will be refused")
