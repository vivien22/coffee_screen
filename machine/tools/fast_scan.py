# PlatformIO extra script of all the envs: a build where little changed is faster (xiao_s3: 7 s -> 3 s with nothing changed). Most of that time was not the
# compiler but the search for who includes what, done again from nothing at each build. Three things, none changes what is compiled nor how:
# - SCons keeps the includes it found for each object, and searches again only for an object whose sources, headers or flags changed (its option
#   implicit_cache). What it then misses is a header that APPEARS where another one was found, or none (__has_include). In this folder PlatformIO sees
#   it by itself: a change of the list of headers empties .pio/build. For those of the bridge that the ESP32 uses (wifi_secrets.h is created by hand after
#   the first build), their list goes into a define that nothing reads: another list, other flags, everything is compiled again.
# - On Windows, PlatformIO asks the system tens of thousands of times for the real path of the same few folders: each answer is kept for the build.
# - With ccache on the PATH, a wiped .pio/build takes the objects already compiled from the cache (without ccache, nothing changes). Its direct mode does
#   not see a header that APPEARS either: the list of the headers of machine/src goes into a define too. Not the generated ones, written before the build.
import functools
import glob
import hashlib
import os
import shutil

Import("env")  # noqa: F821  (provided by PlatformIO)

bridge = os.path.join(env.subst("$PROJECT_DIR"), "..", "bridge")  # noqa: F821
headers = sorted(os.path.relpath(path, bridge).replace("\\", "/")
                 for folder in ("src", "lib") for path in glob.glob(os.path.join(glob.escape(bridge), folder, "**", "*.h*"), recursive=True))
sources = os.path.join(env.subst("$PROJECT_DIR"), "src")  # noqa: F821
own_headers = sorted(os.path.relpath(path, sources).replace("\\", "/")
                     for path in glob.glob(os.path.join(glob.escape(sources), "**", "*.h*"), recursive=True)
                     if path.endswith((".h", ".hpp")) and "generated" not in os.path.basename(path))
for name, names in (("BRIDGE_HEADERS", headers), ("MACHINE_HEADERS", own_headers)):
    env.Append(CPPDEFINES=[(name, "0x" + hashlib.sha1("\n".join(names).encode()).hexdigest()[:8])])  # noqa: F821
SetOption("implicit_cache", 1)  # noqa: F821  (provided by SCons)

os.path.realpath = functools.lru_cache(maxsize=None)(os.path.realpath)

if shutil.which("ccache"):
    env["ENV"].update(CCACHE_NOHASHDIR="1")  # noqa: F821
    for name in ("CCCOM", "CXXCOM"):
        env[name] = "$( ccache $) " + env[name]  # noqa: F821
