#!/bin/sh

set -eu

root=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
. "$root/files/rtl_fm_streamer.init"

config_load() { :; }
config_get_bool() { enabled=1; }
config_get() {
	case "$1" in
		sample_rate) sample_rate=$4 ;;
		port) port=$4 ;;
		deemphasis) deemphasis=${test_deemphasis-$4} ;;
		volume) volume=${test_volume-$4} ;;
	esac
}
procd_open_instance() { :; }
procd_close_instance() { :; }
procd_set_param() {
	if [ "$1" = command ]; then
		shift
		command_args=$*
	fi
}

fail() {
	echo "FAIL: $*" >&2
	exit 1
}

start_service || fail "default configuration rejected"
[ "$command_args" = "/usr/bin/rtl_fm_streamer -s 192000 -P 2346 -E deemp50 -u 40" ] ||
	fail "incorrect default arguments: $command_args"

test_deemphasis=75
for test_volume in 1 50 30.5 1e1; do
	start_service || fail "valid volume $test_volume rejected"
	[ "$command_args" = "/usr/bin/rtl_fm_streamer -s 192000 -P 2346 -E deemp75 -u $test_volume" ] ||
		fail "incorrect configured arguments: $command_args"
done

for test_volume in '' 0 .5 50.1 1e309 invalid 1e; do
	if start_service 2>/dev/null; then
		fail "invalid volume '$test_volume' accepted"
	fi
done

test_volume=40
for test_deemphasis in '' 0 50us deemp75; do
	if start_service 2>/dev/null; then
		fail "invalid deemphasis '$test_deemphasis' accepted"
	fi
done

echo "service configuration tests passed"
