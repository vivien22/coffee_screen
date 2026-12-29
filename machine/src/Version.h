// The version of the firmware: "<short git hash>[+dirty] <date and time of that commit>", written by tools/version.py at the build of the env
// nano_r4 into src/version_generated.h (not committed; src/version_xiao_generated.h for the env xiao_s3). "unknown" without it (the host tests, the other envs).
// The console answers v with "VERSION <version>", and the image holds "COFFEE_VERSION=<version>" ended by a zero (FIRMWARE_VERSION_TAG
// in SerialConsole.cpp): the ESP32 bridge (bridge/) reads both. Letters, digits and " .:+_-" only, 47 characters at most.
#pragma once

#ifdef CRASH_TRIAL
// the trial build that can crash on purpose (hw/platform/CrashTrial.h): its version says it, wherever it is shown, and is never the one of xiao_s3
#include "version_crash_generated.h"
#define FIRMWARE_VERSION FIRMWARE_VERSION_PLAIN " CRASH-TEST"
#elif defined(BOARD_XIAO_S3)
#if __has_include("version_xiao_generated.h")
#include "version_xiao_generated.h"
#endif
#elif __has_include("version_generated.h")
#include "version_generated.h"
#endif
#ifndef FIRMWARE_VERSION
#define FIRMWARE_VERSION "unknown"
#endif
