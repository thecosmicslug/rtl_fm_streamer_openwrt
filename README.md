## rtl_fm_streamer_openwrt


This is my attempt at porting rtl_fm_streamer to the OpenWRT platform.

I had plans to use an old OpenWRT router to stream FM radio via wireless, to kodi devices in my home.

- Streaming uses fixed-point demodulators to reduce CPU usage on routers without a hardware floating-point unit.

- WAV samples are encoded in little-endian format, and processing uses smaller batches to reduce buffering delay. 

- Some advanced sampling options still use the original floating-point demodulator.
   
<br>  <br>  
This code was taken from https://github.com/AlbrechtL/rtl_fm_streamer and adapted for OpenWRT.
<br>  <br>  
[Original README from rtl_fm_streamer](/README_ORIGINAL.md)
<br>  <br>  
For example, to listen in mono on 96.2 MHz, connect a player to
`http://ROUTER_IP:2346/96200000/0`. Use `/1` for stereo.
The `-f` option sets one initial frequency (100 MHz by default); if repeated,
the last value wins. Frequency ranges and scanning are not supported. An HTTP
request or JSON-RPC frequency change selects the frequency to stream.
Only one client can stream at a time; a new connection replaces the previous
one.
The stereo decoder falls back to mono when no stereo pilot is detected.
On slower routers, running `rtl_fm_streamer -s 192k` may improve stereo
throughput while retaining 48 kHz audio; stereo may still stutter if the
router cannot keep up.

The default de-emphasis is 50 microseconds (Europe). Use `-E deemp75` for
75 microseconds (North America), or `-E deemp50` to explicitly select 50.
The older `-E deemp` option remains an alias for 50. Use `-u` to adjust the
audio volume from 1 to 50 (default 40), for example:

```sh
rtl_fm_streamer -E deemp75 -u 30
```

WAV headers reflect the selected output sample rate (`-r`) and mono/stereo
mode. As this is a live stream, the header uses a placeholder data length.
Audio is served over HTTP; positional output filenames are not supported.

The streamer uses the system `librtlsdr` and retains the OpenWrt-specific
decoder changes.

For native builds, install CMake, pkg-config, and the RTL-SDR, libusb and
libev development packages (on Ubuntu: `librtlsdr-dev`,
`libusb-1.0-0-dev` and `libev-dev`). Then run:

```sh
cmake -S src -B build
cmake --build build
```

## Building for OpenWrt

The following example builds a package for a BT Home Hub 5A running OpenWrt
25.12.6 (`lantiq/xrx200`, `mips_24kc`). For a different device or release,
choose the SDK matching its installed OpenWrt version and target from the
[OpenWrt downloads](https://downloads.openwrt.org/releases/). Run
`ubus call system board` on the router to check its release and target.

These commands are for an Ubuntu 24.04 x86-64 build machine. Install the
prerequisites and build as a regular user, not root:

```sh
sudo apt update
sudo apt install build-essential clang flex bison g++ gawk \
    gcc-multilib g++-multilib gettext git libncurses-dev libssl-dev \
    python3 python3-setuptools rsync subversion swig unzip zlib1g-dev \
    file wget zstd
```

### Build a package with the SDK

Download and verify the SDK, then extract it:

```sh
wget https://downloads.openwrt.org/releases/25.12.6/targets/lantiq/xrx200/openwrt-sdk-25.12.6-lantiq-xrx200_gcc-14.3.0_musl.Linux-x86_64.tar.zst
wget https://downloads.openwrt.org/releases/25.12.6/targets/lantiq/xrx200/sha256sums
grep -F ' *openwrt-sdk-25.12.6-lantiq-xrx200_gcc-14.3.0_musl.Linux-x86_64.tar.zst' sha256sums | sha256sum -c
```

Check that the checksum command reports `OK` before extracting:

```sh
tar --zstd -xf openwrt-sdk-25.12.6-lantiq-xrx200_gcc-14.3.0_musl.Linux-x86_64.tar.zst
cd openwrt-sdk-25.12.6-lantiq-xrx200_gcc-14.3.0_musl.Linux-x86_64
```

Install the SDK feeds and add this package:

```sh
./scripts/feeds update -a
./scripts/feeds install -a
git clone https://github.com/thecosmicslug/rtl_fm_streamer_openwrt.git package/rtl_fm_streamer
make defconfig
make menuconfig
```

In `menuconfig`, select `Utilities` > `rtl_fm_streamer` as a module (`M`),
then save and exit. Build the package and its dependencies:

```sh
make package/rtl_fm_streamer/compile -j2
```

The APK is written to `bin/packages/mips_24kc/base/`. For a different target,
look under `bin/packages/<architecture>/base/`. After changing the package
source, run `make package/rtl_fm_streamer/clean` before rebuilding. For verbose
output when troubleshooting, add `V=s` to the compile command.

### Install on OpenWrt 25.12

Copy the resulting APK to `/tmp` on the router. For example, from the SDK
directory, replace `ROUTER_IP` and the filename with your own:

```sh
scp bin/packages/mips_24kc/base/rtl_fm_streamer-2.0.2-r16.apk root@ROUTER_IP:/tmp/
```

Then on the router:

```sh
apk update
apk add --allow-untrusted /tmp/rtl_fm_streamer-2.0.2-r16.apk
```

Only use `--allow-untrusted` for a package you built or otherwise trust. It is
needed if the router does not trust the SDK's package signing key. An existing
installation can be upgraded without uninstalling it first.

### Managing the service

A fresh install creates `/etc/config/rtl_fm_streamer` with `enabled` set to
`0`, `sample_rate` set to `192000`, HTTP `port` set to `2346`, `deemphasis`
set to `50`, and `volume` set to `40`. The init script is enabled
automatically, but the service stays inactive until enabled in UCI:

```sh
uci set rtl_fm_streamer.main.enabled='1'
uci commit rtl_fm_streamer
/etc/init.d/rtl_fm_streamer start
```

Set the demodulator sample rate in Hz (the `-s` option) in
`/etc/config/rtl_fm_streamer`. It defaults to `192000`; valid values are
integers from `120000` to `300000`. For example:

```sh
uci set rtl_fm_streamer.main.sample_rate='240000'
uci commit rtl_fm_streamer
/etc/init.d/rtl_fm_streamer restart
```

This is not the WAV output rate, which remains 48 kHz by default. The
configuration file is preserved across package upgrades, so existing sample
rates are not changed. Running the program directly still defaults to 240 kHz.

Set the HTTP listening port (the `-P` option) in the same configuration file.
It defaults to `2346`, including on upgrades with an existing configuration;
valid values are integers from `1` to `65535`. For example:

```sh
uci set rtl_fm_streamer.main.port='12345'
uci commit rtl_fm_streamer
/etc/init.d/rtl_fm_streamer restart
```

Use the configured port in the player URL. This does not change the separate
JSON-RPC port.

Set `deemphasis` to `50` or `75` microseconds and `volume` to a number from
`1` to `50` (fractional values are supported). These map to `-E deemp50` or
`-E deemp75` and `-u`, respectively. Existing configurations without these
options default to `50` and `40`:

```sh
uci set rtl_fm_streamer.main.deemphasis='75'
uci set rtl_fm_streamer.main.volume='30'
uci commit rtl_fm_streamer
/etc/init.d/rtl_fm_streamer restart
```

Use `/etc/init.d/rtl_fm_streamer stop`, `start`, `restart`, or `status` to manage
the service. To disable it, set `rtl_fm_streamer.main.enabled` to `0`, commit
the configuration and stop the service. Use `logread -e rtl_fm_streamer` to
inspect service output.

### Build from the full OpenWrt source

To build firmware as well as the package, use the same release as the router
and select the appropriate target and device in `menuconfig`:

```sh
git clone --branch v25.12.6 --depth 1 https://git.openwrt.org/openwrt/openwrt.git openwrt-25.12.6
cd openwrt-25.12.6
./scripts/feeds update -a
./scripts/feeds install -a
git clone https://github.com/thecosmicslug/rtl_fm_streamer_openwrt.git package/rtl_fm_streamer
make menuconfig
make -j2
```

Select `Utilities` > `rtl_fm_streamer` as `M` for a separate package or `Y` to
include it in the firmware. Packages are written under
`bin/packages/<architecture>/base/`. A full firmware build takes substantially
longer than using the SDK.
