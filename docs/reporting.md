# Player Logs

The PS5 build uses the [Player Logs dashboard](https://logs.callmebrado.xyz/) and the same ingest and screenshot formats as Double Dash. Hold the touchpad for one second, then press L1 to open **System**. This tab also shows the latest delivery result.

**Send anonymous logs** covers everything below. It is **on by default** for a fresh install.

| While it is on | Sent to the maintainer |
| --- | --- |
| Performance reports | Boot status, game FPS, render height, connected pad count, DOL entry address, elapsed seconds, title key, version, platform, console model, system software version and random installation/session IDs |
| Problems | Where the player is, such as a stage, how often the game was slow or froze, and errors from the port |
| Game screenshots | A 480×270 image of the rendered game. Text and names drawn by the game can appear |
| Live View | Live pictures of the game, only while the maintainer is watching this session |

Turning it off stops everything and cancels pending work. Data already in transit may have reached the server.

Earlier builds had a separate **Share game screenshots** setting that started off. Its saved `game_screenshots` value is ignored, so an installation with logs on starts sending screenshots after updating.

## Live View

While the maintainer watches a session on the dashboard, the game also sends live pictures of itself. Nothing on the console shows that someone is watching.

- Live View follows **Send anonymous logs**, so switching that off stops it at once. It is also off for each project on the dashboard until the maintainer ticks **Game reporting > Live view**.
- The game asks `/api/v1/poll` every five seconds whether someone is watching, with the project key and the two random IDs. The answer can also carry a message. If the server has no such address, it asks every 30 seconds.
- While someone is watching, it posts JPEG pictures to `/api/v1/live`: 1280×720 at five, ten or fifteen a second as the maintainer picks, or 480×270 once a second in the light mode. Status reports follow every three seconds.
- The first answer without a viewer ends it. The server keeps saying yes for 20 seconds after the maintainer leaves. If the server stops answering, the game stops after 20 seconds.
- Pictures show the game only, as screenshots do: setup, the settings menu, error screens and Online Play send nothing. The collector keeps the newest picture in memory and never saves it.
- The GPU scales each picture and the copy never waits. The network worker compresses it and sends it over one HTTPS connection while the next one is read. A slow connection lowers the rate, not the speed of the game.

## Notifications and updates

Both use the same server, so they work only while **Send anonymous logs** is on.

- **Notifications** shows messages sent from the dashboard's **Notices** card, including its reminder to players on an older version. Each message covers the top of the screen for eight seconds, once per launch. It arrives with the next report or Live View check. The setting is on by default, and a message received while it is off appears if it is switched on again during that launch. Screenshots never contain the message. During [Online Play](../online/README.md) messages wait until you leave it.
- **Updates** shows whether a newer version is out and its release notes. The game checks 20 seconds after reporting starts and then every 30 minutes, or after two minutes if a check fails. Opening the page or pressing Cross on it checks right away, at most once every ten seconds. The check sends only the project key and the version. The game never downloads or installs anything.

## Problems and crashes

`src/reports/diagnostics.h` decides what counts as a problem. The dashboard shows the counts for each session, under **Problems** and **Flagged runs**, and each event is also a line starting with `[Alert]` in that session's log.

| Flag | When |
| --- | --- |
| Low FPS | Under 75% of the target for five seconds. The target is 60 during a match. Menus and loading are not judged |
| Freeze | No new game frame for ten seconds. Rest mode and the port's own setup pages do not count |
| Error | The port could not start the game, or the runtime recorded a fatal error |

- A new problem is reported right away, at most once every 15 seconds. Everything else waits for the regular report.
- When the runtime stops the game with a fatal error, it first saves the last report, with that error, in `crash-report.pending`. The next start sends it. Closing the game normally or turning **Send anonymous logs** off deletes it.
- A crash of the process itself, a hang of the display thread, a hard freeze of the console or a power cut leaves no report.

## Data and timing

- The first report is due five seconds after reporting starts. Later reports default to every 60 seconds. The dashboard can change that interval to 5–900 seconds.
- The first screenshot is due after ten seconds and a successful report. The default interval is 300 seconds. A dashboard value of zero suppresses screenshots. Values from 15 to 3,600 seconds adjust the interval. The server cannot turn reporting on.
- The renderer samples the game texture before compositing the port UI. It skips setup, the settings menu, error screens and [Online Play](../online/README.md). Each readback expires after two seconds. One worker handles network I/O and sends the top-down RGB24 image. The collector stores a PNG.
- The console model is the part number of the processor, which tells a PS5, PS5 Slim and PS5 Pro apart. Every console of the same model and firmware sends the same values. A value the console does not provide is sent empty.
- The report's log contains one line generated from the performance fields and the `[Alert]` lines. It excludes arbitrary log files, save contents, PS5 account names, hardware serial numbers, audio and system UI. The network endpoint can see the source IP. The stable installation ID lets the dashboard link reports from this installation.
- The PS5 client uses verified HTTPS to `logs.callmebrado.xyz`. It posts to `/api/v1/ingest`, `/api/v1/screenshot`, `/api/v1/poll`, `/api/v1/live` and `/api/v1/release`. Redirects are ignored. The PS5 runtime uses Cloudflare DNS to resolve the host.

## Storage and controls

`/data/gcf-<lowercase-title-id>/` holds the settings and the reporting files. These apply to the title installation across local users. Memory cards remain separate for each local PS5 user.

- `port-settings.ini` stores `anonymous_logs`. Set it to `0` before launch to keep reporting off. An existing file without that key leaves reporting off. An invalid value fails closed. The same file stores `notifications`, which stays on when missing.
- `report-id.bin` holds the random 128-bit installation ID, which stays the same across relaunches, updates and changes to the reporting switch. Removing this file with the title closed starts a new history. A malformed identity stops delivery until repaired. The second half of the file is an unused random value kept for compatibility.
- Every launch creates a new session ID in memory, so earlier sessions keep their own status, logs and screenshots on the dashboard. Switching reports off and on during a launch continues its session. Earlier builds reused one session, so each launch replaced the last.
- `crash-report.pending` holds the report of a run that ended with a fatal error, until the next start sends it.
- `delivery.log` shows the last attempt. `Report HTTPS 200` or `Screenshot HTTPS 200` confirms acceptance. A zero status indicates transport failure. If the server returns 400, check the project key against the allowlist.

## New games

To show where the player is and judge the frame rate, define this in `games/<slug>/src`. `guest.h` describes it. It runs on the display thread, so read fixed addresses only or publish the values from a hook on the game's own thread. Use fixed names, never text the player typed.

```cpp
#include "guest.h"
unsigned guest_context(char *stage, size_t size);  // returns the target FPS, or 0
```

`python -B build.py init` writes a unique `report_project` into `games/<slug>/game.toml`. Keep that key stable across updates. Use 1–40 lowercase letters, digits or hyphens and begin with a letter or digit. Profiles without the field use the lowercase title ID followed by `-ps5`. `python -B build.py doctor` prints the key for each title.

Add the new key to the collector's comma-separated `PROJECTS` allowlist alongside the existing entries and recreate only the logging service with its existing data volume. Pulse uses `pulse-ps5`. A local build does not administer Docker or register a project automatically.

For the update check, publish releases on GitHub with tags such as `v1.0.2` that match the profile's `version`. Then add the title to the collector's comma-separated `GITHUB_REPOS` setting as `<project key>=<owner>/<repository>` and recreate the service in the same way. The collector reads the newest release without signing in, so the repository must be public. Until then the page says **No release yet**.

## Local verification

Run `sh tests/check.sh` from the framework root in Linux or WSL. The suite checks the worker, Live View, notices, update answers, saved choices, capture orientation and cancellation, and certificate validation. An integration test boots Pulse with the debug HUD on and routes its report, screenshot and live pictures to a local mock. Test identities and frames stay under `build/`. The ordinary host builds have no reporting transport and the automated checks never post to Player Logs.
