#!/bin/sh
# Host test of the protocol (no board, no Bluetooth needed): ./test/run.sh
set -e
cd "$(dirname "$0")/.."
B=${TMPDIR:-/tmp}/timemore_dot_test
mkdir -p "$B"
g++ -std=c++11 -Wall -Wextra -Ilib/TimemoreDot/src test/test_protocol.cpp lib/TimemoreDot/src/TimemoreDotProtocol.cpp -o "$B/test_protocol"
"$B/test_protocol"
