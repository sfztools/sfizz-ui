#!/usr/bin/env python3
"""Check that this system can load the plugins of a Linux build, and that they have
the functions which the hosts look for.

Usage: check-loading.py <folder of the build>
"""

import ctypes
import os
import sys

PLUGINS = {
    "sfizz.clap": "clap_entry",
    "sfizz.lv2/Contents/Binary/sfizz.so": "lv2_descriptor",
    "sfizz.lv2/Contents/Binary/sfizz_ui.so": "lv2ui_descriptor",
}

if len(sys.argv) != 2:
    sys.exit(__doc__)
for path, symbol in PLUGINS.items():
    # This fails if a library or a symbol is missing
    library = ctypes.CDLL(os.path.abspath(os.path.join(sys.argv[1], path)), mode=os.RTLD_NOW)
    ctypes.c_char.in_dll(library, symbol)
    print(f"{path}: loaded")
