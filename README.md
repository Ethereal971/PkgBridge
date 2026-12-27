# PkgBridge

<img src="ps4/sce_sys/icon0.png" alt="PkgBridge icon" width="128">

Installs PS4 packages (.pkg) from an Android phone over a USB cable. No PC, no Wi-Fi, no root on the phone.
For jailbroken PS4s running GoldHEN. Use it with homebrew and with backups of software you own.

- `ps4/` – PS4 homebrew app (C)
- `android/` – Android 8+ app (Java, no libraries)

## Get the apps

Open the **Actions** tab, click the newest run with a green tick, and download `PkgBridge-PS4` and `PkgBridge-Android`
from the bottom of the page. You need to be signed in to GitHub.

To build them yourself, fork this repository and run the same workflow. On a Linux PC, run
`bash tools/setup-sdk.sh && bash ps4/build.sh`, then `ps4/pack.sh` for the .pkg. For Android, open the `android` folder
in Android Studio.

## Use

1. Install `PkgBridge-PS4.pkg` the usual way (USB drive and GoldHEN's Package Installer). Install the APK on the phone.
2. Turn on GoldHEN and open PkgBridge on the PS4.
3. Plug the phone into a front USB port with a cable that carries data. Accept the prompt on the phone.
4. Tap **Add packages**. It installs right away.

**Stream** (default) installs straight from the phone. **Copy first** (Square button) copies the file to the PS4, then
installs it. It needs about twice the space. Try it if streaming fails.

If the cable comes loose, plug it back in within two minutes and the transfer carries on.

## If something goes wrong

The PS4 app writes `/data/pkgbridge/log.txt`, which you can fetch with GoldHEN's FTP server. The run before
that is kept as `log-previous.txt`. What to look for:

| Log line | Meaning |
|---|---|
| `usb: init` with a code starting `8` | The PS4 refused USB access to the app |
| `usb: 0 device(s)` | The phone isn't seen. Try another cable, or set the phone's USB mode to File transfer |
| `usb: accessory protocol reply` other than 2 | The phone didn't answer the switch request |
| `usb: claim failed` | The PS4 won't hand the phone to the app |
| `install: register` with a code | The PS4's installer refused the package |

## How it works

The PS4 is the USB host. It switches the phone into Android's accessory mode, then asks for pieces of the file
(`ps4/src/protocol.h`). A small web server inside the PS4 app, reachable only from the PS4 itself, passes those pieces
to the console's own installer. `ps4/test/run.sh` runs the PS4 logic against the Android server class on a PC.

## Credits

- [Ethereal971](https://github.com/Ethereal971): idea, direction and testing on real hardware
- [Claude](https://claude.ai) by Anthropic: code and design

PkgBridge stands on other people's work:

- [OpenOrbis](https://github.com/OpenOrbis): the open-source PS4 SDK and its tools
- [flatz](https://github.com/flatz/ps4_remote_pkg_installer): Remote Package Installer, which showed how to feed the
  PS4's installer over HTTP
- [cy33hc](https://github.com/cy33hc/ps4-ezremote-client): ezRemote Client, a reference for the installer calls
- [sleirsgoevy](https://github.com/sleirsgoevy/ps4-libjbc): libjbc
- [maxton](https://github.com/maxton/LibOrbisPkg): LibOrbisPkg, which packs the .pkg
- [idc](https://github.com/idc/ps4libdoc): PS4 library documentation
- [Sean Barrett](https://github.com/nothings/stb): stb_truetype and stb_image
- [The Inter Project](https://github.com/rsms/inter): the Inter typeface

## Licence

PkgBridge is free software under the [GNU General Public License v3.0](LICENSE). Included and downloaded components keep
their own licences, listed in [THIRD_PARTY.md](THIRD_PARTY.md).

Not affiliated with or endorsed by Sony, Google, the USB Implementers Forum or the GoldHEN project. PlayStation and PS4
are trademarks of Sony Interactive Entertainment. Android is a trademark of Google LLC.
