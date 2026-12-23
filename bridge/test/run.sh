#!/bin/sh
# Host tests (no board, no Bluetooth needed): ./test/run.sh
set -e
cd "$(dirname "$0")/.."
B=${TMPDIR:-/tmp}/timemore_dot_test
mkdir -p "$B"
g++ -std=c++11 -Wall -Wextra -Ilib/TimemoreDot/src test/test_protocol.cpp lib/TimemoreDot/src/TimemoreDotProtocol.cpp -o "$B/test_protocol"
"$B/test_protocol"
g++ -std=c++11 -Wall -Wextra -Ilib/MirrorDisplay/src test/test_mirror.cpp lib/MirrorDisplay/src/MirrorProtocol.cpp -o "$B/test_mirror"
"$B/test_mirror"
g++ -std=c++11 -Wall -Wextra -Ilib/UsbCdcHost/src test/test_cdc.cpp lib/UsbCdcHost/src/CdcDescriptor.cpp -o "$B/test_cdc"
"$B/test_cdc"
g++ -std=c++11 -Wall -Wextra -Ilib/UsbCdcHost/src test/test_dfu.cpp lib/UsbCdcHost/src/DfuProtocol.cpp -o "$B/test_dfu"
"$B/test_dfu"
g++ -std=c++11 -Wall -Wextra -Ilib/EventLog/src test/test_eventlog.cpp lib/EventLog/src/EventLog.cpp -o "$B/test_eventlog"
"$B/test_eventlog"
g++ -std=c++11 -Wall -Wextra -Isrc/bridge test/test_command_kind.cpp -o "$B/test_command_kind"
"$B/test_command_kind"
g++ -std=c++11 -Wall -Wextra -Isrc/bridge test/test_journal_reads.cpp -o "$B/test_journal_reads"
"$B/test_journal_reads"
g++ -std=c++11 -Wall -Wextra -Isrc/bridge test/test_loop_watch.cpp -o "$B/test_loop_watch"
"$B/test_loop_watch"
g++ -std=c++11 -Wall -Wextra -Isrc/bridge test/test_list_answer.cpp -o "$B/test_list_answer"
"$B/test_list_answer"
