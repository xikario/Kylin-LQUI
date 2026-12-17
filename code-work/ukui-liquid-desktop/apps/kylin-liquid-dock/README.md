# kylin-liquid-dock

Independent X11 liquid dock. Qt 5.12 + C++17 + xcb + D-Bus. Shares
`shared/liquid-glass` and `shared/crash-guard`. Does not load `/usr/bin/ukui-panel`
or `LD_PRELOAD`.

## Build

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
ctest --test-dir build --output-on-failure
./scripts/install.sh
```

## Switch

```sh
kylin-switch-dock --mode independent
kylin-switch-dock --status
```

## Offline acceptance (preferred)

Use `./scripts/preview-isolated.sh /tmp/dock-evidence` after building. This uses a disposable home, Xvfb and private D-Bus with four synthetic pins and a live Qt SNI client. The test checks the dock window, strut, pins and tray registration, and writes `preview.json`, `dock.log` and `offline-dock.png`. It never invokes the switcher. A pass confirms the protocol path, not visual parity or approval to replace the production panel.
