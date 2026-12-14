# Clawdio

A desk companion that shows a Claude user's usage and activity on a small screen. A daemon on the PC reads the usage and activity, and the device shows them as an animated mascot with usage gauges.

## Parts of the system

**Device**:
The physical screen unit running the Clawdio firmware, on one of the supported **Boards**.
_Avoid_: ESP32, mascot (for the hardware), clawd

**Board**:
A supported hardware target for the firmware: the M5Stack Core2 or the ESP32-C3 with a round display. Each Board has its own screen layout.
_Avoid_: env, target, platform

**Mascot**:
The animated character on the **Device**'s screen. It shows the current **Expression state** of the **Displayed account**.
_Avoid_: clawd, avatar, sprite (a sprite is one frame of an animation)

**Daemon**:
The program on the user's PC that collects **Usage readings** and **Activity** for each **Account** and serves them to the **Device** as the **Status payload**.
_Avoid_: server, backend, host

**Clawdio Desktop**:
The tray app that runs the **Daemon** for non-technical users. It also offers the **Modes** and the settings.
_Avoid_: GUI, tray app, ClawdIO (old spelling)

**CLI**:
The terminal front-end for the **Daemon**, with the same **Modes** as **Clawdio Desktop**.

**Status payload**:
The single document the **Device** fetches from the **Daemon**. It holds every **Account**'s readings and the **Device settings**.
_Avoid_: wire format, JSON, API response, status

**Transport**:
How the **Status payload** reaches the **Device**: over WiFi (the default) or over **USB serial** (Core2 only). The user picks it per **Device** in the **Setup portal**.
_Avoid_: connection mode, link type

**USB serial**:
The **Transport** where the **Daemon** writes the **Status payload** to the **Device**'s USB port as one line per update, instead of the **Device** fetching it over WiFi. The **Device**'s own log lines share the port.
_Avoid_: UART, COM, serial mode

**Heartbeat**:
The **Status payload** line the **Daemon** re-sends every 5 seconds over **USB serial** even when nothing changed, so the **Device** can tell a quiet **Daemon** from a dead link.
_Avoid_: ping, keep-alive

**Offline state**:
What the **Device** shows in **USB serial** mode when no valid **Status payload** has arrived yet, or none for 15 seconds (three **Heartbeats**): **Focus mode** with a "no data" message, **Usage** unknown (never 0%) and no **Header strip**. It ends by itself when valid lines resume.
_Avoid_: disconnected, timeout screen

**Discovery**:
How the **Device** finds the **Daemon** on the local network without being told its address.

**Setup portal**:
The WiFi access point and web page the **Device** opens when it has no network. There the user enters WiFi credentials and picks the **Device**'s language.
_Avoid_: captive portal, provisioning page, AP

## Usage

**Account**:
One Claude login whose usage the **Daemon** tracks, identified by a short **Label**. There are at most two Accounts.
_Avoid_: user, profile, config dir

**Label**:
The short name the user gives an **Account** (for example "Personal" or "Work"). It is shown on the **Device**.

**Displayed account**:
The **Account** the **Device** is showing right now. The **Device** chooses it, not the **Daemon**.
_Avoid_: active account, selected account, current account

**Session window**:
Claude's rolling 5-hour usage limit period. A window starts with the first message after the previous one has expired.
_Avoid_: session (alone: it clashes with a Claude Code conversation), 5h

**Weekly window**:
Claude's 7-day usage limit period.
_Avoid_: week, 7d

**Usage**:
How much of a **Session window** or **Weekly window** has been consumed, as a percentage of its limit. Unknown usage is never shown as 0%.
_Avoid_: tokens, quota (for the percentage itself)

**Reset countdown**:
The time left until a **Session window** or **Weekly window** resets.

**Usage reading**:
One observation of an **Account**'s **Usage** and **Reset countdowns**, together with the **Usage source** that produced it.

**Usage source**:
Where a **Usage reading** comes from: the **Usage endpoint**, the **Message probe**, or a **Local estimate**.

**Usage endpoint**:
Claude's sessionless usage report. It is the preferred **Usage source** because reading it does not start a **Session window**.

**Message probe**:
A one-token message whose response headers reveal **Usage**. It is a fallback **Usage source** because it consumes a message and can start a **Session window**.

**Local estimate**:
A **Usage** figure that the **Daemon** derives from local Claude Code activity, calibrated against real readings. It is shown as approximate.
_Avoid_: JSONL estimate, guess

**Source health**:
Whether an **Account**'s **Usage sources** are working: _ok_ (the **Usage endpoint** works), _degraded_ (only a fallback works) or _down_ (nothing works).

**Stale**:
Said of a **Usage reading** that is not current: no fresh reading has arrived yet, or the last one is too old.

**Login required**:
An **Account** whose Claude login is missing or expired, so the **Daemon** cannot read its **Usage**.

**Threshold**:
One of three **Usage** percentages (warning, low, critical). When **Usage** crosses one, the **Expression state** changes and so does the colour of the **Gauge**.
_Avoid_: limit (that is Claude's own cap)

**Device settings**:
The settings the **Daemon** sends to the **Device** in the **Status payload**: the language and the **Thresholds**.

## On the screen

**Activity**:
What Claude Code is doing right now for an **Account**: idle, thinking, reading, writing, building, done or error.

**Detail**:
A short line of text describing the current **Activity** (for example the file being read).

**Expression state**:
The **Mascot**'s current mood or behaviour (idle, sad, celebrating, sleeping…), chosen from **Activity**, **Usage**, **Thresholds** and time.
_Avoid_: state (alone), app state, mode

**Expression**:
The look that belongs to an **Expression state**: its animation plus screen brightness.
_Avoid_: emote, face

**Gauge**:
The arc or bar that shows **Usage** for a **Session window** or **Weekly window**.

**Notification line**:
The single line of text under the **Mascot** for short messages: tips, warnings, **Detail**.

**Header strip**:
The top band on a two-**Account** **Device** that shows the **Displayed account**'s **Label**, page dots and the other **Account**'s **Activity**.

**Focus mode**:
A screen layout that hides the **Gauges** and shows only the **Mascot** and a status message, used when the **Device** cannot show **Usage** (connecting, no WiFi, error).

**Celebration**:
The **Expression state** shown when a **Weekly window** resets.

**Mode**:
How the **Daemon** chooses what to send: _Automatic_ (real **Usage** and **Activity**), _Gallery_ (browse **Expressions**) or _Custom_ (a fixed **Expression** or a timed loop).
_Avoid_: profile, view
