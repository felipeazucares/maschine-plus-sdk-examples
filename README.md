# Maschine+ SDK example: VST3 plug-ins

This repository builds VST3 plug-ins for the Native Instruments Maschine+ with the Maschine+ SDK
and plain CMake. It is an example to copy from: the build setup, the shared code, one instrument
and one effect.

- **Zacken** ([plugins/zacken](plugins/zacken)): an eight-voice synthesizer.
- **Spur** ([plugins/spur](plugins/spur)): a stereo delay.

Maschine+ hosts a plug-in without ever opening its editor. It shows the plug-in's parameters on its
eight knobs and two displays. The plug-ins here therefore have no editor, and their parameters
carry the names, units and display texts that the device shows.

## Requirements

- A Linux computer, x86-64 or ARM64, with `git`. The SDK brings the compiler, CMake and Ninja.
  On Windows, macOS, or Linux without the SDK, use Docker instead: see
  [Build in a container](#build-in-a-container).
- Network access to github.com for the first configure, which downloads the Steinberg VST3 SDK.
  [Dependencies](#dependencies) shows a build without network access.

## Install the SDK

The Maschine+ SDK is a [Yocto SDK](https://docs.yoctoproject.org/sdk-manual/). Its installer holds
a cross compiler for the x86-64 CPU of Maschine+, the headers and libraries of the device with
glibc 2.35, CMake, Ninja, and a CMake toolchain file.

Download the installer from the "Maschine+ SDK" page of the Maschine+ developer portal. There is
one installer for each kind of build computer, and both build for Maschine+:

| Build computer | Installer |
|---|---|
| x86-64 | `NativeOS-MAS-glibc-x86_64-ni-sdk-image-*-toolchain-*.sh` |
| ARM64 | `NativeOS-MAS-glibc-aarch64-ni-sdk-image-*-toolchain-*.sh` |

Run it with the directory to install to after `-d`. Then load the environment in each shell that
you build in:

```bash
chmod +x NativeOS-MAS-glibc-*-ni-sdk-image-*-toolchain-*.sh
./NativeOS-MAS-glibc-*-ni-sdk-image-*-toolchain-*.sh -d ~/maschine-plus-sdk
. ~/maschine-plus-sdk/environment-setup-*
```

## Build

With the environment loaded, in the repository:

```bash
cmake --preset maschine-plus
cmake --build --preset maschine-plus
```

The results are in `build/maschine-plus`:

```
VST3/Release/Zacken.vst3/                    a plug-in bundle
  Contents/x86_64-linux/Zacken.so
  Contents/Resources/moduleinfo.json
VST3/Release/Spur.vst3/                      the same for Spur
bin/Release/vst3render                       the offline render host
bin/Release/validator                        the VST3 SDK's validator
```

Without the presets, the same build is:

```bash
cmake -S . -B build/maschine-plus -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_TOOLCHAIN_FILE=$OECORE_NATIVE_SYSROOT/usr/share/cmake/OEToolchainConfig.cmake
cmake --build build/maschine-plus
```

After each build of a plug-in, the build runs two programs of the VST3 SDK on the bundle.
`moduleinfotool` writes `moduleinfo.json`. The validator tests the plug-in, and a failed test
fails the build.

Both programs are built for Maschine+. They ask for the dynamic loader at its path on the device,
so they do not start directly on a desktop Linux. On an x86-64 build computer, the build starts
them through the loader in the SDK's sysroot ([cmake/TargetLauncher.cmake](cmake/TargetLauncher.cmake)).
To run a built program by hand, do the same:

```bash
run() { "$OECORE_TARGET_SYSROOT/lib/ld-linux-x86-64.so.2" \
          --library-path "$OECORE_TARGET_SYSROOT/lib:$OECORE_TARGET_SYSROOT/usr/lib" "$@"; }
run build/maschine-plus/bin/Release/validator build/maschine-plus/VST3/Release/Zacken.vst3
```

An ARM64 build computer cannot run x86-64 programs. There, the plug-ins build but are not
validated, and they get no `moduleinfo.json`. A host does not need that file to load a plug-in.

## Build in a container

`docker/Dockerfile` makes a Linux build machine with the SDK in it: Ubuntu 22.04, which has the
glibc of the device. It runs wherever Docker runs Linux containers: Docker Desktop on Windows
(with WSL 2) and macOS, Colima on macOS, or Docker on Linux.

1. Download the SDK installer for the computer's processor (see [Install the SDK](#install-the-sdk))
   into `docker/`: x86-64 for a PC, ARM64 for a Mac with Apple silicon. Git ignores it there.
2. From the top directory of the repository, build the image. This takes some minutes and about
   5 GB, and is needed once per SDK:

   ```bash
   docker build -t maschine-plus-sdk docker
   ```

3. Build and test the plug-ins. The bundles are then in `build/docker/VST3/Release`.

   ```bash
   docker run --rm -v "$PWD":/src maschine-plus-sdk           # Linux, macOS
   docker run --rm -v "${PWD}:/src" maschine-plus-sdk         # Windows PowerShell
   ```

A command after the image name runs in the SDK environment instead, in `/src`.

- On ARM64, the validator and the tests are x86-64 programs. They run in QEMU, which is slower.
- Docker must share the repository's folder with the virtual machine it runs in. Docker Desktop
  shares the home folder. Colima shares the folders listed under `mounts` in its configuration.
  In a folder that isn't shared, `/src` is empty and CMake finds no presets.
- On Windows, keep git's line-ending conversion as it is. `.gitattributes` keeps the scripts that
  run in the container in Unix line endings.

## Check the result

Before you copy a plug-in to the device, check what it needs:

```bash
so=build/maschine-plus/VST3/Release/Zacken.vst3/Contents/x86_64-linux/Zacken.so
file $so                                                         # ELF 64-bit LSB shared object, x86-64
objdump -T $so | grep -o 'GLIBC_[0-9.]*' | sort -uV | tail -1    # GLIBC_2.35 or older
objdump -p $so | grep NEEDED                                     # only libraries that the device has
```

Zacken and Spur need `libstdc++.so.6`, `libm.so.6`, `libgcc_s.so.1` and `libc.so.6`, which are part
of the system on the device.

## Test and render

```bash
ctest --preset maschine-plus          # the tests of the common code (tests/)
```

`vst3render` loads a chain of VST3 plug-ins, sets parameters, plays notes and writes a WAV file,
faster than real time. Its options are at the top of
[tools/vst3render/vst3render.cpp](tools/vst3render/vst3render.cpp). This plays Zacken through Spur,
with `run` from [Build](#build):

```bash
run build/maschine-plus/bin/Release/vst3render --out /tmp/spur.wav --seconds 6 \
  --plugin build/maschine-plus/VST3/Release/Zacken.vst3 --notes "48:0:0.2:1.0,55:0:0.2:0.9,63:0:0.2:0.9" \
  --plugin build/maschine-plus/VST3/Release/Spur.vst3 --params "1=0.6"
```

To measure the CPU load on the device, render there with `--bench`. The device has no `rsync`:

```bash
tar -C build/maschine-plus -cf - bin/Release/vst3render VST3/Release/Zacken.vst3 | \
  ssh root@maschine-plus.local 'mkdir -p /tmp/zacken && tar -C /tmp/zacken -xf -'
ssh root@maschine-plus.local 'cd /tmp/zacken && bin/Release/vst3render --out out.wav --seconds 10 \
  --block 128 --bench --plugin VST3/Release/Zacken.vst3 \
  --notes "48:0:9:1,55:0:9:1,60:0:9:1,64:0:9:1,67:0:9:1,72:0:9:1,76:0:9:1,79:0:9:1"; rm -r /tmp/zacken'
```

The preset `host` builds everything with the build computer's own compiler instead, into
`build/host`. It needs CMake 3.25 or newer and Ninja outside the SDK environment.

## Install a plug-in on Maschine+

Plug-ins that do not come with the device go on its SD card, in `Native Instruments/VST/`.

1. Copy the bundle, here `Zacken.vst3`, into `Native Instruments/VST/`. With the card in the device,
   it is mounted at `/run/media/mmcblk0p1`:

   ```bash
   tar -C build/maschine-plus/VST3/Release -cf - Zacken.vst3 | \
     ssh root@maschine-plus.local 'tar -o -C "/run/media/mmcblk0p1/Native Instruments/VST" -xf - && sync'
   ```

   `-o`: the file system of the card has no file owners.
2. On the device, open **Settings > SYSTEM > ADVANCED**, select **Custom VSTs** and switch it on.
3. Press **RESCAN**. **LIST** shows the plug-ins that the scan found.

The plug-in is then in the plug-in menu of each sound, under the vendor *Maschine Plus Lab*: Zacken
with the instruments, Spur with the effects. Its eight parameters are on the knobs in their order:

| Knob | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---|---|---|---|---|---|---|---|
| Zacken | Spread | Cutoff | Resonance | Punch | Attack | Decay | Sustain | Release |
| Spur | Time | Feedback | Diffusion | Width | Drift | Tone | Duck | Mix |

Maschine+ sends polyphonic pressure for each pad. Zacken uses it to open the filter of the note on
that pad.

## Repository layout

```
CMakeLists.txt, CMakePresets.json
cmake/
  Vst3Sdk.cmake          fetches the VST3 SDK
  TargetLauncher.cmake   lets a cross build run the programs it builds
  AddPlugin.cmake        lab_add_plugin(): one call per plug-in
docker/                  Dockerfile and entry script of the container build
common/                  code that every plug-in can use
  dsp/                   header-only signal processing, no VST3 dependency (library lab_dsp)
  vst/                   parameter table, state format, plug-in base class (library lab_vst)
plugins/
  zacken/                Zacken: parameters, voice, chorus, engine, plug-in class
  spur/                  Spur: parameters, engine, plug-in class
tools/
  vst3render/            the offline render host
  measure_*.py           measurements of Zacken and Spur, with wavstats.py
  design_halfband.py     generates the coefficients of common/dsp/Halfband.h
tests/                   tests of common/
```

`common/` holds only what does not depend on one plug-in. Each header explains its own design.
`ZackenEngine.h` and `SpurEngine.h` show the signal paths of the two plug-ins, and `ZackenParams.h`
and `SpurParams.h` the ranges and defaults of their parameters.

### Add a plug-in

1. Create `plugins/<name>/` with a `CMakeLists.txt` that calls
   `lab_add_plugin(<Target> VERSION <x.y.z> <sources>)`, and add the directory to the root
   `CMakeLists.txt`.
2. Describe the parameters as a table of `lab::vst::ParamSpec`
   ([common/vst/ParamTable.h](common/vst/ParamTable.h)). The row index is the VST3 parameter ID.
3. Derive the plug-in class from `lab::vst::ParamEffect`
   ([common/vst/ParamEffect.h](common/vst/ParamEffect.h)). It registers the parameters, formats
   and parses their display texts, and saves and loads the state. The subclass adds the buses and
   `process()`.
4. Give the plug-in its own class ID (any random 128-bit number), name, and four-character state
   magic. [plugins/zacken/ZackenPlugin.cpp](plugins/zacken/ZackenPlugin.cpp) is the model for an
   instrument, [plugins/spur/SpurPlugin.cpp](plugins/spur/SpurPlugin.cpp) for an effect.

All plug-ins save their state in one format, which [common/vst/State.h](common/vst/State.h) defines.

## Dependencies

The only dependency is the [Steinberg VST3 SDK](https://github.com/steinbergmedia/vst3sdk).
[cmake/Vst3Sdk.cmake](cmake/Vst3Sdk.cmake) fetches it at a fixed release tag. To build from a
checkout of your own, for example without network access, pass its path:

```bash
git clone --branch <the GIT_TAG in cmake/Vst3Sdk.cmake> --depth 1 https://github.com/steinbergmedia/vst3sdk.git
git -C vst3sdk submodule update --init --depth 1 base cmake pluginterfaces public.sdk
cmake --preset maschine-plus -DFETCHCONTENT_SOURCE_DIR_VST3SDK=$PWD/vst3sdk
```
