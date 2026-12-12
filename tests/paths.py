# DeskEngine - Copyright (c) 2026 Smaller Hammer. MIT Licence.
# Where the comparison harness finds its inputs. Override the root with DESKENGINE_ROOT.
import os
ROOT = os.environ.get('DESKENGINE_ROOT', '/home/claude')
TESTS = os.path.dirname(os.path.abspath(__file__))
MEMDUMP = os.path.join(ROOT, 'memdump')            # original EXE segments, from tests/ghidra/ExportMem.java
IMPORTS = os.path.join(ROOT, 'imports.txt')        # import offset -> name, from Ghidra
DAW = os.path.join(ROOT, 'indy_x', 'files', 'DESKTOP.DAW')
LIBWG = os.path.join(ROOT, 'libwg.so')             # g++ -shared -fPIC tests/wg_capi.cpp src/worldgen.cpp
LIBWF = os.path.join(ROOT, 'libwf.so')             # g++ -shared -fPIC tests/wf_capi.cpp src/worldfill.cpp src/worldgen.cpp src/daw.cpp
LIBSC = os.path.join(ROOT, 'libsc.so')             # g++ -shared -fPIC tests/sc_capi.cpp src/play*.cpp src/worldfill.cpp src/worldgen.cpp src/daw.cpp
LIBMV = os.path.join(ROOT, 'libmv.so')             # g++ -shared -fPIC tests/mv_capi.cpp src/play*.cpp src/worldfill.cpp src/worldgen.cpp src/daw.cpp
LIBMO = os.path.join(ROOT, 'libmo.so')             # g++ -shared -fPIC tests/mo_capi.cpp src/play*.cpp src/worldfill.cpp src/worldgen.cpp src/daw.cpp
