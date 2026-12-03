# Dot Store

The store of the Dot desktop (ADR 0010 of the Dot documents): the applications Dot has
chosen, installed, updated and removed one at a time, apart from the system, which updates
in Settings > Software Update.

- The catalogue comes from [dot-linux-apps/store](https://github.com/dot-linux-apps/store)
  (`catalog.json` and icons of its `catalog` release), cached in `~/.cache/dot-store`.
- Applications are pacman packages from Arch Linux and from Dot's `dot-apps` repository
  ([dot-linux-apps/packages](https://github.com/dot-linux-apps/packages)).
- Installing, updating and removing go through `dot-update` (its `store-*` commands, with
  polkit); an update that needs a newer system waits for Software Update.
- No account, no server of Dot's own.

Built with `dot-toolkit` and the `store` client of `dot-framework`. A system application:
it comes with `dot-desktop` and updates with the system.

## Build

```sh
cmake -S . -B build -G Ninja
cmake --build build
./build/dot-store [--app ID]
```

`build/tests/store-screenshot OUT.png [APP-ID]` renders the store without a compositor;
`build/tests/store-scenario APP-ID PACKAGE OUT` installs and removes an application through
the window (a test machine only: `DOT_UPDATE` must be allowed to change the system).

## Licence

BSD 3-Clause (`LICENSE`).
