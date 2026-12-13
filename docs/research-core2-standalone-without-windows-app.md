# Can the Core2 Clawdio work without the Windows companion app?

Researched 2026-12-12. Repo state: `main` at `f53fb9c`. The Core2 material cited below (`docs/ports/core2.md`, the boot log, the planned `a2`/`lbl` fields, the heap figure) is on the `overnight/core2-integration` branch, as of `f093fd2`; line numbers refer to that branch. The upstream (`cegware/clawdio`, `upstream/main` at `76ee482`) has the same collector, credential reader and firmware API client, so everything below also applies upstream.

Labels used below: **[doc]** means an official source says so (linked). **[repo]** means it was read in this repository. **[observed]** means it was checked on this machine. **[inference]** means it is my reasoning and no source states it. **[unverified]** means a claim I could not trace to a primary source.

## Answer in brief

- **Technically yes, for the usage gauges. Not for the activity animations.** An ESP32 on WiFi can make the same HTTPS request the daemon makes today and read the same headers. But the "thinking / reading / writing / done" activity comes from Claude Code's local transcript files on the PC ([daemon/jsonl_watcher.py](../daemon/jsonl_watcher.py) L61-64). A device on its own can never see those. A fully standalone Core2 would show the 5h/7d arcs, and the mascot would mostly sit idle.
- **The only way to get the subscription (Pro/Max) 5h/7d numbers directly from Anthropic uses undocumented behaviour and a subscription OAuth token.** The daemon sends a 1-token Messages API request with the Claude Code OAuth token. It then reads the `anthropic-ratelimit-unified-5h/7d-*` response headers ([daemon/collector.py](../daemon/collector.py) L6-25, L73-92). Those headers and the `oauth-2025-04-20` beta flag do not appear in Anthropic's [rate-limit docs](https://platform.claude.com/docs/en/api/rate-limits) **[doc: absent]**. Anthropic's [Claude Code legal page](https://code.claude.com/docs/en/legal-and-compliance#authentication-and-credential-use) says OAuth is "designed to support ordinary use of Claude Code and other native Anthropic applications". The [Consumer Terms](https://www.anthropic.com/legal/consumer-terms) ban access "through automated or non-human means" except with an API key or explicit permission. Moving this probe into firmware adds no new automated-access exposure, because the daemon already has it. But it adds a credential-storage and credential-collection risk: the token would sit on a device that anyone at the desk can pick up (see [Terms](#terms)).
- **The documented, ToS-clean routes don't give the numbers Clawdio shows.** An API key gets organisation RPM/token rate limits, not the subscription windows. The Admin usage API needs an organisation Admin key and lags by about 30 minutes. Neither covers Pro/Max usage.
- **Recommendation: drop the Windows app, but keep the data source on the PC, with no credential on the device.** Claude Code itself passes the 5h/7d figures to status-line scripts. The documented `rate_limits` field covers Pro, Max and Ultra subscribers ([statusline docs](https://code.claude.com/docs/en/statusline)). Its HTTP hooks can POST activity events to any URL ([hooks docs](https://code.claude.com/docs/en/hooks)). With a small firmware change (accept pushes) plus a few lines in `~/.claude/settings.json`, the Core2 gets gauges *and* activity on Windows, macOS or Linux. No companion app, no token on the device. See [Recommendation](#recommendation).

## What the Windows app does today

The "Windows app" is ClawdIO Desktop: a PyQt6 tray GUI ([daemon/gui/app_gui.py](../daemon/gui/app_gui.py)) packaged by PyInstaller and Inno Setup ([installer/clawdio.spec](../installer/clawdio.spec) L47-64). It wraps the flat Python modules in `daemon/`. (The nested `daemon/daemon/` copy is stale; the installer builds from `daemon/` ([installer/clawdio.spec](../installer/clawdio.spec) L47).) The CLI (`daemon/cli.py`) runs the same core.

### 1. Usage data (session 5h / weekly 7d)

| Step | What happens | Where |
|---|---|---|
| Credential | Reads `accessToken` from `~/.claude/.credentials.json` (also tries `%LOCALAPPDATA%\Claude\` and `%APPDATA%\Claude\`). This is the Claude Code subscription OAuth token. | [daemon/credentials.py](../daemon/credentials.py) L10-44 |
| Re-read every poll | The file is re-read before each fetch, so a token refreshed by Claude Code is picked up. The daemon never refreshes the token itself. | [daemon/daemon.py](../daemon/daemon.py) L58-70 |
| Request | `POST https://api.anthropic.com/v1/messages`, model `claude-haiku-4-5-20251001`, `max_tokens: 1`, prompt `"hi"`. | [daemon/collector.py](../daemon/collector.py) L6-11, L33 |
| Auth headers | `Authorization: Bearer <token>`, `anthropic-beta: oauth-2025-04-20`, `anthropic-version: 2023-06-01`, and `User-Agent: claude-code/2.1.5`. That user agent presents the request as coming from Claude Code. | [daemon/collector.py](../daemon/collector.py) L19-25 |
| Data | Reads `anthropic-ratelimit-unified-5h-utilization`, `-7d-utilization` (fraction, scaled to 0-100) and `-5h-reset`, `-7d-reset` (epoch seconds, converted to minutes from now). | [daemon/collector.py](../daemon/collector.py) L56-92 |
| Errors | 401 gives `token_expired` ("run claude login"). 429 gives `rate_limit` with a `retry-after` back-off (capped at 300 s). | [daemon/collector.py](../daemon/collector.py) L36-50, L78-101 |
| Interval | Every 300 s by default (`CLAWDIO_POLL_INTERVAL`), "to prevent 429". | [daemon/daemon.py](../daemon/daemon.py) L152-153 |
| Fallback | Without a valid token, scales the token counts in local JSONL files by the last API calibration. | [daemon/usage_estimator.py](../daemon/usage_estimator.py), [daemon/daemon.py](../daemon/daemon.py) L44-56 |

Every probe is a real (tiny) Haiku inference billed to the user's subscription limits **[inference]**.

### 2. Activity (mascot animations)

`JsonlWatcher` tails the most recently modified `~/.claude/projects/**/*.jsonl` file every second. It maps tool use to `thinking`, `reading`, `writing`, `building` or `done`, plus a short detail string (`det`). It falls back to `idle` after 10-15 s ([daemon/jsonl_watcher.py](../daemon/jsonl_watcher.py) L61-64, L91-122). The main loop pushes this into the shared state every second ([daemon/daemon.py](../daemon/daemon.py) L118-129).

### 3. GUI-only extras

Language (`lang`), usage thresholds (`twp`/`tlp`/`tcp`), and a forced-expression debug override (`dbg_state`) for the Gallery and Custom modes ([daemon/gui/controller.py](../daemon/gui/controller.py) L140-162; defaults in [daemon/server.py](../daemon/server.py) L12-28).

### 4. Transport to the device

- **Discovery:** the device broadcasts `CLAWDIO_DISCOVER` on UDP 52944. The daemon replies `CLAWDIO_HERE:<port>` ([daemon/discovery.py](../daemon/discovery.py) L5-21; [src/api/api_client.cpp](../src/api/api_client.cpp) L28-70).
- **Data:** the **device polls** `GET http://<pc>:52943/api/status`. This is plain HTTP, unauthenticated, served on `0.0.0.0` by Flask ([daemon/server.py](../daemon/server.py) L30-34, L50-55).
- **Poll rate:** every 5 s normally, 2 s while active, with a 3 s timeout ([src/config/config.h](../src/config/config.h) L58-67; [src/api/api_task.cpp](../src/api/api_task.cpp) L23-50).
- **Payload:** flat JSON `{"s","sr","w","wr","pi","ok","st","act","det","src","lang","err","twp","tlp","tcp","dbg_state"}` ([src/api/api_client.cpp](../src/api/api_client.cpp) L121-248).

### What the Core2 firmware expects

- **Network role:** an HTTP *client* only. It has no server for data. The only server is the WiFi-setup portal on an **open** AP `ClawdIO-Setup` ([src/wifi/wifi_provisioning.cpp](../src/wifi/wifi_provisioning.cpp) L22, L285-308).
- **Usage fields:** `s`/`w` are 0-100 and `sr`/`wr` are *minutes* until reset, already computed by the PC. The firmware has no clock or epoch handling for resets ([src/api/api_client.cpp](../src/api/api_client.cpp) L122-138).
- **Errors:** `err` = `rate_limit` / `token_expired` / `no_token` drive the RATE_LIMIT and LOGIN_REQUIRED activities ([src/api/api_client.cpp](../src/api/api_client.cpp) L194-207).
- **Storage:** NVS via Arduino `Preferences`, plain, holding WiFi SSID and password and the language ([src/wifi/wifi_provisioning.cpp](../src/wifi/wifi_provisioning.cpp) L335-408). Flash/NVS encryption is not enabled ([platformio.ini](../platformio.ini) L39-60) **[repo]**.
- **Memory:** about 97.5 KB of free heap after all tasks start on the test unit ([docs/ports/core2-boot.log](ports/core2-boot.log) L45). Planned v1 protocol additions are `lbl` and a nested `a2` for a second account ([docs/ports/core2.md](ports/core2.md) L108).

## The facts each option depends on

### Anthropic endpoints and credentials

- **Documented rate-limit headers** are the `anthropic-ratelimit-requests|tokens|input-tokens|output-tokens-{limit,remaining,reset}` family plus `retry-after`. They describe *organisation* API limits measured per minute (RPM/ITPM/OTPM) under usage tiers ([rate limits](https://platform.claude.com/docs/en/api/rate-limits#response-headers)) **[doc]**. No `unified-5h/7d` header is documented there **[doc: absent]**. A search of platform.claude.com and code.claude.com found neither `anthropic-ratelimit-unified` nor `oauth-2025-04-20`. Only third-party reverse-engineering write-ups mention them **[unverified as official]**.
- **Subscription limits:** Pro and Max have a five-hour session limit and a weekly limit. The limits are shared between Claude (web/desktop/mobile) and Claude Code. Verified Ultra accounts have no five-hour limit ([support article](https://support.claude.com/en/articles/11145838-using-claude-code-with-your-pro-or-max-plan)) **[doc]**.
- **Credential file:** on Windows, Claude Code stores credentials in `%USERPROFILE%\.claude\.credentials.json` ([authentication](https://code.claude.com/docs/en/authentication#credential-management)) **[doc]**. The file on this machine holds `claudeAiOauth.{accessToken, refreshToken, expiresAt, refreshTokenExpiresAt, scopes, subscriptionType, rateLimitTier, ...}`. At check time the access token had **4.8 hours** left. Its scopes were `user:inference, user:sessions:claude_code, user:file_upload, user:mcp_servers, user:plugins, user:profile, user:privacy_consents:write` **[observed; only key names, expiry and scopes were read, no secret values]**. So the access token is short-lived. A device keeping a copy would need to refresh it, with the refresh token and Anthropic's OAuth token endpoint, and that endpoint is not publicly documented **[inference / unverified]**.
- **Long-lived token:** `claude setup-token` mints a **one-year** OAuth token "for CI pipelines, scripts, or other environments where interactive browser login isn't available". It is meant to be used as `CLAUDE_CODE_OAUTH_TOKEN` *by Claude Code*, and it needs a Pro, Max, Ultra, Team or Enterprise plan ([authentication](https://code.claude.com/docs/en/authentication#generate-a-long-lived-token)) **[doc]**. The docs don't say whether it carries the same scopes as `/login`, or whether it works for direct `/v1/messages` calls outside Claude Code **[unverified]**.
- **Admin usage API:** `/v1/organizations/usage_report/messages` and `/cost_report` need an Admin API key (`sk-ant-admin01-...`) or an `org:admin` OAuth token. "An individual Claude Console account can't create an Admin API key" without first setting up an organisation. Data "typically appears within about 30 minutes". Polling "once per minute" is supported. It reports Console/API usage ([Usage and Cost API](https://platform.claude.com/docs/en/manage-claude/usage-cost-api)) **[doc]**. It does not report claude.ai subscription windows **[inference: the page only covers Console organisations]**.
- **Claude Code's own sanctioned exports:**
  - The status-line JSON includes `rate_limits.five_hour.used_percentage`, `rate_limits.seven_day.used_percentage` and the matching `resets_at` (epoch seconds). These "appear only for claude.ai Pro, Max, and Ultra subscribers", only "after the first API response in the session", and each window "may be independently absent" ([statusline](https://code.claude.com/docs/en/statusline)) **[doc]**.
  - Hooks support `"type": "http"`, which POSTs the event JSON to a `url`. Events include `UserPromptSubmit`, `PreToolUse`, `PostToolUse`, `Stop`, `Notification` and `SessionStart` ([hooks](https://code.claude.com/docs/en/hooks)) **[doc]**. Hook input carries no usage figures **[doc, per the common-field list; the per-event schemas were only partly read]**.

### Terms

- **Consumer Terms**, effective Oct 8, 2025. They forbid accessing the Services "through automated or non-human means, whether through a bot, script, or otherwise", "Except when you are accessing our Services via an Anthropic API Key or where we otherwise explicitly permit it". They also forbid sharing "Account login information, Anthropic API key, or Account credentials" ([Consumer Terms](https://www.anthropic.com/legal/consumer-terms)) **[doc]**.
- **Claude Code legal page:** "OAuth authentication is intended exclusively for purchasers of Claude Free, Pro, Max, Ultra, Team, and Enterprise subscription plans and is designed to support ordinary use of Claude Code and other native Anthropic applications". Developers building products "should use API key authentication". It "does not permit third-party developers to ... route requests through Free, Pro, Max, or Ultra plan credentials on behalf of their users". Developers "may not collect, store, or intermediate Claude.ai credentials or session tokens". Anthropic "may [enforce these restrictions] without prior notice" ([legal and compliance](https://code.claude.com/docs/en/legal-and-compliance#authentication-and-credential-use)) **[doc]**.
- **Usage Policy:** "Intentionally bypass or interfere with capabilities, restrictions, or guardrails established within our products" ([AUP](https://www.anthropic.com/legal/aup)) **[doc]**.
- **How this applies to Clawdio [inference, not legal advice].** A user who copies their own token into their own device is not a third party acting "on behalf of their users". But a 1-token probe sent every few minutes by a script is plainly "automated" access with a subscription credential and no API key. The `User-Agent: claude-code/...` header makes it look like Claude Code when it isn't. A distributed firmware feature that asks users to paste their token into the device's open setup portal is close to "collect[ing] ... Claude.ai credentials". Today's daemon already carries the automated-access and user-agent risks. A standalone device would add the credential-collection one.

### ESP32 / Core2 security and TLS

- **Hardware:** Core2 v1.3 = ESP32-D0WDQ6-V3, 16 MB flash, 8 MB PSRAM ([M5Stack Core2 v1.3](https://docs.m5stack.com/en/core/Core2_v1.3)) **[doc]**.
- **NVS encryption** (XTS-AES) in its documented flash-encryption scheme requires **flash encryption** as a "prerequisite". Keys live in an `nvs_keys` partition ([NVS encryption](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/storage/nvs_encryption.html)) **[doc]**. Without it, NVS is plaintext. Anyone with the device and a USB cable can dump the flash and read stored secrets **[inference; the same already holds for the WiFi password stored in NVS today]**.
- **Flash encryption** means "physical readout of flash will not be sufficient to recover most flash contents". Limits:
  - It "may not prevent an attacker from modifying the firmware", so Espressif recommends pairing it with Secure Boot.
  - Release mode allows new plaintext images only by OTA. Turning encryption off can be done "only ... three times per chip" ([flash encryption](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/security/flash-encryption.html)) **[doc]**.
  - These are one-way eFuse changes. On a hobby device they make reflashing harder for good **[inference]**.
- **Secure Boot v2** is "supported on ESP32 (v3.0 onwards)" and blocks unsigned code ([Secure Boot v2](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/security/secure-boot-v2.html)) **[doc]**.
- **Fault injection:** older ESP32 silicon let a voltage glitch bypass eFuse read protection of the flash-encryption key (CVE-2019-17391). Espressif says ECO V3 is hardened against this ([Espressif advisory](https://www.espressif.com/en/news/Security_Advisory_Concerning_Fault_Injection_and_eFuse_Protections)) **[doc, via search summary of the advisory]**. The test unit's actual chip revision is unconfirmed (see [Open questions](#open-questions)).
- **Arduino toolchain:** the Core2 env uses the precompiled Arduino core ([platformio.ini](../platformio.ini) L39-60). Turning on flash/NVS encryption realistically means building with ESP-IDF options, such as Arduino as an ESP-IDF component, which gives "the full flexibility of the ESP-IDF" ([Arduino as component](https://docs.espressif.com/projects/arduino-esp32/en/latest/esp-idf_component.html)) **[doc for the quote; inference that it's needed for these features]**.
- **TLS:** ESP-IDF ships an x509 bundle from Mozilla's NSS roots (full list of more than 130 roots, or a common subset of about 38). It is compiled into the app and updated by shipping new firmware ([cert bundle](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/protocols/esp_crt_bundle.html)) **[doc]**. Espressif's own figure for an HTTPS request is about **42 KB of heap** by default, or about 22 KB with dynamic TX/RX buffers ([mbedTLS](https://docs.espressif.com/projects/esp-idf/en/stable/esp32/api-reference/protocols/mbedtls.html#reducing-heap-usage)) **[doc]**. Against about 97.5 KB of free heap ([core2-boot.log](ports/core2-boot.log) L45), one TLS connection fits but takes a large share **[inference]**. Whether Arduino `WiFiClientSecure` exposes the bundle and puts mbedTLS buffers in PSRAM in the pinned core version is **[unverified]**.

## Options for standalone operation

### Option A: the device probes `/v1/messages` with a subscription OAuth token (port collector.py to firmware)

- **Endpoint:** `POST https://api.anthropic.com/v1/messages`. The endpoint is documented. The OAuth bearer + `oauth-2025-04-20` beta + `unified-5h/7d` headers are **undocumented** and can change or vanish without notice.
- **Auth:**
  - Either copy the `/login` access token, which is short-lived (hours, observed). The device would then also need the refresh token and an undocumented refresh endpoint.
  - Or use a `claude setup-token` one-year token. That one is documented, but only for use *by Claude Code*.
- **Token storage:** NVS. It is plaintext unless flash encryption plus NVS encryption are enabled (one-way eFuse changes that complicate development). Entering the token through the current open `ClawdIO-Setup` AP sends it unencrypted over the air.
- **Security:** the token carries `user:inference` and other user scopes **[observed]**. Whoever lifts it from the device can spend the owner's subscription and act as them against those scopes until it expires (up to a year for a setup-token). Revoking it means logging out, or waiting for expiry **[inference; no documented per-token revoke for setup-tokens found]**. Serial logs and HTTP logs must never print it.
- **ToS / rate limits:** automated non-API-key access with subscription OAuth outside Claude Code conflicts with the Consumer Terms automation clause and the "native Anthropic applications" wording. Every probe also uses real quota. 429s must be respected (the daemon backs off up to 300 s).
- **Fidelity:** exact 5h/7d numbers, but **no activity**.

### Option B: the device probes `/v1/messages` with a Console API key

- **Endpoint/auth:** fully documented. API keys are the sanctioned route for scripts and devices under the Consumer Terms exception.
- **Data:** only the documented organisation RPM/token-per-minute headers. They say **nothing about Pro/Max 5h/7d usage**. That makes it useless for a subscription user's gauges. It would only make sense if Clawdio were redesigned around API spend.
- **Security:** key theft means billed usage. A spend limit on a dedicated workspace limits the damage ([rate limits: workspace limits](https://platform.claude.com/docs/en/api/rate-limits#setting-lower-limits-for-workspaces)). The storage issues are the same as in Option A.
- **Cost:** every probe is paid API usage.

### Option C: the device polls the Admin Usage/Cost API

- **Endpoint/auth:** documented `/v1/organizations/usage_report/messages`. It needs an **Admin key**, the most powerful organisation credential. Individuals need an organisation first. Not available on the claude.ai Team plan **[unverified]**.
- **Data:** Console/API usage with about 30 minutes of lag, in bucketed history. It has no subscription windows and no live data.
- **Security:** worst of all the options. An Admin key on a desk gadget hands over organisation administration.
- **Verdict:** not suitable.

### Option D (recommended): no companion app; Claude Code pushes to the device

- **Source:** Claude Code's own documented status-line `rate_limits` fields for 5h/7d (subscribers), and documented HTTP hooks for activity.
- **Wiring:**
  - A one-line status-line command (for example `curl -s -X POST --data-binary @- http://<core2>/api/push`) forwards the status-line JSON.
  - `"type": "http"` hooks on `UserPromptSubmit`, `PreToolUse`, `PostToolUse` and `Stop` POST activity events.
  - The device parses `rate_limits.*.used_percentage` and `resets_at`.
- **Firmware changes:**
  - Add a small HTTP server endpoint. The firmware has a WebServer for the portal already.
  - Accept pushes as well as, or instead of, polling.
  - Get time from SNTP, or compute minutes on the PC side, to turn `resets_at` into a countdown.
  - Use mDNS or a fixed IP so Claude Code knows the device's address.
- **Auth/storage:** **no Anthropic credential on the device.** Optionally use a shared secret header, which HTTP hooks support through `headers` + `allowedEnvVars`, so other LAN hosts can't spoof states.
- **ToS:** uses only features Anthropic documents for this purpose. No extra API calls and no quota use.
- **Limits:**
  - Data updates only while a Claude Code session is running. `rate_limits` appears only after the first response.
  - Usage from claude.ai web or desktop (shared limits) shows up only at the next Claude Code response.
  - The PC must be on, but no extra app is installed. It works on any OS that runs Claude Code.
  - The two-account plan maps naturally: each `CLAUDE_CONFIG_DIR` profile pushes with its own label.

### Option E: keep a relay, but move it off Windows

Run the existing Python daemon headless on any always-on host, such as a Raspberry Pi or a NAS. It needs a copy of the credentials file, which goes stale as tokens rotate. Activity still needs the PC's JSONL files. This adds a host, keeps the ToS issues of Option A, and spreads the credential to a second machine. It is listed for completeness.

## Comparison

| | A: OAuth probe on device | B: API key on device | C: Admin API on device | **D: Claude Code pushes** | E: headless relay |
|---|---|---|---|---|---|
| Needs PC software | None | None | None | Claude Code config only | Daemon on another host |
| 5h/7d subscription gauges | Yes (exact) | **No** (wrong metric) | **No** | Yes (while a session is active) | Yes |
| Activity animations | No | No | No | **Yes** | Only with PC file access |
| Endpoint documented | Endpoint yes; headers and OAuth beta **no** | Yes | Yes | Yes | As A |
| Credential on device | Subscription OAuth (hours or 1 year) | API key | **Admin key** | **None** | None on device; token on relay |
| Secure storage effort | Flash + NVS encryption (eFuse, one-way) | Same | Same | None | n/a |
| ToS position | Conflicts with automation and OAuth-use wording | Permitted | Permitted | Permitted (documented features) | As A |
| Quota/cost per poll | Uses subscription quota | Paid API usage | Free; poll at most once per minute | Zero | As A |
| Breakage risk | High (undocumented) | Low | Low | Low (documented fields) | High |
| Firmware work | TLS client, token storage and refresh, SNTP | Same | Same plus JSON aggregation | HTTP push endpoint, mDNS/SNTP | None |

## Recommendation

1. **Don't put a subscription token on the Core2 (Option A).** It works today but depends on undocumented headers. It conflicts with the Consumer Terms automation clause and the Claude Code OAuth-use policy. And it needs one-way flash/NVS encryption to protect a credential with inference scope. Options B and C don't produce the numbers Clawdio shows.
2. **Remove the Windows app by moving to Option D.** Claude Code already exports exactly `five_hour` / `seven_day` `used_percentage` + `resets_at` to status-line scripts, and can POST hook events over HTTP. That covers both halves of today's payload (`s/sr/w/wr` and `act`) with no credential anywhere new, on any OS.
3. **Suggested shape [inference]:**
   - Add `POST /api/push` to the firmware, accepting either the status-line JSON or a hook event, plus an optional shared-secret header.
   - Keep the existing poll path so the daemon stays a supported option for users who want the Gallery/Custom modes or estimates outside sessions.
   - Ship a sample `settings.json` snippet in the README.
   - This is a protocol change, so per [docs/ports/core2.md](ports/core2.md) L63 it should be its own PR that updates both sides.
4. **Interim:** if anything credential-bearing is ever stored on the device, WiFi password included, do not take tokens through the open `ClawdIO-Setup` AP.

## Open questions

- **Setup-token outside Claude Code:** does a `claude setup-token` token work for direct `/v1/messages` calls outside Claude Code? Would Anthropic consider a personal desk gadget polling with it "explicitly permit[ted]"? Only Anthropic can answer the second part (their [legal page](https://code.claude.com/docs/en/legal-and-compliance#authentication-and-credential-use) points to sales for permitted-auth questions).
- **Official usage endpoint:** will Anthropic document a usage endpoint or header for subscription windows? None is documented as of 2026-12-12. Community write-ups describe an OAuth "usage" endpoint used by Claude Code's `/usage` command; that is **unverified**, so it is not relied on here.
- **Hook schemas:** do any per-event hook schemas, such as `Stop` or `Notification`, carry usage or quota fields? The hooks page was only partly read (the common fields have none).
- **Status-line behaviour:** status-line refresh while idle (`refreshInterval`), and behaviour with several parallel Claude Code sessions and with two `CLAUDE_CONFIG_DIR` accounts, have not been tested.
- **Chip revision:** the test unit's ESP32 revision (v3.0+ is needed for Secure Boot v2 and the fault-injection hardening) is not in the boot log. Check with `esptool.py chip_id` or the first ROM boot lines.
- **TLS on the pinned core:** whether the pinned Arduino-ESP32 core lets `WiFiClientSecure` use the certificate bundle and put mbedTLS buffers in PSRAM. This matters only if Option A or B is ever pursued.
- **Firmware HTTP server headroom:** whether an always-on HTTP server task fits the remaining internal heap alongside the display buffers (about 97.5 KB free today).
