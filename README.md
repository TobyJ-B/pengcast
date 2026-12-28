# launcher

A small app launcher for Hyprland in C++ (Qt 6 and layer-shell). The look and the ranking follow
[Raymarch](https://github.com/SylvanFranklin/raymarch) (MIT); none of its code is used.

    cmake -B build -G Ninja && cmake --build build && ctest --test-dir build
    cmake --install build --prefix ~/.local

    ./scripts/get-dictionary.sh   # offline dictionary, once

Needs Qt 6, layer-shell-qt, libqalculate and wl-clipboard; swaybg, mpvpaper and ffmpeg for wallpapers.

- `src/apps`: finds installed apps and starts them
- `src/search`, `src/usage`: matching, and most-used-first ordering
- `src/calc`: maths, units, currency (libqalculate), time zones and dates
- `src/dictionary`: reads Open English WordNet 2025 (CC BY 4.0)
- `src/store`: clipboard and calculator history (SQLite, 90 days, pinned entries stay)
- `src/wallpaper`: finds, previews and shows wallpapers from `~/Pictures/Wallpapers` (swaybg, mpvpaper)
- `src/desktop`: Hyprland and the clipboard: recording, copying, pasting
- `src/panel`: the window; sizes and colours are at the top of `panel.cpp`

`launcher clipboard`, `define`, `calculations` and `wallpaper` open a command directly. Running it
while it is open closes it. Clipboard history needs this running, from the Hyprland config:

    wl-paste --watch ~/.local/bin/launcher --record-clipboard

`launcher --restore-wallpaper`, also run at login, brings back the last wallpaper.

Copies that password managers mark as secret are not recorded. Data is in `~/.local/share/launcher`.

Keys: Up/Down, Tab or Ctrl+N/J to move, Enter to open, Ctrl+K for actions, Ctrl+P to filter clipboard
types, Esc to go back or close.
