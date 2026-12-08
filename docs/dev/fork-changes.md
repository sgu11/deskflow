# Input robustness fork

This branch integrates upstream through commit `554230c8f`, which removes
pending socket event handlers when the server listener stops. The fork queues
screen entry before refreshing the primary clipboard. The macOS package
preparation uses a fresh CMake cache, selects Homebrew OpenSSL 3 and checks
settings migration before staging the app.

The fork also includes:

- macOS server motion isolation, Dock hover dismissal, and balanced cursor hiding;
- subsecond monotonic clock precision for short timers;
- the existing macOS client IME shortcut path and input relay changes;
- Windows server suppression of local Hangul/Kana toggles during remote input;
- macOS session-lock synchronization through Waynergy's screensaver callback;
- [Windows session-lock synchronization](windows-lock-sync.md);
- focused regression tests, protocol compatibility E2E checks, and a macOS
  local app preparation script.

See `macos-dock-local-build.md`, `macos-ime-client.md`, and
`windows-korean-ime.md`, `macos-lock-sync.md`, and `upstream-sync.md` for behavior
and acceptance limits.

The inherited socket/buffering changes and mixed macOS keyboard injection
paths remain experimental. Publication does not establish that they improve
Wi-Fi performance, fix Korean composition, or resolve stuck modifiers.

The Windows routing policy tests pass on macOS, alongside ServerProxyTests
and KeyStateTests. Native Korean type-3 keyboard acceptance
is still required; the intermittent half-width Katakana symptom is not yet
confirmed fixed. The September 28 source passed 29 non-injecting CTest groups
on macOS arm64 and the read-only modifier mapping case. Linux and protocol E2E
results in `upstream-sync.md` apply to the earlier September 22 revision.
Native macOS-server/Waynergy-client testing confirmed normal round trips and
almost immediate cursor/Dock cleanup. Exact-edge stops without further motion
and other display arrangements still require acceptance.

The September 28 update includes upstream screen-settings and clipboard fixes,
macOS F17-F20 mapping and client display wake, plus an optional Print Screen
setup helper documented in `macos-special-keys.md`.

The Windows RFCOMM bridge marks its local TCP connection with source address
`127.0.0.2`. Deskflow uses that connection hint to pace absolute mouse positions
at 40 Hz before TLS, without changing the wire protocol. The first position after
idle is sent immediately. During bursts the newest position replaces an older
pending one, and the last position is sent even when motion stops. Clicks, wheel
ticks, keys and other messages send a pending position first. Relative motion and
ordinary network connections retain their usual delivery behavior.
Set `rfcommMotionHz=30` under `[server]` in the Deskflow settings file to
try a lower rate on the next RFCOMM connection. The valid range is 30–60 Hz.

When clipboard sharing is enabled, the RFCOMM peer receives at most 1,024
bytes of plain UTF-8 text per item. The server selects text before applying
the limit, so HTML and image representations in a mixed offer are excluded.
It accepts ownership from an RFCOMM peer only after validating the received
item. Waynergy also uses the RFCOMM profile to bound its clipboard offers
before transmission. An over-limit item is skipped in full.
