#!/usr/bin/env python3
"""Wraps the WebAssembly build of the PickMate core in a JavaScript file the web app can load
with a plain <script> tag (so the demo also works from a file:// page or inside the ESP32).

    python3 tools/wasm_to_js.py firmware/sim/pickmate-core.wasm webapp/js/core.wasm.js
"""
import base64
import sys

src, dst = sys.argv[1], sys.argv[2]
data = open(src, "rb").read()
with open(dst, "w") as f:
    f.write("// Built by tools/wasm_to_js.py from firmware/sim (make wasm). Do not edit by hand.\n")
    f.write("// The PickMate firmware core plus a pretend machine, as WebAssembly, for the in-browser demo.\n")
    f.write('window.PICKMATE_CORE_WASM = "%s";\n' % base64.b64encode(data).decode())
print("%s: %d bytes of WebAssembly -> %s" % (src, len(data), dst))
