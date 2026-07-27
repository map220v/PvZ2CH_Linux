### PvZ2 Launcher for ARM64 Linux

This repo is based on https://gitlab.com/android_translation_layer/bionic_translation, https://gitlab.com/android_translation_layer/libopensles-standalone and https://github.com/Cloudef/android2gnulinux

For the game to run, libSrc.so from pvz2_laucher/libSrc.zip and assets folder from Chinese PvZ2 3.5.7 are required, they must be placed in the same folder as pvz2_launcher executable.

### Dependencies

MESA(libEGL.so and libGLESv2.so), SDL3 and build tools(ninja, gcc, libelf, libunwind, meson)

### Build

```
meson build
meson compile -C build
unzip pvz2_launcher/libSrc.zip -d build/pvz2_launcher
#extract assets folder from dex_native_game.apk to build/pvz2_launcher
#set TWPurchase to false in build/pvz2_launcher/assets/PurchaseChannel.xml.smf
```

### PvZ2 3.5.7 Assets
https://archive.org/download/com.popcap.pvz2cthdxy51 com.popcap.pvz2cthdxy51.zip/files/dex_native_game.apk/assets
