# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Workflow

When the user asks to commit/push, check whether CLAUDE.md or README.md need updates to reflect the changes made in the session. Update them in the same commit if so. Only update these files at commit time, not during development.

## Project

foot is a fast, lightweight Wayland-native terminal emulator written in C11. This is a fork with custom multi-tab support being actively developed.

## Build Commands

```bash
# Setup (one-time)
meson setup build --buildtype=debug

# Build
meson compile -C build

# Run tests
meson test -C build

# Smoke-test a build under a nested compositor
systemd-run --user --scope --collect -q dbus-run-session -- sh -c 'kwin_wayland --virtual --no-lockscreen --no-global-shortcuts --socket wayland-foottest-$$ & sleep 1; WAYLAND_DISPLAY=wayland-foottest-$$ timeout 20 ./build/foot true; kill $!'

# Performance-optimized release build
meson setup --buildtype=release --prefix=/usr -Db_lto=true build
```

The build uses meson/ninja. Dependencies (fcft, tllist) are auto-fetched as subprojects if not installed system-wide. GCC produces significantly faster binaries than Clang.

Nested `kwin_wayland --virtual` instances run at realtime priority and keep running if the launching terminal dies, so always start them inside a scope that kills the compositor with the test, as above. Always give them a private D-Bus session with `dbus-run-session` too: on the desktop session bus a nested KWin registers as the `kwin` shortcut component with the real session's kglobalaccel (`--no-global-shortcuts` does not prevent it) and marks every KWin shortcut inactive when it exits, so Meta+Arrow, Alt+Tab and the rest stop working until the next login. A run that went wrong shows `Failed to register service org.kde.kglobalaccel` in the journal and `false` from `qdbus6 org.kde.kglobalaccel /component/kwin org.kde.kglobalaccel.Component.isActive`. Before and after a smoke run, check for leftovers with `ls /run/user/1000/ | grep foottest` and `pgrep -af 'kwin_wayland --virtual'`; kill any that remain.

## Continuous Integration

`.github/workflows/ci.yml` is the authoritative CI pipeline. It runs on
Ubuntu 24.04 and includes static Python checks, GCC debug and Clang release
builds, tests, binary smoke checks, and a 7% line-coverage ratchet (raise it
as coverage grows, never lower it). CI forces
the pinned fcft, tllist, and wayland-protocols fallbacks while allowing their
nested dependencies to resolve from the system.

CI-only Python tools are declared in `.github/requirements-ci.in` and
hash-locked in `.github/requirements-ci.txt`. Regenerate the lock file with the
`uv pip compile` command documented in the input file. Dependabot checks
GitHub Actions and Python dependencies monthly. The fcft, tllist, and
wayland-protocols `.wrap` pins are bumped by hand.

Run the CI static checks and the coverage gate locally:

```bash
# Static checks (codespell, mypy, ruff) from the hash-locked tools
python3 -m venv .venv-ci && .venv-ci/bin/pip install --require-hashes -r .github/requirements-ci.txt && .venv-ci/bin/codespell && .venv-ci/bin/mypy && .venv-ci/bin/ruff check .

# Coverage gate (needs .venv-ci for gcovr)
meson setup build-coverage --buildtype=debug -Db_coverage=true && meson test -C build-coverage && .venv-ci/bin/gcovr --root . --exclude tests/ --exclude subprojects/ --exclude build-coverage/ --fail-under-line 7 --print-summary build-coverage
```

C has no separate linter or formatter. GCC and Clang with `-Werror -pedantic`
act as the linter and type checker. Code follows upstream's style, with
whitespace set by `.editorconfig`: reformatting upstream files with
clang-format would turn every upstream merge into conflicts.

Only the fork's pure logic has unit tests (`tests/test-tab-*.c`,
`tests/test-window-state.c`, `tests/test-help-layout.c`,
`tests/test-file-link.c`, `tests/test-agent-report.c`). `tab.c`,
`agent-status.c` and the window-state I/O in
`terminal.c` have no test files of their own because they need a live
compositor: move pure decisions out into small helpers (`tab-close.c`,
`tab-pin.c`, `tab-activity.c`, `tab-title.c`, `window-state.c`,
`help-layout.c`, `file-link.c`, `agent-report.c`) and test them there, and exercise the rest
with the nested-compositor smoke run above. Upstream modules keep upstream's
coverage.

To see the tab bar in a smoke run, open two tabs (`foot --server`, then
`footclient <cmd>` and `footclient --tab <cmd>`; one tab hides the bar) and
screenshot with `spectacle -b -n -f -o <file>` inside the private session.
Start that session as `env XDG_RUNTIME_DIR=<short private dir>
dbus-run-session`: spectacle activates portals, and a private document
portal on the live `/run/user/1000` makes the desktop's own one exit. Keep
the directory path short, or the Wayland socket path passes the 108-byte
limit. Spectacle's portals outlive the private bus; kill them afterwards.

## Distribution and changelog

foot is installed as the `foot-custom` Arch package. `PKGBUILD` clones the
pushed `main` from GitHub, not the local tree, so push before building. Build
and install it with `makepkg -si` in a checkout; `pkgver()` counts commits so
every rebuild reads as an upgrade. A running foot keeps its old binary until
its window closes.

`CHANGELOG.md` is upstream's and is not maintained for fork changes. The fork
changelog is git history plus the fork summary at the top of `README.md`.

## Architecture

**Entry point:** `main.c` - initialization and main event loop.

**Core terminal state:** `terminal.c/h` - the central state machine managing grid, VT state, scrollback, configuration, and tab bar integration. Most features connect through the terminal struct.

**VT sequence processing chain:** `vt.c` (state machine) dispatches to `csi.c` (CSI sequences), `dcs.c` (device control strings), `osc.c` (OS commands), and `sixel.c` (sixel images).

**Rendering:** `render.c/h` - pixman-based rendering pipeline handling font caching, glyph rendering, cell-to-pixel conversion, color management, sixel images, and box-drawing characters. Tab bar rendering (`render_tab_bar()`) is also here.

**Wayland integration:** `wayland.c/h` - xdg-shell window management, surface/subsurface handling, input (keyboard/mouse/touch), clipboard, and protocol support (fractional scaling, color management).

**Configuration:** `config.c/h` parses `foot.ini`. Key bindings are handled in `key-binding.c/h`. Default tab keybindings are defined in `config.c` near the end of the defaults struct.

**Input handling:** `input.c/h` (keyboard/mouse), `search.c/h` (scrollback search), `selection.c/h` (text selection modes), `url-mode.c/h` (URL detection/opening). Tab bar mouse hit-testing uses `tab_x_ends` from the `tab_bar` struct.

**Infrastructure:** `grid.c/h` (cell storage), `server.c/h` (daemon mode), `fdm.c/h` (fd multiplexing), `shm.c/h` (shared memory buffers), `slave.c/h` (PTY management).

## Tab support (custom feature)

`tab.c/h` - tab list management, active/inactive switching, detaching a
terminal from its shared window on shutdown, and per-tab title tracking.
`tab-close.c/h` contains the unit-tested focus-selection helper.
`tab-pin.c/h` contains the unit-tested pinned-tab ordering and width helpers.
`tab-title.c/h` contains the unit-tested helper that strips status glyphs from
an agent's window title.

Key implementation details:
- Tab bar renders as a Wayland subsurface positioned at (0,0), drawn in `render_tab_bar()` in `render.c`. The main surface already sits below any CSD title bar, so no title offset is applied.
- `tab_bar_height()` returns physical pixels (`roundf(20 * scale)`). This value must be included in `set_size_from_grid()` and subtracted from available height in `render_resize()` margin calculations.
- The bar's font is the regular font at its configured size (zoom-independent), loaded by `term_load_font_at_config_size()` and reloaded lazily by `window_ui_font()` in `render.c` when the DPI or scale changes. The help card shares it.
- Tab titles show the shell's current working directory, read from `/proc/<pid>/cwd` via `term_shell_cwd()`. `$HOME` is collapsed to `~`. Titles are refreshed from `tab_on_output()` on PTY output (debounced to 250 ms, a cwd change always comes with a new prompt), on OSC 7, and on window title changes. Nothing polls `/proc` from the render path.
- A tab whose foreground process is on `activity-pulse-processes` shows the window title that process set instead. Claude Code sends its conversation topic by default; Codex sends its thread name when its `[tui] terminal_title` setting includes `thread-title`; agy sets no title of its own, so its tabs show the cwd unless something else sends one to its terminal. `term_set_window_title()` calls `tab_on_window_title()`, which records the foreground pgid at that moment (`tab.title_pgid`) and whether it matched the list (`tab.title_from_agent`), reading `/proc` only when the pgid changes because spinners retitle many times a second. `title_from_agent()` in `tab.c` uses the title only while that same pgid holds the foreground, so a title left behind by an earlier program never shows; otherwise the cwd is used. Leading words made only of symbols (spinner and idle glyphs) are dropped by `tab_title_topic()`, pure and unit-tested in `tab-title.c` (`tests/test-tab-title.c`), so spinner frames do not change the label or redraw the bar. This works whether or not `activity-pulse` is enabled.
- Unpinned tab widths are equal, dividing the bar width left after pinned tabs evenly (`tab_pin_widths()` in `tab-pin.c`). Remainder pixels go to the leftmost unpinned tabs. Cumulative x positions stored in `tab_bar.tab_x_ends` for mouse hit-testing in `input.c`.
- Each tab is enclosed in a 1px border (all four sides) drawn with foreground color at `0x4000` alpha.
- New tabs inherit the parent's `font_sizes` array so zoom level carries over.
- `do_tab_switch()` must transfer both `seat->kbd_focus` and `term->kbd_focus` to avoid hollow cursor on the new tab. It also clears the old tab's `render.pending` flags and destroys the window's in-flight frame callback: `frame_callback()` only services its own terminal, so a leftover callback would draw the old tab and strand the new tab's render.
- Grid vertical margin is anchored to the top (`pad_top`, not centered) to prevent text jumping during zoom.
- Shutdown of a tab sharing its window goes through one choke point: `term_shutdown()` unregisters the PTY (which needs the configured window), then calls `tab_detach()` to remove the tab, move focus, and clear `term->window`, so the deferred `fdm_shutdown()` finds no window to destroy. This covers Ctrl+W, the context menu, the shell exiting, and `footclient` teardown alike. Closing the window from the compositor (`xdg_toplevel_close`) calls `tab_shutdown_window()`, which shuts every tab down; the last one destroys the window. `wayl_win_destroy()` unmaps and frees the tab bar and panes via `tab_bar_unmap()` / `tab_bar_destroy()`. Closed tabs are not retained or recoverable.
- The tab activity indicator is process-agnostic infrastructure. `[tab-bar]`
  `activity-pulse-processes` is a comma-separated list of `name[:RRGGBB]`
  entries (default `claude:d97757,codex:10a37f,agy:1a73e8`); names without a
  color use `activity-pulse-color` (`00cc33`). Only hidden tabs show it (not
  the active tab, not any pane in split mode): a hidden tab shows a dim
  steady tint while its matched process produces a run of output. When the
  run ends (`activity-pulse-quiet-ms` of silence, default 700) the tab is
  marked until it is shown, and `activity-pulse-finish` picks what the mark
  does: `flash` (three pulses of `TAB_ACTIVITY_FLASH_PERIOD_MS`, 800 ms,
  over `TAB_ACTIVITY_FLASH_MS`, then bright), `repeat` (the default: flash,
  then a two-dip flash from and back to the peak every
  `activity-pulse-repeat-ms`, default 30000, minimum one flash), `pulse`
  (no settling) or `steady` (bright, no animation). The first
  `TAB_ACTIVITY_FLASH_MS` is the finished state, the rest done. The pulse
  timer ticks every 50 ms only while something animates; between repeated
  flashes it sleeps until the next one (`tab_activity_next_change()`), and
  new output re-arms the ticks. A run must last
  `TAB_ACTIVITY_MIN_RUN_MS` (1 s) to count, because Claude Code repaints
  on focus-out and that burst must not mark the tab. The output itself
  must span that second, for working as for a finish; the quiet spell
  after it does not count. Only output that prints counts:
  `term->printed` (bumped in `action_print()` and `action_utf8_print()`)
  is compared around `vt_from_slave()` in `fdm_ptmx()`, which then calls
  `tab_on_output(term, printed)`, so cursor moves and attribute changes
  alone never start or extend a run. The
  working/finished/done state machine and the flash curve
  (`tab_activity_flash_level()`) are pure and unit-tested in
  `tab-activity.c` (`struct tab_activity_run`, `tests/test-tab-activity.c`),
  along with process-list matching and color lookup; `tab.c` feeds it from
  `tab_on_output()` and derives visibility lazily, so tab switches need no
  hook. `term_foreground_pgid()` / `term_process_comm()` in `terminal.c` read
  the foreground process from `/proc`, and `render.c` draws the indicator.
  The pulse timer ticks while a run is in progress or a finished mark animates and only
  marks the bar dirty; the render hook renders just the bar and then
  commits the window surface, since the bar is a synchronized subsurface
  whose commit does not show until its parent commits. Replacing the output
  heuristic with the agents' own notification signals was evaluated and
  deferred; `doc/deferred-changes.md` records why and when to revisit.

Keybindings: Ctrl+T (new tab), Ctrl+W (close tab), Ctrl+N (new window in same cwd), Ctrl+Tab / Ctrl+Shift+Tab (next/prev). Also Ctrl+PageDown/PageUp and Shift+Left/Right for next/prev. Ctrl+E toggles split pane mode. Ctrl+D pins/unpins the active tab. Ctrl+Left/Right sends ESC b/f for word movement and Ctrl+Backspace sends ^W to delete the previous word. Ctrl+F starts scrollback search, where Enter and Shift+Enter find the next and previous match. In search, Escape and Ctrl+F run `search-bindings` `commit` (close search, keep the view at the match and the match selected) instead of upstream's `cancel`, which Ctrl+G / Ctrl+C still run to restore the view. PageUp/PageDown scroll the scrollback by a page and Shift+Home/Shift+End jump to its top/bottom (bare Home/End reach the shell). F1 shows the keyboard shortcuts help card. When a default binding in `config.c` changes, update its entry table in `render_overlay()`, the shortcut lists in `README.md` and `doc/foot.1.scd`, the defaults in `doc/foot.ini.5.scd`, and the commented defaults in `foot.ini`.

Pinned tabs (Ctrl+D, `tab-pin` action): `tab.pinned` marks a tab, and pinned tabs always form a contiguous group at the front of the tab list. `tab_toggle_pin()` in `tab.c` moves the active tab to the end of that group when pinning and to the first slot after it when unpinning (`tab_pin_toggle_target()`, unit-tested in `tests/test-tab-pin.c`). Moving reallocates the list node, so `tb->active` is re-found by terminal afterwards. Cycling, clicking, and closing use plain list order, so pinned tabs behave like normal tabs there. Pinned tabs render as unlabeled squares (width = bar height, capped at an equal share). The toggle calls `render_refresh()` because the tab bar is a synchronized subsurface: a bar-only commit does not show until the window surface commits. The toggle is a no-op (key passes through) in split mode, where pane stacking follows list order. New tabs are always unpinned.

Ctrl+W close behavior: when a subprocess is running, Ctrl+W still closes the tab unless the process name is listed in `[tab-bar] close-passthrough-processes` (default `nano`), in which case the key is sent to the application. The check is `term_foreground_process_matches()`. After closing, focus moves to the right neighbor; if the closed tab was rightmost, focus falls back to the left neighbor.

Ctrl+A select-all behavior: when the foreground process name is listed in `[main] select-all-passthrough-processes` (default `claude`), Ctrl+A passes through to the application instead of triggering select-all + copy. Same check as Ctrl+W.

`footclient --tab` (alias `-b`): adds a new tab to an existing foot window rather than opening a new window. Carries the same payload as a normal spawn (cwd, argv, envp, overrides) plus a new `as_tab:1` bit on `struct client_data` in `client-protocol.h` (consumed one of the 5 reserved bits, struct size unchanged). Server-side handling lives in `fdm_client()` in `server.c`: when `as_tab` is set, it picks a target window (focused terminal's `wl_window` first, else `tll_front(wayl->terms)->window`, else NULL which falls back to a normal new-window spawn), passes it to `term_init()`, then calls `tab_attach()`. `tab_attach()` is the post-`term_init` half of the original `tab_new()` exposed in `tab.h`; the Ctrl+T path now goes through `term_init() + tab_attach()` as well.

Right-click context menu on tab bar: right-clicking a tab opens a small menu with a single `Close Tab` item. State (`ctx_menu_*`) lives on `tab_bar`. Rendered via `OVERLAY_TAB_MENU` in `render_overlay()` at the click anchor (clamped to window bounds). While the menu is open, `wl_pointer_button` and `wl_pointer_motion` short-circuit through `tab_ctx_menu_handle_click()` and `tab_ctx_menu_update_hover()` regardless of which surface the pointer is over (overlay subsurface has empty input region, so events land on the underlying grid/tab-bar surface). Any keypress dismisses (handled in `key_press_release()` before the help-overlay check). `tab_close_at_index()` implements the action; `tab_close_active()` is now a thin wrapper around the shared `tab_close_internal()` so non-active-tab closes work too.

## Agent status report (custom feature)

foot publishes its agent tabs for desktop widgets (the Agent Status panel
widget in the user's system repo reads it). `agent-status.c/h` owns the I/O:
one timerfd, the report file `$XDG_RUNTIME_DIR/foot-agents/<pid>.json`
(written to a dot-prefixed temp file and renamed, so watchers see one
`IN_MOVED_TO`), and the control FIFO `<pid>.ctl`. The state lives on
`struct wayland` (`wayl->agent_status`, NULL without `XDG_RUNTIME_DIR`).
`agent-report.c/h` is pure and unit-tested (`tests/test-agent-report.c`):
the JSON writer, with control characters in titles escaped, and the
`focus <id>`, `seen <id>` and `run <path>` parsers.

- Each tab carries a second `struct tab_activity_run`, `tab.desk`, fed from
  `tab_on_output()` next to the tab bar's `tab.activity`. The difference is
  visibility: the bar treats the active tab as visible, while `desk` counts
  a tab as seen only when its window is activated too
  (`update_desk_visibility()`, using `wl_window.is_activated`, set from the
  acked configure in `xdg_surface_configure()`). A finish in the active tab
  of a window in the background is therefore reported until that window is
  focused.
- `tab_on_output()` now runs for windows with one tab as well (the call in
  `fdm_ptmx()` used to require two), so a lone agent window reports. Its
  title refresh then runs too; the bar ignores `dirty` with one tab.
- `agent_status_changed()` arms the timer for 50 ms unless it is armed, so
  calling it on every agent output is a flag check. Callers: agent output in
  an unseen tab, `do_tab_switch()`, a change of `is_activated`, and
  `term_destroy()`. The check (`check()`) asks `tab_agent_report()` for
  each terminal, writes the JSON only when it differs from the last one
  written (wall clock offsets are re-taken only when they drift by more
  than a second, so unchanged state writes nothing), and re-arms every
  250 ms while any unseen tab is mid-run, since working (after 1 s) and
  done (after `activity-pulse-quiet-ms`) follow from time passing.
- Each tab gets `tab.agent_id` from a process-wide counter in `push_tab()`;
  `tab.agent` keeps the process name from the last classification, so an
  entry keeps its name after the agent exits.
- The FIFO is created at startup, so a window that never ran an agent still
  takes commands. It is opened read end non-blocking plus a write end foot
  holds itself, so it never reads EOF. `focus <id>` calls
  `tab_agent_focus()`, which switches tabs; raising the window is the
  compositor's job, which the widget does with a KWin script.
- Each entry carries `shown`: the tab is its window's current tab (or a
  split pane), focused or not (`tab_shown()`, which
  `update_desk_visibility()` uses too). A reader that knows the window is
  on screen and was looked at (the user's system repo uses a webcam gaze
  tracker) can then tell the agent tab was in view.
- The pointer over a window's terminal area counts as a look:
  `tab_pointer_over()` (called from `wl_pointer_enter` and
  `wl_pointer_motion` on the grid surface) marks the tab shown there, or
  the hovered pane in split mode, seen through `tab_agent_seen()` when it
  is finished, with no focus change. A pointer that is already resting
  there when the turn ends needs a nudge, since only motion reports it.
- A quiet spell alone does not end a turn while the agent spins its
  title: when the title was set by the agent (`title_from_agent`) and
  starts with a spinner frame (`tab_title_busy()` in `tab-title.c`: quarter
  circles or braille), the entry reports `working` even after
  `activity-pulse-quiet-ms` of silence. Claude Code spins `◐`/`◑` for a
  whole turn, pauses in output included, and shows `✳` once it ends
  (captured 2026-12-13 over a 26 s answer); without this, a pause to think
  or to run a tool reported the session done mid-answer.
- `seen <id>` calls `tab_agent_seen()`: for a shown tab whose run has
  finished, it sets `desk` visible and back at once, as a focus would, so
  the finished run leaves the report and later output starts a new one. A
  tab that is not shown, or not finished, is left alone.
- `run <path>` calls `tab_run()`: a new tab in the focused window (else the
  first), in the shown tab's shell cwd, running the executable at `path` as
  its only argv (`tab_spawn()`, which `tab_new()` shares). The path must be
  absolute, printable ASCII with no spaces, and fit the 128-byte command
  buffer; anything else is logged and ignored. The caller writes a script
  and passes its path, so no quoting crosses the FIFO. The user's system
  repo uses it for a notification's Ask Claude button (`bin/ask-claude`).
- With no `toplevel-tag` configured, `wayl_win_init()` tags each window
  `foot-<pid>-<n>` so the report's `window` field names a window KWin
  scripts can find (`Window.tag`).
- The report file is not created before the first report. `agent_status_destroy()`
  removes both files from `wayl_destroy()`. A foot server killed with
  SIGTERM while a window has two tabs crashes in `wayl_win_destroy()`
  before that (upstream fork bug, present before this feature), leaving the
  files behind; readers must ignore reports whose pid is not a live foot.

## Split pane mode (custom feature, WIP)

Ctrl+E toggles between tabbed and split-pane view. In split mode, all tabs become simultaneously visible panes arranged in a grid layout.

Key implementation details:
- Each pane is a Wayland subsurface (`tab.pane`) in desync mode, positioned as a child of the main window surface.
- All terminals render independently via per-pane frame callbacks (`tab.pane_frame_cb`), stored on the `struct tab`.
- The render loop (`fdm_hook_refresh_pending_terminals`) skips the inactive-tab filter when `split_mode` is true, allowing all terminals to render.
- `grid_render()` detects split mode and commits to the pane subsurface instead of the window surface. Damage is reported on the pane surface.
- `do_tab_switch()` does not suppress rendering or resize terminals in split mode, since all panes render independently.
- Click-to-focus: clicking a pane switches focus (hover just tracks `split_hovered` for hit-testing). `do_tab_switch()` redraws both old and new panes to update dim state.
- Inactive panes are dimmed with a semi-transparent black overlay applied at the end of `grid_render()`.
- `render_resize()` skips the window geometry in split mode (pane sizes are not window sizes). A configure event in split mode goes to `tab_split_resize()`, which re-lays out the panes for the new size via `split_layout()` and sets the full-window geometry through `render_set_window_geometry()`.
- Pane dimensions use the pre-split content area (tab bar space is not reclaimed). The last column and row absorb the integer-division remainder so panes cover the window.
- Overlays (help card, context menu, flash) are one subsurface per window. `overlay_place()` stacks it above the topmost pane (or the tab bar) and positions it over the active pane; flash messages are additionally drawn into each pane buffer by `render_flash_message()`.
- Creating a new tab or closing down to 1 tab exits split mode automatically; closing one of three or more panes re-lays out the rest.

## Mouse interaction (custom features)

- URLs are underlined on hover. `urls_hover_update()` / `urls_hover_clear()` in `url-mode.c` manage a cached URL list (`term->url_hover`) and toggle `cell->attrs.url` on the live grid. The cache is dropped on scroll (view offset change) and by `fdm_ptmx()` whenever PTY output changes the grid; the next pointer motion rebuilds it.
- Ctrl+Click opens URLs under the cursor in the default browser. Uses `urls_collect()` to find regex and OSC-8 URLs, then `urls_open_at_position()` in `url-mode.c` launches via the configured URL launcher with XDG activation token support.
- When no URL is under the cursor, `files_open_at_position()` scans the view with a path-like regex (`PATH_REGEX` in `url-mode.c`, reusing `regex_detected()` so wrapped lines work), cleans the clicked word with `file_link_clean()`, resolves it against the foreground process's cwd and then the shell's, and runs `[url] file-launch` if the file exists. A clicked `file:` URL of an existing local file goes to `file-launch` too. The default launcher calls `org.freedesktop.FileManager1.ShowItems` through `dbus-send`, passing the activation token as the startup id so the file manager takes focus. The string handling (clean, resolve, URI to path and back) lives in `file-link.c` and is unit-tested in `tests/test-file-link.c`; `file_link_path_from_uri()` wraps upstream's `uri_parse()`, which requires a non-NULL scheme pointer.
- Right-click with an active selection copies the selected text to clipboard and deselects. No flash notification -- the deselection itself is the feedback.
- Flash notifications are centered, including the Ctrl+A select-all flash. `render_flash_message()` can anchor the pill at the mouse cursor when `term->flash.use_mouse_pos` is set, but nothing sets it.

## Help overlay (custom feature)

F1 toggles a keyboard shortcuts help card rendered as an `OVERLAY_HELP` overlay in `render_overlay()` in `render.c`. Each entry is a key and a description in aligned columns. The card uses the zoom-independent tab bar font (`window_ui_font()`), and when it is still taller than the window its groups flow into side-by-side columns of even height, breaking only at the blank lines between groups (`help_layout_flow()` in `help-layout.c`, unit-tested in `tests/test-help-layout.c`). State is tracked via `term->help_visible` in `terminal.h`. Any keypress dismisses the overlay (handled in `key_press_release()` in `input.c` before normal binding dispatch). The `BIND_ACTION_SHOW_HELP` action is defined in `key-binding.h` with default F1 binding in `config.c`.

## Window state persistence (custom feature)

`state_save()` / `state_load()` in `terminal.c` keep the last floating window
size, maximized state, and zoom level in `$XDG_STATE_HOME/foot/state`
(default `~/.local/state/foot/state`). State is written when a window's last
tab shuts down and read in `term_init()` for new windows only (tabs inherit
from their window). Restored values are fallbacks for what the configuration
leaves alone: the file records the configured window size and primary font
size in effect when it was written, and each value is applied only while that
configuration is unchanged. Editing `initial-window-size-*` or the font size
in `foot.ini`, or passing `-w`/`-W`, therefore takes effect immediately.
Zoom is re-applied as the same uniform adjustment the zoom bindings make
(`state_apply_zoom()`), so secondary fonts keep their configured relation to
the primary font. The config struct is never mutated.

The file format, the configuration matching, and the zoom math live in
`window-state.c/h` (`struct window_state`, unit-tested in
`tests/test-window-state.c`); `terminal.c` keeps the file path, the I/O, and
the mapping to and from the terminal and config structs.

## Bell command ${pty} template (custom feature)

The `[bell]` command in foot.ini supports a `${pty}` template variable that
expands to the ringing terminal's pty device (e.g. `/dev/pts/5`). Each tab
has its own pty, so a bell command can tell which tab rang. Expansion
happens in `term_bell()` in `terminal.c` via `spawn_expand_template()` with
`ptsname(term->ptmx)`; the expanded argv is freed after spawning. Configs
without `${pty}` keep working.

## Build Options

Key meson options: `ime` (IME support), `grapheme-clustering` (Unicode via libutf8proc), `tests`, `terminfo`, `docs`. See `meson_options.txt` for the full list.

## Compiler Settings

The build enables `-Werror` - warnings are treated as errors. Uses `-fstrict-aliasing` and `-pedantic`.

## Decision log

Dated reasons for choices that are not obvious from the code.

- 2026-12-18: A tab is active only while its process prints. Codex idle
  in a dot room (`tui_dots`) repaints only its cursor every 5 s and redraws
  its footer when the dot's state changes. Traced on the live session, two
  cursor repaints 500 ms apart reported working for 200 ms, because
  working counted the quiet spell after the output toward the 1 s minimum,
  and a footer change bridged by cursor repaints made a 1.1 s run that
  marked the tab finished. The user's Litra, which follows the report,
  blinked off and on with no new message. Codex sends no notification,
  bell or title for a dot message, so output stays the only signal: a
  reply after the typing indicator's animation still marks the tab.

- 2026-12-04: Agent state reaches the desktop through a file foot writes,
  not through hooks in each agent. foot already knows which agent runs in
  each tab, its color, and when it finished, and it alone knows when the
  user has looked at a tab, which is what clears the mark. Hooks would need
  three integrations and could only clear on the next prompt. A file plus
  inotify needs no D-Bus dependency in foot and lets a QML widget long-poll
  with one helper process per change. Seen means shown in the focused
  window, not just the active tab, because the widget matters most while
  the user is in another application.

- 2026-11-28: An agent tab is named from the window title the agent sets,
  not from a local model summarizing the conversation. Claude Code already
  sends its conversation topic as the title, so naming costs no resources
  and the topic comes from a model that saw the whole conversation. The
  title counts only while the process group that set it holds the
  foreground, so a stale title from an earlier program cannot name the tab.
  The gate reuses `activity-pulse-processes` instead of a new setting.

- 2026-10-22: What the finished mark does is configurable
  (`activity-pulse-finish`), defaulting to `repeat`: a flash at the finish,
  then a bright mark that flashes again every `activity-pulse-repeat-ms`
  (30 s). Each flash is a fresh start of motion, which is what catches the
  eye, so a finish missed while away is still noticed within one interval,
  without the constant peripheral motion of `pulse` while a finished tab is
  deliberately left for later. Windows flashes a taskbar button a few times
  and then leaves it highlighted for the same reason. A finite set of modes
  in foot.ini, not an in-terminal settings panel: every other indicator
  setting is there, and foot.ini is often a managed symlink.
- 2026-10-19: `term_destroy()` unregisters each active notification
  helper from the reaper before freeing it. A desktop notification's
  `notify-send --wait` helper outlives a closed tab or footclient window,
  and its exit callback (`notif_done()`) then ran on the freed terminal and
  crashed the server. The reaper still reaps the helper. Upstream has the
  same bug in server mode.
- 2026-10-12: `wayl_win_destroy()` unmaps the main surface by destroying the
  xdg_toplevel and xdg_surface, not by committing a NULL buffer. KWin drops
  the window contents on a NULL commit, so the close animation showed only
  the title bar. Destroying the role still unmaps the surface and delivers
  the keyboard and pointer leave events while the wl_surface is alive.
- 2026-09-28: Ctrl+click on a file name shows the file selected in the file
  manager instead of opening it, as the user asked; `[url] file-launch`
  changes that. The default goes through the FileManager1 D-Bus interface
  rather than a named file manager so it works outside KDE.
- 2026-09-28: The nested-compositor smoke run goes through
  `dbus-run-session`. Without it, each run disabled the desktop's KWin
  shortcuts until the next login.
- 2026-09-28: The help card is drawn with the unzoomed tab bar font and
  flows into more columns when the window is too short. It used the
  zoomed terminal font, so after zooming in it grew taller than a
  maximized window and its bottom rows were cut off.
- 2026-09-28: The tab activity indicator animates when a run ends, not
  while it runs. The start of motion catches the eye and the end of motion
  does not (Abrams & Christ 2003), so the old pulse-while-working drew
  attention when work began and let the finish, the moment that needs the
  user, pass unnoticed. The finished mark pulses until the tab is
  shown (changed 2026-10-01 from three pulses that settled steady, which
  was too easy to miss; configurable since 2026-10-22).
- 2026-09-27: Each action's default bindings stay adjacent in
  `add_default_key_bindings()`. Overriding an action removes its defaults
  as one contiguous run, so the split-up `spawn-terminal` and
  `tab-next`/`tab-prev` defaults hit a `BUG()`, and with assertions off
  dropped unrelated bindings such as Ctrl+Shift+O. Pinned by
  `test_default_bindings_overridable()` in `tests/test-config.c`.
- 2026-09-27: A background-tab activity run must last
  `TAB_ACTIVITY_MIN_RUN_MS` (1 s) to count. Claude Code repaints when it
  loses focus, so leaving an idle Claude tab produced a burst of output that
  would otherwise mark the tab done.
- 2026-09-27: A bar-only redraw commits the window surface. The tab bar is a
  synchronized subsurface, so the background pulse froze whenever the visible
  tab was idle.
- 2026-09-27: Test files that rely on `assert()` start with `#undef NDEBUG`.
  The Clang release CI job defines `NDEBUG`, which compiled the checks out
  and failed the build on unused variables.
- 2026-09-07: `pkgver()` counts all commits. The 1.26.1 tag is not in this
  fork, so the tag-relative count was always 0 and pacman compared commit
  hashes, reporting spurious downgrades.
- 2026-09-07: Tab shutdown goes through `term_shutdown()` and `tab_detach()`.
  Closing a tab whose shell exited, or closing a window with tabs open,
  crashed the server with a use-after-free of the shared window.
- 2026-04-30: `fdm_ptmx()` dispatches Wayland input between PTY read
  iterations. A tab streaming heavy output (an AI session) kept clicks,
  keys, and tab switches waiting in the socket until the read drained.
- 2026-04-10: The pending frame callback is destroyed and cleared before
  the window pointer is nulled. It was otherwise destroyed twice when
  closing a tab with a running subprocess.
