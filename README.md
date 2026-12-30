<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="icons/pengcast-logo-dark.png">
    <img src="icons/pengcast-logo.png" width="468" alt="Pengcast">
  </picture>
</p>

<p align="center"><strong>A keyboard-first app launcher for Hyprland based on raycast.</strong></p>

Open Pengcast and start typing. Search for an app by name, enter a calculation like `25 * 4`, or type `10 km to miles`. [Typst](https://typst.app) maths works too, such as `sqrt(5) / 2` or `sum_(k=1)^10 k^2`. The apps you use most move to the top of your results.

You can also search your clipboard, look up words offline, change wallpapers and start a focus timer without leaving the keyboard.

## Install on Arch Linux

Pengcast runs on **Hyprland**. There’s no prebuilt package yet. The steps below download the source, build the app and install it for your user account.

### 1. Install the requirements

```sh
sudo pacman -S --needed base-devel git cmake ninja qt6-base qt6-wayland qt6-svg layer-shell-qt libqalculate wl-clipboard
```

### 2. Download and install Pengcast

```sh
git clone https://github.com/TobyJ-B/pengcast.git
cd pengcast
cmake -S . -B build -G Ninja
cmake --build build
cmake --install build --prefix "$HOME/.local"
```

### 3. Open Pengcast

```sh
~/.local/bin/launcher
```

Type an app name and press **Enter** to open it. Press **Esc** to close Pengcast. The executable is named `launcher`, so existing shortcuts still work.

## Set a keyboard shortcut

Choose a free key combination. These examples use **Super + S** to open or close Pengcast. If that shortcut is already assigned, replace the existing binding or choose another key.

**Hyprland Lua** — add to `~/.config/hypr/hyprland.lua`:

```lua
hl.bind("SUPER + S", hl.dsp.exec_cmd("~/.local/bin/launcher"))
```

**Classic Hyprland config** — if you use `~/.config/hypr/hyprland.conf` instead:

```ini
bind = SUPER, S, exec, ~/.local/bin/launcher
```

Reload your config with `hyprctl reload`, then press **Super + S**.

## Optional features

### Clipboard history

Clipboard recording is off until you start the watcher. To enable it at login and open history with **Super + V**, add the matching snippet to your Hyprland config, then sign out and back in.

**Lua**

```lua
hl.bind("SUPER + V", hl.dsp.exec_cmd("~/.local/bin/launcher clipboard"))
hl.on("hyprland.start", function()
    hl.exec_cmd("wl-paste --watch ~/.local/bin/launcher --record-clipboard")
end)
```

**Classic**

```ini
bind = SUPER, V, exec, ~/.local/bin/launcher clipboard
exec-once = wl-paste --watch ~/.local/bin/launcher --record-clipboard
```

**Privacy:** Clipboard and calculator history are stored locally in `~/.local/share/launcher` by default. Unpinned entries expire after 90 days. Pengcast skips recognized password-manager copies, but other sensitive content can still be saved.

### Offline dictionary

From the `pengcast` folder, run these commands once to download about 10 MB of dictionary data:

```sh
sudo pacman -S --needed curl unzip
./scripts/get-dictionary.sh
```

Open **Define Word** in Pengcast and type a word. Lookups work offline after the download.

### Wallpaper

Install `swaybg` for still images. For video wallpapers, install `mpvpaper` and `ffmpeg` as well.

```sh
sudo pacman -S --needed swaybg
mkdir -p ~/Pictures/Wallpapers
```

Put your files in `~/Pictures/Wallpapers`, then search for **Change Wallpaper** in Pengcast. To restore your last selection at login, run `~/.local/bin/launcher --restore-wallpaper` from your Hyprland startup config.

### Focus timer

Search for **Pomodoro** to start a 25-minute focus session, a 5-minute break or a 15-minute break. Type a number to set your own duration in minutes.

Alerts use a systemd user timer, `notify-send` and `pw-play`. On Arch, install the notification and audio tools with:

```sh
sudo pacman -S --needed libnotify pipewire-audio
```

You’ll also need a running notification daemon to see the alert.

## Keyboard shortcuts

| Key | Action |
| --- | --- |
| ↑ / ↓ | Move through results |
| Enter | Open the selected result |
| Ctrl + K | Show available actions |
| Ctrl + P | Filter clipboard history by type |
| Esc | Go back or close Pengcast |

## Update

From the folder you cloned, run:

```sh
git pull --ff-only
cmake --build build
cmake --install build --prefix "$HOME/.local"
```

## Uninstall

Remove the Pengcast shortcuts and startup commands from your Hyprland config, then sign out and back in to stop the clipboard watcher. If you installed with the steps above, remove these files:

```sh
rm -f ~/.local/bin/launcher ~/.local/share/applications/pengcast.desktop ~/.local/share/icons/hicolor/64x64/apps/pengcast.png
```

This keeps your history, settings and dictionary. To erase them too, delete `~/.local/share/launcher` after checking its contents.

## License and credits

Pengcast is available under the [MIT License](LICENSE). The optional dictionary uses [Open English WordNet 2025](https://en-word.net/) under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
