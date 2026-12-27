# Player Logs

The PS5 build uses the [Player Logs dashboard](https://logs.callmebrado.xyz/) and the same ingest and screenshot formats as Double Dash. Hold the touchpad for one second, then press L1 to open **System**. This tab also shows the latest delivery result.

**Send anonymous logs** covers everything below. It is **on by default** for a fresh install.

| While it is on | Sent to the maintainer |
| --- | --- |
| Performance reports | Boot status, game FPS, render height, connected pad count, DOL entry address, elapsed seconds, title key, version, platform, console model, system software version and random installation/session IDs |
| Game screenshots | A 480×270 image of the rendered game. Text and names drawn by the game can appear |

Turning it off stops both and cancels pending work. Data already in transit may have reached the server. The game does not expose a remote capture command or Live View.

Earlier builds had a separate **Share game screenshots** setting that started off. Its saved `game_screenshots` value is ignored, so an installation with logs on starts sending screenshots after updating.

## Data and timing

- The first report is due five seconds after reporting starts. Later reports default to every 60 seconds. The dashboard can change that interval to 5–900 seconds.
- The first screenshot is due after ten seconds and a successful report. The default interval is 300 seconds. A dashboard value of zero suppresses screenshots. Values from 15 to 3,600 seconds adjust the interval. The server cannot turn reporting on.
- The renderer samples the game texture before compositing the port UI. It skips setup, the settings menu, error screens and [Online Play](../online/README.md). Each readback expires after two seconds. One worker handles network I/O and sends the top-down RGB24 image. The collector stores a PNG.
- The console model is the part number of the processor, which tells a PS5, PS5 Slim and PS5 Pro apart. Every console of the same model and firmware sends the same values. A value the console does not provide is sent empty.
- The report contains one line generated from the performance fields. It excludes arbitrary log files, save contents, PS5 account names, hardware serial numbers, audio and system UI. The network endpoint can see the source IP. The stable installation ID lets the dashboard link reports from this installation.
- The PS5 client uses verified HTTPS to `logs.callmebrado.xyz`. It posts to `/api/v1/ingest` and `/api/v1/screenshot`. Redirects are ignored. The PS5 runtime uses Cloudflare DNS to resolve the host.

## Storage and controls

`/data/gcf-<lowercase-title-id>/` holds the settings and two reporting files. These apply to the title installation across local users. Memory cards remain separate for each local PS5 user.

- `port-settings.ini` stores `anonymous_logs`. Set it to `0` before launch to keep reporting off. An existing file without that key leaves reporting off. An invalid value fails closed.
- `report-id.bin` holds the random 128-bit installation ID, which stays the same across relaunches, updates and changes to the reporting switch. Removing this file with the title closed starts a new history. A malformed identity stops delivery until repaired. The second half of the file is an unused random value kept for compatibility.
- Every launch creates a new session ID in memory, so earlier sessions keep their own status, logs and screenshots on the dashboard. Switching reports off and on during a launch continues its session. Earlier builds reused one session, so each launch replaced the last.
- `delivery.log` shows the last attempt. `Report HTTPS 200` or `Screenshot HTTPS 200` confirms acceptance. A zero status indicates transport failure. If the server returns 400, check the project key against the allowlist.

## New games

`python -B build.py init` writes a unique `report_project` into `games/<slug>/game.toml`. Keep that key stable across updates. Use 1–40 lowercase letters, digits or hyphens and begin with a letter or digit. Profiles without the field use the lowercase title ID followed by `-ps5`. `python -B build.py doctor` prints the key for each title.

Add the new key to the collector's comma-separated `PROJECTS` allowlist alongside the existing entries and recreate only the logging service with its existing data volume. Pulse uses `pulse-ps5`. A local build does not administer Docker or register a project automatically.

## Local verification

Run `sh tests/check.sh` from the framework root in Linux or WSL. The suite checks the worker, saved choices, capture orientation and cancellation, and certificate validation. An integration test boots Pulse with the debug HUD on and routes its report and screenshot to a local mock. Test identities and frames stay under `build/`. The ordinary host builds have no reporting transport and the automated checks never post to Player Logs.
