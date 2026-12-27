# Melee Online Play

## Playing a match

Press Options on the title screen. The Online Play prompt and Triangle
shortcut are available only on the top-level Main Menu. The count shows
connected online profiles, including fighters already playing.
Choose 1v1 or 2v2 with the D-pad or left stick.

| Button | Action |
| --- | --- |
| Cross | Find a public match in the selected mode |
| Square | Host a private room and get a six-digit code |
| Triangle | Enter a code in the same mode as the host |
| Circle | Back out of selection or leave the room |

Use the D-pad to change a digit and Cross to enter it. Square deletes a digit.
Pick a fighter with the D-pad or left stick and confirm with Cross. Hold a
direction to scroll. On Zelda's portrait, press Square to switch between
Zelda and Sheik. They share a portrait. Check the nameplate and stock icons
to see the selected form. The last fighter is remembered for each console
profile. Each console supplies one fighter.
In doubles, P1 and P3 play red and P2 and P4 play blue. Square changes teams
while the other team has space.

Use the D-pad to highlight a stage and Cross to cast or change a vote.
A stock icon shows each vote. A gold label marks your own vote even after
you move the cursor. The server draws four choices from Battlefield,
Final Destination, Fountain of Dreams, Pokémon Stadium, Dream Land and
Yoshi's Story. Once the room fills, voting ends after 12 seconds or as soon as
everyone votes. The highest vote count wins. Ties are random.

Each fighter starts with three stocks. Items are off. At the 18,000-update
limit (about five minutes including entry), remaining team stocks decide
the winner. Lower combined damage on surviving fighters breaks a stock
tie. If that is equal as well, or both sides lose their final stock on
the same update, the fight continues in Melee's Sudden Death scene.

Eligible fighters start on the same stage with one stock and 300% damage.
Players eliminated before the tie keep watching from their original seats.
All consoles load the new round before play resumes. Another tie repeats
Sudden Death with the remaining contenders. The server saves a single
match result and awards XP once, after the winner is decided. Historical
draws remain in My Stats.

Hold Options for 1.5 seconds to leave during play.
Leaving during a live match after 180 updates normally forfeits the match
for the team. Disconnects before then cancel the match. If results are
already being checked, a missing result cancels the match.

For a normal win, the original VS ending and victory animation play locally.
The relay confirms the result and records XP once. Online names, levels,
records and your XP gain appear in the side margins after the pose. This
sequence skips offline statistics, challenger events and card-save prompts.

After about 11 seconds the relay returns the group to stage voting, with
no confirm button required. Public and private rooms keep their seats,
teams and fighter choices. Private codes stay the same. Circle leaves the
room once voting resumes. Public matchmaking can fill vacant public seats.

A forfeit uses the online summary for eight seconds. The summary
also covers a missing or conflicting native winner when the server has
confirmed an outcome. Conflicting client scores cancel the match.

## Menu artwork and controls

The online screens use PlayStation input symbols. The port reads fighter
portraits, character tiles, stock icons and stage thumbnails directly
from the installed GALE01 revision 2 disc. No separate art pack is needed.
If present, [local stage renders](../games/melee/README.md#local-stage-previews)
replace the disc thumbnails for both online and offline selection. Without
a cache the menu displays the original disc thumbnails. Text labels remain
available even if the artwork cannot be loaded.

Opening an online page pauses the underlying game and hides its FPS and
debug overlays. They resume during fights. The player and team indicator
disappears after the opening seconds. Hold Options to bring up the exit
progress bar and release it early to stay in the match.

## Records and identity

My Stats shows wins, losses, W/L, KOs, falls, singles, doubles, draws,
forfeits, XP and level. A recorded match awards 10 XP plus 20 for a win
and 2 per opponent KO for up to six KOs. The player who forfeits receives
no XP. If someone forfeits, only rounds already confirmed by all clients
contribute to KO and fall totals. Each 100 XP adds a level. Both public and
private games count.

Opening Online Play connects to `wss://melee.callmebrado.xyz/match`.
The client sends a random 32-byte credential and the local PS5 user name.
Room members see that name, the selected fighter, vote, level and record.
The relay receives inputs, periodic gameplay checks and results. Its
SQLite database stores a hash of the credential, player totals and match
summaries. The player table omits display names and console user IDs.
Online Play works with diagnostic reporting disabled. The port suppresses
diagnostic screenshots during Online Play.

The key and fighter preference are in
`/data/gcf-ppsa98994/profiles/<local-user>/arena.key` and `fighter.ini`.
Keep the key private and preserve it during updates. Deleting it loses
access to that profile's online record. PSN sign-in on a different console
does not recover the key. Online results are separate from offline saves.

## Network behavior and test coverage

Clients and the relay must use protocol 2. Older builds receive an
update prompt because they cannot exchange tiebreak inputs. Existing
profiles use the same credentials and retain their records.

Each console runs the match locally. The server relays one ordered set of
inputs per game update, with five updates of input delay (about 83 ms).
A slow peer can stall play. Rollback and mid-match reconnection are not
implemented. Rendering at 120 Hz adds interpolated images while the input
and gameplay clock remains about 60 Hz. The relay cancels mismatched
gameplay checks or conflicting results. It does not simulate the game or
independently validate a whole match. Treat the records as casual play.

One PS5 at 3840×2160 and three independent host copies of GALE01 revision 2 completed
scripted doubles matches through the public endpoint. With shortened
regulation in private test rooms, both singles and doubles reached the
native 300% tiebreak, played the victory sequence and returned to voting. The PS5 also
completed singles and a private rematch, and its test profile persisted
through a relay restart. Two host clients verified KO credit. Four physical
consoles, unrestricted human play, distant networks, and every fighter and
stage combination still need testing.

For local checks, run `python -B online/test_server.py` with the aiohttp
version from the Dockerfile. Run `sh tests/check_melee.sh` in a configured
Linux or WSL checkout. The client test uses a fake transport and isolated
profile. Neither test requires the deployed service.

## Running the relay

Use one instance. Rooms live in memory and the named `records` volume
keeps `/data/arena.sqlite3` across replacements. Back up SQLite with its
backup API or stop the service before copying the volume. Restarting
interrupts active rooms. Keep the volume when updating.

From this directory run `docker compose up -d --build`. By default the
published port is `127.0.0.1:31944`. Set `MELEE_BIND` to the private host
address accessible to Nginx Proxy Manager when running the proxy separately.
Forward HTTP to that address on port 31944 with WebSocket support enabled
and a valid public TLS certificate. Check `/healthz` for an HTTP 200 with
`ok`. A complete connection test also needs the WebSocket upgrade at
`/match`. The client hostname is set in `src/arena/socket.inc`.
