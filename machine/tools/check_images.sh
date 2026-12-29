#!/bin/sh
# The images of the machine hold nothing of the trial build that crashes on demand (env xiao_s3_crash, src/hw/platform/CrashTrial.h):
#   ./tools/check_images.sh .pio/build/nano_r4/firmware.bin .pio/build/xiao_s3/firmware.bin      (tools/check.sh, after the builds)
#   ./tools/check_images.sh --trial .pio/build/xiao_s3_crash/firmware.bin                        this one must hold it: what is looked for is the right thing (the CI)
# An image that is missing or empty is a failure: nothing was checked.
trial=no
if [ "$1" = --trial ]; then trial=yes; shift; fi
[ $# -gt 0 ] || { echo "FAIL images: none was given"; exit 1; }
status=0
for image in "$@"; do
  if [ ! -s "$image" ]; then
    echo "FAIL $image is missing: it was not checked for the crash test"; status=1
    continue
  fi
  found=no; grep -qa "CRASH-TEST\|x crash" "$image" && found=yes
  if [ $found = yes ] && [ $trial = no ]; then
    echo "FAIL $image holds the crash test (src/hw/platform/CrashTrial.h)"; status=1
  elif [ $found = no ] && [ $trial = yes ]; then
    echo "FAIL $image is the crash test, and nothing in it says so"; status=1
  fi
done
exit $status
