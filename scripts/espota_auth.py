# PlatformIO pre-script: pass ArduinoOTA auth from include/secrets.h.
# Do not print the password.
Import("env")

from pathlib import Path
import re


def unescape_c(s):
    out = []
    i = 0
    while i < len(s):
        if s[i] == "\\" and i + 1 < len(s):
            out.append(s[i + 1])
            i += 2
        else:
            out.append(s[i])
            i += 1
    return "".join(out)


secrets = Path(env["PROJECT_DIR"]) / "include" / "secrets.h"
if not secrets.exists():
    print("espota_auth: include/secrets.h not found; copy it from secrets.example.h")
else:
    text = secrets.read_text()
    match = re.search(r'#define\s+SECRET_OTA_PASSWORD\s+"((?:\\.|[^"\\])*)"', text)
    if not match or not match.group(1):
        print("espota_auth: SECRET_OTA_PASSWORD is empty")
    else:
        env.Append(UPLOAD_FLAGS=["--auth=" + unescape_c(match.group(1))])
        print("espota_auth: using SECRET_OTA_PASSWORD from include/secrets.h")
