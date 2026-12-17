#!/usr/bin/env python3
"""Packs the web app into one C file so the ESP32 can serve it straight from flash.

    python3 tools/embed_web.py webapp firmware/main/build/web_assets.c

Text files are gzipped (the browser unpacks them). The browser demo (js/core.wasm.js) is left
out: the board has the real machine, so it never needs the pretend one. CMake runs this by itself.
"""
import gzip
import os
import sys

TYPES = {".html": "text/html; charset=utf-8", ".css": "text/css; charset=utf-8", ".js": "application/javascript; charset=utf-8",
         ".svg": "image/svg+xml", ".woff2": "font/woff2", ".png": "image/png", ".ico": "image/x-icon"}
SKIP = {"js/core.wasm.js"}
ALREADY_SMALL = {".woff2", ".png"}

web, out = sys.argv[1], sys.argv[2]
files = []
for root, _, names in os.walk(web):
    for name in sorted(names):
        full = os.path.join(root, name)
        rel = os.path.relpath(full, web).replace(os.sep, "/")
        ext = os.path.splitext(name)[1]
        if rel in SKIP or ext not in TYPES:
            continue
        files.append((rel, ext, full))
files.sort()

total = 0
with open(out, "w") as f:
    f.write("// Written by tools/embed_web.py. Do not edit: change the files in webapp/ and rebuild.\n")
    f.write('#include "app.h"\n\n')
    for i, (rel, ext, full) in enumerate(files):
        data = open(full, "rb").read()
        if ext not in ALREADY_SMALL:
            data = gzip.compress(data, 9, mtime=0)
        total += len(data)
        f.write("static const unsigned char f%d[] = {" % i)
        for j in range(0, len(data), 24):
            f.write("\n    " + ",".join(str(b) for b in data[j:j + 24]) + ",")
        f.write("\n};\n")
    f.write("\nconst web_asset_t WEB_ASSETS[] = {\n")
    for i, (rel, ext, full) in enumerate(files):
        f.write('    { "/%s", "%s", f%d, sizeof f%d, %d },\n' % (rel, TYPES[ext], i, i, 0 if ext in ALREADY_SMALL else 1))
    f.write("};\nconst int WEB_ASSET_COUNT = %d;\n" % len(files))
print("web app: %d files, %d bytes in flash" % (len(files), total))
