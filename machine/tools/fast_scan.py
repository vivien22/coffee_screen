# PlatformIO extra script of all the envs: a build where little changed is faster (xiao_s3: 7 s -> 3 s with nothing changed). Most of that time was not the
# compiler but the search for who includes what, done again from nothing at each build. Two things, neither changes what is compiled nor how:
# - SCons keeps the includes it found for each object, and searches again only for an object whose sources, headers or flags changed (its option
#   implicit_cache). What it then misses is a header that APPEARS where another one was found, or none (__has_include). In this folder PlatformIO sees
#   it by itself: a change of the list of headers empties .pio/build. For those of the bridge that the ESP32 uses (wifi_secrets.h is created by hand after
#   the first build), their list goes into a define that nothing reads: another list, other flags, everything is compiled again.
# - On Windows, PlatformIO asks the system tens of thousands of times for the real path of the same few folders: each answer is kept for the build.
import functools
import glob
import hashlib
import os

Import("env")  # noqa: F821  (provided by PlatformIO)

bridge = os.path.join(env.subst("$PROJECT_DIR"), "..", "bridge")  # noqa: F821
headers = sorted(os.path.relpath(path, bridge).replace("\\", "/")
                 for folder in ("src", "lib") for path in glob.glob(os.path.join(glob.escape(bridge), folder, "**", "*.h*"), recursive=True))
env.Append(CPPDEFINES=[("BRIDGE_HEADERS", "0x" + hashlib.sha1("\n".join(headers).encode()).hexdigest()[:8])])  # noqa: F821
SetOption("implicit_cache", 1)  # noqa: F821  (provided by SCons)

os.path.realpath = functools.lru_cache(maxsize=None)(os.path.realpath)
