# TODO

Ideas and planned work for smm2-dx. This is where they live: GitHub issues are for bugs and requests from other people. When an item is done, it is described in
`CHANGELOG.md` and stays here: marked ✅ in the contents and moved to the Done section at the end, with the release that finished it. Every item has an ID (`dx-01`...). A new item
gets the next number, and a number is never used twice, so `CHANGELOG.md` and commit messages can cite one (`dx-13`). The items keep the text they were first written with (a long one
that is done may be cut to a summary).

## Contents

💡 idea · 🟡 in progress (part of it shipped) · ⏸️ on hold · ✅ done

- 💡 dx-01 Make OCW course loading reliable and responsive on Windows
- 🟡 dx-02 Add a searchable personal course library with favorites and a play-later list
- 💡 dx-03 Add adjustable editor UI scaling and a compact layout on Windows
- 💡 dx-04 Allow independent controller confirm/cancel preferences for menus
- 💡 dx-05 Organize downloaded OCW courses into offline playlists
- 💡 dx-06 Get Nearby Play (local wireless play) working
- 💡 dx-07 Achievements in the menu, earned from clears and other stats
- 💡 dx-08 OCW community challenges, rankings, and tournaments
- 💡 dx-09 Nextendo Network online support
- 💡 dx-10 Stream mode: play random viewer-submitted playlists
- 💡 dx-11 Fast retry: skip the death animation and restart at once
- 🟡 dx-12 Custom HUD: death counter, input display, timer and other stats in a level
- ✅ dx-13 No-Skip Endless Mode
- 💡 dx-14 In-Game Updating
- 💡 dx-15 Record course plays and replay them with the same inputs
- 💡 dx-16 Automatically back up saves and restore an earlier backup
- 🟡 dx-17 Test controllers and adjust stick dead zones
- 💡 dx-18 Race a ghost of your personal best
- 💡 dx-19 Support controller rumble with adjustable intensity
- 💡 dx-20 Capture screenshots with course details
- 💡 dx-21 Add controller ordering and independent bindings for players 1–4
- 💡 dx-22 Handle controller reconnection and optional remembered player order
- ✅ dx-23 Add a frame-time graph and copyable performance report
- 💡 dx-24 Save and switch named mod profiles
- 💡 dx-25 Save course-search presets and exclude courses from roulette
- 💡 dx-26 IME composition and non-ASCII input in text prompts and the on-screen keyboard
- 🟡 dx-27 Auto translate
- 💡 dx-28 On-screen controller button view (input display)
- 💡 dx-29 Colour swap characters
- ⏸️ dx-30 Restart from the checkpoint once acquired
- ⏸️ dx-31 Draw the terrain across the whole width of an ultrawide window
- ⏸️ dx-32 Handheld mode for the Course Maker, for editing with mouse and keyboard
- ⏸️ dx-33 Frame interpolation for smoother motion on high refresh rate displays
- ⏸️ dx-34 GPU timings and shader-preparation status in the performance report
- 💡 dx-35 Show OpenCourse World's custom tag names
- 💡 dx-36 Place story mode parts and set its clear conditions in the Course Maker
- 💡 dx-37 Build over the spawn point
- 💡 dx-38 Show part descriptions when the mouse is over them in the Course Maker
- 💡 dx-39 Frame skipping for slow PCs
- 💡 dx-40 Lower the 3D resolution without lowering the 2D
- 💡 dx-41 Draw on a render thread for more frame rate
- 💡 dx-42 Choose which courses the benchmark plays
- 🟡 dx-43 Bring over upstream's Windows fixes
- 💡 dx-44 No freeze on player death

## Ideas

### dx-01 Make OCW course loading reliable and responsive on Windows

*Labels: ocw, performance, roadmap. Opened 2026-11-09.*

#### Goal

Make starting, clearing, and skipping courses feel responsive when playing through OpenCourse World on Windows.

#### Priority and scope

Roadmap priority: **1 of 5**. Target Super Mario Maker 2 v3.0.3, Windows, and OpenCourse World only.

#### Background

Upstream issue [smm2recomp/smm2recomp#61](https://github.com/smm2recomp/smm2recomp/issues/61) reports long waits between courses. Its discussion describes preloading shipped in v0.7.0 and an OCW-specific reserve-course implementation in v0.7.1. Start by checking which changes this fork already includes and measuring their behavior on Windows; this is not a request to implement preloading again without verification.

#### Proposed work

- Measure first-course loading, clears, immediate skips, and skips after playing long enough for preloading to finish.
- Verify that the OCW reserve/preload path is used and identify any remaining avoidable waits.
- Show useful loading progress or status when a wait is unavoidable.
- Offer a clear recovery or retry path after a download or connection failure.
- Ensure prefetching does not record an unplayed course as played or change run, skip, or clear accounting.

#### Acceptance criteria

- [ ] Record the upstream implementation present in the fork and baseline Windows/OCW measurements.
- [ ] A successfully prefetched course is reused on clear or skip rather than downloaded again.
- [ ] The first course and an unfinished prefetch show a responsive loading state.
- [ ] A failed download or interrupted connection can be recovered from without restarting the application.
- [ ] OCW play history and challenge accounting reflect only the courses actually started and the actions actually taken.
- [ ] Document before/after loading measurements and remaining service-dependent limits.

#### Note, 2026-11-21

Progress on this in [v0.7.7 "Head Start"](https://github.com/sometimes-steve/smm2-dx/releases/tag/v0.7.7) (553b3c6). **This is a first slice, not the fix: the issue stays open.**

##### What I found (Windows, Endless Challenge on OpenCourse World)

- **The fork had no preloading.** The OCW mod only patches in the host and the handshake. The preloading described for upstream v0.7.0 / v0.7.1 did not come across, and I have not yet read upstream issue #61 to see what it did.
- **How a course reaches the game.** The game asks the server for its next course (DataStore method 79: the answer names the course's data id), makes two more calls, then opens a plain-HTTP connection and sends `GET /level_data/<id>`. The answer is a chunked response of about 377 KB. A clear also sends `POST /post_replay/<id>` (about 10 KB, ~0.3 s).
- **Round trips are about 125 to 160 ms each** (the server is in AWS us-west). The WebSocket exchanges for one course take roughly 1.3 to 2.4 s in total, one round trip after another.
- **Downloads:** the first run showed 0.9 to 3 s per course, with two outliers of 11 and 19 s. I did not see those outliers again.
- **Each course start has a fixed hitch of about 650 ms** on the game thread (tens of millions of game function calls, the game's own course start). It is the same at `-O1` and `-O2` (medians 654 vs 656 ms), so it is not the compiler. It is not network and not file reads.
- **The game already keeps a reserve course:** on repeated skips about every second one needs no network at all.

##### What v0.7.7 does

- The course id is read from the server's answer to method 79 and the course is **downloaded in the background right away**, then handed to the game when it asks for it (even while it is still arriving). A loopback proxy for the game's OCW port-80 connections does the handing over; everything else passes through untouched.
- The game's own NEX calls are unchanged, so play history and challenge counts are not touched by this. (I have not checked this against the server side.)
- If an early download fails, stalls or looks wrong, the game's own request goes to the server as before. `RECOMP_OCW_PREFETCH=0` turns it off.
- The log now has `[net]` timing lines and `[ocw-http]` lines (request line and header *names* only; no header values).
- Tests: `recomp/tools/test_ocw_proxy.py` (23 tests: slow and chunked servers, failures, cut-off downloads, the stream reader).

##### Measured result

Five skips in a row on the Expert run, with early downloads off and on (times include the 2.5 s Minus hold, press to next intro card):

| | seconds | median |
|---|---|---|
| off | 7.2, 13.0, 12.3, 6.7, 6.7 | 7.2 |
| on | 7.8, 11.3, 6.8, 11.9, 6.6 | 7.8 |

The skips that needed the network took about 1 s less with it on (12.3 and 13.0 s against 11.3 and 11.9 s); the ones that did not are the same. That is a small sample, so treat it as "about a second", not more. In a slow skip the next course's request starts about 1.5 s after the press and its download is done by about 3.5 s, but the intro card only appears about 11 s after the press: **roughly 8 s of the wait is the game's own local work, not the network.**

##### Against the acceptance criteria

- [ ] Record the upstream implementation and baseline measurements: baselines above; upstream not yet read.
- [x] A successfully prefetched course is reused rather than downloaded again (for the course the game asks for; the server is asked once).
- [ ] The first course and an unfinished prefetch show a responsive loading state: **not done**.
- [ ] A failed or interrupted download can be recovered from: only the fallback to the game's own request; no retry or hedging.
- [ ] OCW history and challenge accounting: unchanged by design, **not verified** server-side.
- [ ] Before/after measurements and limits documented: this comment, small samples.

##### Still to do

1. A loading indicator driven by the download's progress.
2. Retry or a second request when a download stalls (the 11 to 19 s outliers).
3. Look at the roughly 8 s of local time in a skip, which is most of what a player waits for.
4. Read upstream #61.

### dx-02 Add a searchable personal course library with favorites and a play-later list

*Labels: ocw, menu-ui, roadmap. Opened 2026-11-09.*

#### Goal

Make it easy to find and revisit courses downloaded from OpenCourse World, with a useful local search experience.

#### Priority and scope

Roadmap priority: **2 of 5**. Target Super Mario Maker 2 v3.0.3, Windows, and OpenCourse World only.

#### Background

Inspired by [smm2recomp/smm2recomp#43](https://github.com/smm2recomp/smm2recomp/issues/43), which requests keyword search to find courses such as troll levels. The upstream discussion says the original Course World and TGRCode do not provide word search; it does not establish what OCW currently supports.

Start with locally stored course metadata. Do not present local results as a search of the entire OCW catalog.

#### Note, 2026-12-29

Word search over the whole OCW list is in the Search tab since 0.9.4 "Word Search": Course Name, Description and Maker, with a count of matches, a list of them and a random pick. OCW's course list
carries these, so `ocw-courses.bin` now keeps them (and the courses' other numbers). What is left here is the personal library itself: favorites,
play later and personal tags. The line above about the entire catalog predates this.

#### Proposed work

- Index downloaded course titles, available descriptions, creator names, and course IDs.
- Support text search and filters for available metadata such as game style and difficulty.
- Add persistent favorites and a play-later list.
- Allow optional personal tags such as troll, kaizo, and puzzle, clearly distinguished from server-provided tags.
- Assess OCW search capabilities separately; add online search only through supported service behavior.

#### Acceptance criteria

- [ ] Search works offline over downloaded course metadata and clearly identifies its scope.
- [ ] Results retain course IDs and creator attribution and can launch an available local course.
- [ ] Missing optional metadata does not prevent a course from being listed or played.
- [ ] Favorites, play-later entries, and personal tags survive an application restart.
- [ ] Filters work together with text search.
- [ ] Any online search integration documents supported OCW capabilities and handles service failure gracefully.

#### Shared preferences with roulette search

Saved search presets and local roulette exclusions are tracked in #54. Reuse stable course IDs and preference storage where practical, while keeping downloaded-library search distinct from the existing OCW catalog roulette.

An excluded course must remain available for deliberate library search/play; exclusion is not deletion, a dislike or a played-state change. Decide explicitly whether any library control also excludes the course from roulette. Do not duplicate preset/exclusion management when the library is implemented.

### dx-03 Add adjustable editor UI scaling and a compact layout on Windows

*Labels: menu-ui, editor, roadmap. Opened 2026-11-09.*

#### Goal

Give Course Maker more usable workspace on Windows by allowing players to adjust the size of its interface.

#### Priority and scope

Roadmap priority: **3 of 5**. Target Super Mario Maker 2 v3.0.3 on Windows; preserve normal OCW-compatible course data.

#### Background

Inspired by the editor UI scaling request in [smm2recomp/smm2recomp#79](https://github.com/smm2recomp/smm2recomp/issues/79).

#### Proposed work

- Investigate scaling Course Maker controls independently of the course view and application resolution.
- Provide a small set of usable UI scale presets as the first version.
- Provide a compact toolbar/layout option where feasible.
- Persist the chosen setting and provide an easy reset to the default.
- Keep text legible and mouse hit targets aligned with rendered controls across supported window sizes and Windows display scaling settings.

#### Acceptance criteria

- [ ] Players can select the default scale and at least one smaller, usable editor UI preset.
- [ ] Smaller controls expose more usable editing space without unintentionally changing course zoom.
- [ ] Mouse hit testing and controller navigation remain correct.
- [ ] Controls and dialogs remain reachable at the smallest supported window size and representative Windows DPI settings.
- [ ] The setting survives restart and can be reset to the default.
- [ ] Courses saved with the feature retain standard SMM2 v3.0.3 data and require no special OCW handling.

### dx-04 Allow independent controller confirm/cancel preferences for menus

*Labels: menu-ui, controller, roadmap. Opened 2026-11-09.*

#### Goal

Let Windows players choose familiar menu confirm/cancel behavior without changing their gameplay button mappings.

#### Priority and scope

Roadmap priority: **4 of 5**. Target Super Mario Maker 2 v3.0.3 on Windows.

#### Background

Inspired by the menu A/B swap request in [smm2recomp/smm2recomp#84](https://github.com/smm2recomp/smm2recomp/issues/84).

#### Proposed work

- Add an independent preference for menu confirm/cancel behavior.
- Apply it consistently to the game menus and the fork's settings/overlay where supported.
- Keep displayed button prompts consistent with the active mapping.
- Persist the preference and offer an easy default reset.
- Define the menu/gameplay boundary carefully so Course Maker and test play retain their intended controls.

#### Acceptance criteria

- [ ] Players can swap menu confirm/cancel without changing jump, run, or other gameplay bindings.
- [ ] The preference behaves consistently in Course World, dialogs, and application settings.
- [ ] Relevant button prompts match the actual action.
- [ ] Course Maker and transitions into and out of test play do not receive unintended remapping.
- [ ] The preference survives restart, works after controller reconnection, and can be reset.

#### Controller-order integration and upstream findings

[Upstream PR #103's discussion](https://github.com/smm2recomp/smm2recomp/pull/103#issuecomment-6908210599) identifies two interacting layers: the player's gameplay bindings and a separate menu-only A/B swap. The upstream game menus and settings overlay apply these differently. Treat this as a reference scenario to check in SMM2-DX, not a confirmed fork regression.

- Derive menu behavior and displayed prompts from the same active controller/player. With keyboard-reserved player 1, the first controller may use player 2's bindings; do not read player 1 for prompts and player 2 for confirm/cancel.
- Make the menu preference's meaning explicit with custom bindings. A remapped A/B pair plus a menu swap must not produce behavior that contradicts the setting's description.
- Cover default bindings with the preference off/on and manually swapped bindings with the preference off/on. In each case, game menus and the settings overlay should agree on confirm/cancel and display matching prompts.
- Verify paused gameplay, Course World, dialogs, Course Maker editing, and transitions to test play. Preserve gameplay mappings.
- Consider Off/On/Auto as a follow-up option. Auto based on controller family is an upstream proposal, not an agreed requirement; define its interaction with custom bindings before adding it. Do not infer a player's preferred confirm button solely from game language.
- Reordering or reconnecting controllers must refresh both the selected bindings and prompts.

##### Additional acceptance criteria

- [ ] The four default/swapped-binding × menu-preference combinations have documented, consistent results.
- [ ] Prompts and actions use the same player when keyboard-only player 1 is enabled.
- [ ] Changing controller order updates confirm/cancel behavior and prompts together.
- [ ] The setting description accurately explains the result with custom bindings.

Related: #48 (Controller order screen), #49 (disconnect/reconnect and remembered order), #40 (controller testing).

### dx-05 Organize downloaded OCW courses into offline playlists

*Labels: ocw, roadmap. Opened 2026-11-09.*

#### Goal

Let players build named collections of downloaded OpenCourse World courses and play them without a network connection.

#### Priority and scope

Roadmap priority: **5 of 5**. Target Super Mario Maker 2 v3.0.3, Windows, and courses obtained through OpenCourse World. This is an extension of the personal course library idea, not a direct upstream feature request.

#### Proposed work

- Reuse the personal course library's metadata and stable course identifiers.
- Create, rename, reorder, and delete named playlists without deleting course files.
- Add downloaded courses to multiple playlists without duplicating their stored files.
- Launch available courses while offline and make missing local files clear.
- Preserve course IDs and creator attribution.
- Keep offline play distinct from confirmed online activity; do not imply OCW stats or records were submitted while disconnected.

#### Acceptance criteria

- [ ] Players can create and edit ordered playlists of downloaded courses.
- [ ] Playlists and their ordering survive restart.
- [ ] Available playlist courses can be launched with the network disconnected.
- [ ] Missing files have a useful status and do not prevent playing other available entries.
- [ ] Removing an entry or playlist does not delete the underlying course.
- [ ] Each entry retains its original course identity and creator attribution.
- [ ] The UI clearly distinguishes local offline activity from confirmed OCW activity.

#### Dependency

Build on the searchable personal course library and share its storage/indexing design. Exporting or sharing course packs is outside the initial scope.

### dx-06 Get Nearby Play (local wireless play) working

*Labels: none. Opened 2026-11-10.*

#### Problem

Network Play > **Nearby Play** (the game's local wireless play) opens, but it can never work: **Create a Room** does nothing useful and the room list always says "No rooms found."

#### Background

- On a Switch, Nearby Play uses the console's local wireless service (`ldn:u`, nn::ldn). `recomp/runtime/services/ldn.c` is a stub: it answers the service's calls so the game's local-play menus open, and then reports that no networks are ever found. Its header says the runtime has no radio.
- The game's online play (Course World, via OpenCourse World) is separate and already works through real sockets to OCW's host only. Nearby Play does not go through that.

#### To explore

- [ ] What the game asks `ldn:u` for when creating and searching for a room (the calls, the network and advertisement data it sets, what it expects back), so the stub can be replaced with something real.
- [ ] How two copies of the game could find each other and talk without a radio: over the local network (a LAN / UDP scheme, as other Switch emulators do for ldn), and whether two instances on one machine can be made to work for testing.
- [ ] How the game's own local-play code then moves its data (it sits on top of nn::ldn's sockets), and whether the runtime's socket layer can carry it.
- [ ] Scope: only the same kind of players (this app, on Windows), or something that also reaches a real console. Likely the first.
- [ ] Security: anything that opens a port or accepts connections from other machines on the network needs a clear off switch and must stay local, in the spirit of the "OpenCourse World's host only" rule for online play.

#### Notes

- Screenshot: Network Play > Nearby Play with "Create a Room" and "No rooms found." (the room list stays empty).
- Whether it should be a setting that is on or off by default is open. Off by default would keep the app from listening on the network unless asked.

### dx-07 Achievements in the menu, earned from clears and other stats

*Labels: ocw, menu-ui, roadmap. Opened 2026-11-10.*

#### Goal

Add an achievements page to the in-game menu: goals such as "clear 100 courses" or "first clear a course", unlocked by the stats a player builds up, with progress shown toward the ones not yet earned.

#### Priority and scope

Roadmap priority: to be set. Target Super Mario Maker 2 v3.0.3, Windows, with OpenCourse World. Logged for later; no work started.

#### Background

The Online tab's "Your Profile" already reads the player's totals from OpenCourse World's public maker API: courses played, courses cleared, attempts, lives lost, world records and first clears. Those are the obvious inputs. (The API has no playtime; see the playtime stats issue for tracking that locally.)

#### Proposed work

- A set of achievements defined in the app: a name, a short description, the stat it reads and its threshold, in tiers where it makes sense (10 / 100 / 1000 clears, ...).
- A page for them in the menu (its own tab, or a section of the Online tab), showing earned ones, progress toward the others, and when each was earned.
- An optional **Show achievements on Maker Profile** setting, so players can choose whether their earned achievements appear on their Maker Profile. Default to hidden until the player opts in; keep the achievements page available regardless.
- Evaluate them from the profile totals, and tell the player when one is earned (the menu already has a short notice for messages).
- Keep what was earned in a small local file in the data folder, so an earned achievement stays earned even if a total later goes down, and so it works without a network connection after being earned. Never sent anywhere, and left out of release zips like the other personal files.

#### Open questions

- Which stats and thresholds: clears, plays, world records and first clears are available now; anything more (streaks, no-death clears, clearing other makers' courses) needs more than the totals the API gives.
- Per maker code, so a second OpenCourse World account on the same install has its own?
- Where totals come from when offline: the last values seen, or earned ones only.
- Show achievements only in the menu, or also announce them while playing (the game itself is not changed, so this would be an overlay notice).

#### Acceptance criteria

- [ ] An achievements page in the menu lists earned and unearned achievements with progress.
- [ ] Players can choose to show or hide earned achievements on their Maker Profile, independently of the achievements page.
- [ ] Achievements unlock from the player's own stats, with no change to the game's files.
- [ ] A notice appears when one is earned, and it stays earned across restarts.
- [ ] Nothing is sent anywhere and nothing personal goes into release zips.

### dx-08 OCW community challenges, rankings, and tournaments

*Labels: ocw, menu-ui. Opened 2026-11-10.*

#### Idea
Add community challenges and competitions to the OpenCourseWorld (OCW) experience in SMM2-DX, giving players a way to participate in shared events and compare results.

#### Proposed features
- **Weekly and monthly challenges:** Rotating events featuring selected courses, themes, or objectives.
- **Challenge submissions and rankings:** Players can submit eligible course entries or completion results, with leaderboards for each challenge.
- **Community competitions and tournaments:** Organized events with defined rules, participation windows, and standings.

#### Possible workflow
1. Browse active and upcoming community challenges.
2. View the rules, eligible courses, and end date.
3. Join a challenge and submit a course or qualifying clear, depending on the event type.
4. See entries, results, and final rankings once the challenge ends.

#### Considerations
- Reuse OCW course and maker identities and existing clear statistics where available.
- Determine which features require OCW server/API support versus client-side SMM2-DX functionality.
- Prefer verifiable clear data over manual submissions when possible.
- Start with recurring challenges and leaderboards; tournament brackets can be a later enhancement.

This is a **feature idea**, not a claim that OCW already provides a dedicated challenges API.

### dx-09 Nextendo Network online support

*Labels: reverse-engineering. Opened 2026-11-10.*

#### Goal
Investigate and add **Nextendo Network online support** to SMM2-DX, allowing players to connect to Nextendo's community-run Super Mario Maker 2 services where technically feasible.

#### Background
Nextendo lists Super Mario Maker 2 v3.0.3 as **experimental / 70% supported**. Its website mentions Course World, uploads, world records, and comments; its compatibility wiki describes SMM2 as “in preparation” with matchmaking and presence untested. These are service-side claims, **not evidence of compatibility with SMM2-DX**.

References:
- https://nextendo.network/
- https://wiki.nextendo.network/games
- https://github.com/NextendoNetwork/super-mario-maker-2

#### Proposed work
- Investigate whether SMM2-DX can authenticate/connect to Nextendo without relying on a specific emulator fork.
- Determine how Nextendo's account, networking, and game-service protocols could be integrated with the recompilation.
- Assess supported features: Course World browsing, course uploads/downloads, likes/comments, world records, and (when supported) multiplayer matchmaking, co-op, versus, and friend rooms.
- Provide a clear way to select/configure an online provider if coexistence with OpenCourseWorld is possible; avoid silently replacing an existing provider.
- Handle login failures, service downtime, incompatible versions, and unsupported modes gracefully.
- Document setup requirements and limitations. Avoid bundling credentials, keys, or copyrighted system files.

#### Open questions
- Is direct SMM2-DX integration technically possible, or would Nextendo need changes/upstream cooperation?
- Which features can be tested in a recompilation environment, as opposed to Nextendo's supported emulator/console clients?
- Can players use OCW and Nextendo side by side, and what happens to profiles, course IDs, and statistics?

#### Acceptance criteria
- [ ] Feasibility and required integration points are documented.
- [ ] Supported Nextendo features can be used from SMM2-DX after user-configured authentication.
- [ ] Unsupported features are clearly identified, without breaking existing OCW functionality.
- [ ] Connection errors and unavailable services are handled cleanly.
- [ ] Setup and compatibility requirements are documented.

**Status:** Feature request / investigation; not yet confirmed feasible.

### dx-10 Stream mode: play random viewer-submitted playlists

*Labels: ocw, menu-ui. Opened 2026-11-10.*

#### Goal
A **stream mode** for streamers with an active audience: viewers submit playlists of OpenCourse World (OCW) courses, and the streamer's game picks levels from a random viewer's submitted playlist, one after another, as the stream goes on.

#### How this differs from #24
###24 is solo random play: one player rolls a random OCW course for themselves. This is for streams. The pool of levels comes from the audience rather than from OCW's whole catalogue. The streamer needs controls for running the session while live, and viewers need a way to take part.

#### Proposed experience
- A **Viewer Playlist** (stream) mode in the menu, which the streamer starts and stops.
- Viewers submit a playlist (a list of OCW course IDs, up to a size the streamer sets) through some channel, for example a chat command, a web form, or a shared file or link. The channel is to be decided.
- The streamer's game picks a random submission and plays through its levels. When it is finished, it picks another.
- Show the submitter's name on screen with each level, so the stream can credit them.
- Streamer controls:
  - skip level
  - skip playlist
  - reroll
  - pause the queue
  - ban a submission or a submitter
- Fairness options: don't pick the same submitter twice in a row, give everyone in the pool a turn before repeats, and cap submissions per viewer.
- Basic safety: ignore course IDs that are invalid or can't be found on OCW, and let the streamer filter by difficulty or tags.
- Level data is downloaded ahead of time, so the stream doesn't sit on a loading screen between levels.

#### Open questions
- How do viewers submit? A Twitch or YouTube chat integration is a lot of scope. A small local web page or a plain text/JSON file the streamer drops submissions into is much simpler. Pick the simplest option that works. Any chat integration should be optional and must not be a hard dependency.
- Can OCW already publish or share playlists by link? If so, viewers could submit those. If not, this feature needs its own playlist format, and it should build on the offline playlists from #7 rather than adding a second one.
- Is a submission the whole playlist (picked at random as a unit) or a single level (picked at random from all submitted levels)? This issue assumes the former. Worth confirming.
- What happens when the pool is empty? (Fall back to the streamer's own playlist, or wait for submissions.)

#### Acceptance criteria
- [ ] A stream mode that can be started and stopped from the menu.
- [ ] Viewers can submit playlists through at least one documented channel.
- [ ] The game picks a random submitted playlist and plays its levels, then moves on to another.
- [ ] The submitter's name is shown with each level.
- [ ] The streamer can skip, reroll, pause, and ban without leaving gameplay.
- [ ] Invalid, missing, or duplicate submissions are handled without interrupting play.
- [ ] Fairness settings are available (no back-to-back repeats, per-viewer cap).

**Status:** Feature proposal. First decide how viewers submit and whether OCW can share playlists. Related: #7 (offline playlists), #24 (solo random play).

### dx-11 Fast retry: skip the death animation and restart at once

*Labels: menu-ui. Opened 2026-11-11.*

#### Goal
A **Fast Retry** option: when you die, the game skips the death animation and the retry screen and puts you back in the level, playing, as fast as possible. Aimed at hard courses, kaizo and troll courses, and speedrun practice, where most of the time goes on waiting between attempts.

#### Proposed experience
- A **Fast Retry** setting in the menu (off by default). It needs no restart.
- With it on, dying skips the death animation (the fall, the music sting, the fade) and any retry prompt. The level restarts at once, from the start or from the checkpoint, as a normal retry would, and play begins as soon as the level is loaded, with no countdown or intro in between.
- The delay between dying and playing again is as short as the game can manage. The goal is under a second.
- It counts as a normal attempt and a normal life lost on OpenCourse World, the same as if the player had waited through the animation and retried by hand. Nothing is faked: a restart is a restart, and it must not let a clear be submitted that was not played.

#### Open questions
- What is the quickest restart the game allows? A normal retry reloads the course, and the death animation runs first. Can the animation be cut short by finishing its state early, or the level reset in place without reloading its data?
- Which deaths does it apply to: all of them (enemies, pits, time-outs), or only some?
- Should it also apply in Course World, Endless Challenge and multiplayer, or only in Course Practice and playlist play? Skipping a death there may change what counts as a life lost, or may not be allowed at all (multiplayer, where other players are waiting).
- Should the player still be able to turn the death animation back on for one death (for example, to watch a replay)? Probably not needed.

#### Acceptance criteria
- [ ] A Fast Retry setting in the menu.
- [ ] After dying, the death animation and retry screen are skipped and the player is back in the level, playing, in about a second or less.
- [ ] Attempts and lives lost still count on OpenCourse World as they would for a normal retry.
- [ ] It doesn't touch deaths or screens outside the cases it is meant for (no skipped game-over, no skipped results screen).

**Status:** Feature proposal. First find where the game runs the death sequence and the quickest way back into the level (see the open questions). Related: #24 (random play) and #7 (offline playlists), which both put the player into many courses in a row.

### dx-12 Custom HUD: death counter, input display, timer and other stats in a level

*Labels: menu-ui. Opened 2026-11-11.*

#### Status (2026-12-18): the death counter exists

Done: Extras > Show course deaths (a death counter in a level, kept per course on this device) and Show Endless skips, drawn on the row of the game's own score and timer (see CHANGELOG). Still to do: the input display, the timer, the attempt counter, the other stats, and the HUD page with positions, sizes and layout.

#### Goal
A **custom HUD**: an overlay drawn over the game while you are in a level, with the numbers a player or streamer wants on screen. A death counter, an input display and a timer to begin with, plus other stats that can be switched on one by one. Useful for hard courses, speedrun practice, and streams, where today the only options are a separate overlay program or reading the numbers off a recording.

#### Proposed elements
Each element can be turned on or off on its own, and moved and resized.
- **Death counter:** deaths in this level this session (and, if it can be kept, in total for this course).
- **Input display:** the controller or keyboard as it is pressed right now. Buttons and the stick or D-pad, as a small controller picture or a row of keys. Shows what the game actually received.
- **Timer:** time in the level for this attempt, with the best attempt shown beside it. Optional: split at the checkpoint and the goal.
- **Attempt counter:** attempts this session, and clears.
- **Other stats, each optional:** frame rate, coins and score so far, current character and game style (already read for the Stats tab), the course name and ID, and the session play time.

#### Proposed experience
- A **HUD** page in the menu with a master switch and one switch per element, plus layout options: position, size, opacity and colour.
- Drawn by the same overlay the menu uses, over the game, so it needs no change to the game's own rendering and is not part of the game's frame when it is captured with the window excluded. Decide whether it should appear in screen captures and streams (it should by default; that is the point).
- It is shown only while a level is being played. Hidden in menus, Course World and the title screen, and hidden while the menu is open.
- Position options include a layout that keeps clear of the game's own HUD (the timer, coins and lives) in each game style.

#### Open questions
- Where does the game keep the values (deaths, the level timer, the player's inputs)? The input display can read the runtime's own controller state; the rest needs to be found in the game's memory, the same way the character and game style were for the Stats tab.
- Is a death counter in the game itself reliable (the game may only count it for the clear screen), or should the runtime count deaths itself by watching for the death state?
- The timer: the game's own clock, or a wall-clock timer started when the level starts? For speedrun use it should follow the game's clock, so it stops while paused and does not count loading.
- Saved per course: keep death counts and best times per course ID on this device (like the Stats tab's files, on this device only, not shipped in releases)?
- Should the layout be saved as a file that can be shared, so a streamer can reuse it?

#### Acceptance criteria
- [ ] A HUD page in the menu with a master switch and a switch for each element.
- [ ] Death counter, input display and timer work in a level and reset sensibly between courses.
- [ ] Elements can be moved and resized, and the layout is remembered.
- [ ] The HUD shows only while a level is being played and never over the menus.
- [ ] Nothing it shows is made up: values come from the game or from what the runtime saw happen.
- [ ] No effect on frame rate worth measuring, and no change to how the game plays.

**Status:** Feature proposal. First find where the game keeps deaths, the level timer and the level state, and decide which elements go in a first version (death counter, input display and timer). Related: #25 (Stats tab; its character and game style readings are reused here) and #27 (fast retry, which makes a death counter and attempt counter more useful).

### dx-14 In-Game Updating

*Labels: build-helper, roadmap. Opened 2026-11-11.*

Update the game without leaving the app.

#### What we found (2026-12-30)

GitHub releases are enough: no server or new service is needed.

Already there:

- The app asks GitHub for the latest release and shows "New version available", which opens the download page (`runtime/ui/launcher.c`).
- Every release has the same asset, `smm2-dx-windows-x64.zip`, and GitHub publishes its SHA-256.
- The zip leaves out saves, settings, mods and game files (`tools/package_release.py`), so unpacking over an install keeps them.
- The game code carries the ID of the build that made it (`GAMELIB_ID`, `runtime/gamelib.h`), so an outdated one can be detected and recompiled.

To build:

1. Make the button "Update and restart", with download progress.
2. Download the zip, check its SHA-256 and unpack it into a temporary folder.
3. Close the app and let a Python script, run by the newly unpacked Python, swap the files and relaunch (Windows won't overwrite a running exe or DLL).
4. Keep the old files until the new version starts, so a failed swap can be rolled back.

To decide or watch:

- Each update downloads about 126 MB, mostly zig and Python, which rarely change. Accepting that is simpler than patch-style updates.
- Builds from source should keep the download-page link, or an update would replace them with the official build.
- RecompLauncher already brings new releases, and the check is off under it.
- Unpacking over an install leaves behind files a new version dropped. A file list in each release would let the updater delete them.
- The SHA-256 catches a broken download, not a compromised GitHub account. That would need signed releases.
- Suggested first step (not yet decided): offer it on the start screen only, where no course is running.

### dx-15 Record course plays and replay them with the same inputs

*Labels: menu-ui, controller, roadmap. Opened 2026-11-13.*

#### Idea

Record a course as you play it, then replay the same inputs in SMM2-DX. Useful for reviewing a difficult section, watching a successful clear again, and reproducing bugs from a real play session.

#### Proposed experience

- An opt-in **Record plays** setting, with recordings saved locally.
- One recording per course session, including deaths and retries in the same recording.
- A recordings list showing the course, date, duration, deaths and whether it was cleared.
- Select a recording to launch the course directly and watch the replay.
- Allow stopping a replay at any time. Recorded inputs control the player during playback.
- Explain what a recording contains before export, especially if it includes the course data. Keep game files and recordings out of the repository.

#### What makes a replay reliable

A video alone cannot reproduce a bug. The recording should capture the inputs the game actually received, including buttons and both sticks, together with the course version, game/build version, random state, and settings or mods that affect timing.

Implementation considerations:

- Apply inputs using the player's update count, so playback does not depend on wall-clock time or display refresh rate.
- Start the course from a reproducible initial state, including inputs held before its first update.
- Record deaths and restarts so a small difference in a death animation does not shift every later input. Any restart resynchronization should be reported when validating a replay.
- Handle pauses separately: replaying a pause button on a clock that stops while paused can stall playback.
- Record player position/state for an optional check that reports where playback diverges.

Fast Retry (#27) and Restart From Checkpoint (#29) would need explicit compatibility handling because they change the run's timing or starting state.

#### Possible scope

Start with single-player recordings of saved courses and normal-speed playback on Windows. Multiplayer, seeking to an arbitrary frame, and starting playback at a later checkpoint can be separate work; they need more state than an input log alone provides.

A later developer tool could replay a recording against another build and compare player position/state, helping catch regressions. A headless runner could be evaluated separately if useful for automated checks on Windows.

#### Acceptance criteria

- [ ] Recording can be enabled and disabled from the menu.
- [ ] A saved course can be recorded and replayed from its beginning on Windows.
- [ ] Buttons, sticks, initial random state and relevant settings are captured.
- [ ] Deaths, retries, checkpoints and pauses are tested without shifting later inputs.
- [ ] Incompatible or incomplete recordings produce a clear explanation.
- [ ] Playback can be stopped and is kept separate from normal online progression and record submission.
- [ ] Recordings remain local unless the player explicitly exports them.

**Status:** Feature idea. First assess recording and direct course launch in the current runtime, then prove a recorded course replays consistently on Windows.

Related: #28 (input display and attempt/death stats), #27 (Fast Retry), #29 (Restart From Checkpoint).

### dx-16 Automatically back up saves and restore an earlier backup

*Labels: menu-ui, build-helper, editor, roadmap. Opened 2026-11-13.*

#### Goal

Protect player progress and saved Course Maker work with automatic local backups and a clear way to restore an earlier version.

#### Proposed experience

- Enable automatic backups with a configurable retention limit.
- Create rotating backups after a completed save and before an application update replaces files.
- List backups in the launcher with their date, app version, and a brief description of what is included.
- Restore a selected backup only while the game is closed, with confirmation and a backup of the current state first.
- Show the backup location and allow opening it in Explorer.

#### Implementation considerations

First identify the complete set of files needed for a consistent game save. Copy only after writes have completed, or while the game is closed; copying during a save can produce an unusable backup.

Keep backup storage outside directories replaced during updates. Do not back up generated game code, build caches, game dumps, keys, or OCW credentials as part of a save backup. Clearly distinguish game progress from optional local app data such as statistics and settings.

Write each backup to a temporary location and mark it complete only after validation. Disk-full or permission failures must leave the current save and older valid backups intact. Retention should remove only completed backups managed by this feature.

A restore affects local files only; it cannot roll back OCW account activity or server-side records.

#### Acceptance criteria

- [ ] Automatic backups preserve a consistent set of save files, including saved Course Maker courses.
- [ ] Backup frequency and retention have sensible defaults and can be configured.
- [ ] The launcher lists completed backups and explains their contents.
- [ ] Restoring is blocked while the game is running and requires confirmation.
- [ ] The current save is backed up successfully before it is replaced.
- [ ] Incomplete or invalid backups cannot be restored.
- [ ] Failed backups/restores leave recoverable data intact and show a useful error.
- [ ] Backups survive app updates and are excluded from release archives.

Related: #36 (in-game updating).

**Status:** Feature proposal. First establish the save-file layout and a reliable point at which to capture a consistent backup.
#### Follow-up investigation: recovery of unsaved Course Maker edits

Evaluate whether the current unsaved editor draft can be captured safely at a known game save boundary and offered for recovery after a crash.

This is distinct from copying completed save files: ordinary backups cannot recover edits the game never wrote. First establish whether SMM2 v3.0.3 exposes a safe serialization path for the active draft. Do not assume copying live process memory or forcing a save is sufficient.

If feasible, use a separate recovery slot, preserve the player's normal saved course, show the recovered draft's identity/time and ask before restoring it. Recovery must not publish/upload a course or imply that its clear check remains valid. If safe draft capture is not established, document that limit and complete the saved-file backup scope independently.

### dx-17 Test controllers and adjust stick dead zones

*Labels: menu-ui, controller, roadmap, enhancement. Opened 2026-11-13.*

#### Status (2026-12-31): dead zones shipped in 0.9.6

Done: a dead zone for each stick under Settings > Controls (one pair for all controllers), tested by `recomp/tools/test_deadzone.py`. Still to do: the
controller test view with raw and processed readings, per-controller settings, and the reconnect handling in it.

#### Goal

Help Windows players diagnose controller problems and tune stick input without leaving SMM2-DX.

#### Proposed experience

- Add a controller test view under Controls, with a selector for connected devices.
- Show live button presses, D-pad directions, both sticks, and analog triggers where supported.
- Display raw and processed stick positions so players can see drift and the effect of their settings.
- Allow adjusting each stick's dead zone, with a live preview and a reset to defaults.
- Remember settings per controller where a stable device identifier is available.
- Clearly show disconnection and reconnect the selected device when possible.

#### Scope and behavior

This is a diagnostic and input-adjustment feature, separate from #6's menu confirm/cancel preference and #28's gameplay input overlay.

Start with stick dead zones and a live input display. Any center-calibration feature should be explicitly invoked and explain that the sticks must be released; avoid silently learning an offset while the player is moving them.

Apply the same processing to actual gameplay and the processed preview, while leaving raw readings visible for diagnosis. Define interaction with the existing input mapping so the UI can distinguish physical buttons from mapped game actions.

While testing, prevent controller presses from accidentally controlling the game underneath or closing the view. Provide an obvious keyboard/mouse exit and a deliberate controller exit action.

#### Acceptance criteria

- [ ] Players can select and inspect each connected controller.
- [ ] Buttons, sticks, D-pad and supported triggers respond accurately in the test view.
- [ ] Raw and processed stick readings are distinguishable.
- [ ] Dead-zone changes preview immediately and affect the intended controller in gameplay.
- [ ] Settings persist across restart and normal reconnection without mixing up devices.
- [ ] Defaults can be restored easily.
- [ ] Disconnecting a controller does not trap the player in the test view.
- [ ] Test inputs do not trigger gameplay actions underneath the menu.

Related: #6 (menu confirm/cancel preferences), #28 (in-game input display).

#### Player report, 2026-12-17

A v0.7.15 report on the RecompLauncher page asked for dead zone settings ("No Deadzone settings"). That is this item, so no separate one was opened.

**Status:** Feature proposal. First review the existing controller input path and device identification before choosing how per-device settings are stored.
#### Coordination with controller assignments

Use #48's selected player/controller context for live previews and tests. Keep per-device dead-zone settings distinct from per-player gameplay bindings, and document how they combine when controllers change slots. Validate multiple controllers with different mappings/dead zones and reconnect behavior from #49.

### dx-18 Race a ghost of your personal best

*Labels: menu-ui, roadmap. Opened 2026-11-13.*

#### Goal

Let players practise a course against a visible ghost of their own recorded clear, making it easier to compare routes and improve their time.

#### Proposed experience

- From a course or recording, choose **Race Personal Best Ghost**.
- Draw a translucent, non-interacting representation of the recorded player alongside the current run.
- Offer ghost visibility and opacity controls.
- Optionally show whether the player is ahead or behind at defined comparison points.
- Allow selecting another compatible local recording instead of automatically using the fastest one.
- Keep ghost practice separate from online record submission.

#### Dependency and initial scope

Build on #38's recording/replay format and reliable course identification. Begin with local, single-player, uninterrupted clears from the course start. Seeking, checkpoint starts, runs with deaths, and multiplayer can be separate work.

A ghost should be drawn from recorded player state; it must not create another gameplay actor, press inputs, collide with objects, or alter enemies, random state, camera behavior, or course timing.

At minimum, track position, area, character/state and update timing. Investigate which additional information is needed for a readable representation across game styles, pipes, doors and sub-area transitions. Hide the ghost when it is in another area.

Match the exact course version and relevant gameplay settings. Explain why a recording is incompatible rather than playing a misleading ghost. Choose personal bests only among comparable recordings; checkpoint/death-assisted runs must not silently compete with uninterrupted clears.

An ahead/behind display needs a defined comparison method. Start with checkpoint/goal splits or other unambiguous points; do not infer time gained from horizontal position alone.

#### Acceptance criteria

- [ ] A compatible recorded clear can be selected as a ghost for local practice.
- [ ] The ghost is synchronized using gameplay updates and handles pauses and course restarts.
- [ ] Supported area transitions and all supported game styles are handled correctly.
- [ ] The ghost does not affect game simulation or the player's controls.
- [ ] Visibility/opacity controls are available.
- [ ] Incompatible course versions or settings produce a clear explanation.
- [ ] Any time comparison uses a documented, meaningful method.
- [ ] Ghost practice does not submit online records or progression.
- [ ] Ghost data stays local unless the player explicitly exports it.

Related: #38 (recording/replay), #28 (HUD and timer), #4 (personal course library).

**Status:** Feature proposal dependent on recording/replay. First prove a non-interacting ghost can be rendered from a compatible local recording.

### dx-19 Support controller rumble with adjustable intensity

*Labels: menu-ui, controller, roadmap. Opened 2026-11-13.*

#### Goal

Provide controller vibration for supported gameplay events on Windows, with an off switch and adjustable intensity.

The current runtime accepts the game's vibration-device calls but does not produce controller vibration. Implement the game's requests rather than inventing vibration events from guessed gameplay state.

#### Proposed experience

- Add an **Enable Rumble** setting and a strength slider under Controls.
- Provide a short **Test Rumble** action for the selected controller.
- Route vibration to the controller assigned to the requesting player.
- Remember the preference across application restarts.
- Clearly indicate when a controller does not support rumble.

#### Implementation considerations

Start by tracing which vibration calls SMM2 v3.0.3 actually uses. Translate its vibration values into the capabilities exposed by SDL and the connected controller. Ordinary two-motor rumble is a reasonable first target; exact Switch HD Rumble reproduction is outside the initial scope.

Clamp output and define how overlapping requests, zero-amplitude requests and device changes are handled. Stop outstanding vibration when the game requests it, the controller disconnects, the application exits, or the feature is disabled. Define pause, focus-loss and overlay-menu behavior so vibration cannot become stuck.

Test single-player and supported local multiplayer assignments, including keyboard plus controller. Unsupported devices must continue working normally.

#### Acceptance criteria

- [ ] Supported game vibration requests produce rumble on compatible Windows controllers.
- [ ] Players can enable/disable rumble and adjust its intensity.
- [ ] A test action gives brief feedback on the selected controller.
- [ ] Vibration reaches the correct player's controller.
- [ ] Stop requests and disabling rumble stop output promptly.
- [ ] Pausing, focus changes, disconnecting and exiting do not leave vibration running.
- [ ] Unsupported controllers are handled gracefully.
- [ ] Preferences survive restart.

Related: #40 (controller testing and dead zones).

**Status:** Feature proposal. First identify the vibration calls used by the game and validate a basic SDL rumble translation on Windows.

### dx-20 Capture screenshots with course details

*Labels: menu-ui, roadmap. Opened 2026-11-13.*

#### Goal

Capture gameplay screenshots together with enough course information to identify and revisit the level later.

#### Proposed experience

- Add a configurable screenshot hotkey and a menu action.
- Save a PNG locally with a unique filename.
- Capture available course details at the same time: course name, course ID, creator and capture date.
- Offer an optional readable caption containing the course details for sharing.
- Keep an uncaptioned image available, with details stored in a companion metadata file.
- Show a brief saved/failed notification and provide **Open Screenshot Folder**.
- Optionally copy the image or course details to the clipboard.

#### Scope and behavior

Start with single-player gameplay screenshots on Windows. Use the course actually being played, not a stale entry from browsing or preloading. Course details must be a snapshot from the capture moment.

For local courses, Course Maker test play, or unavailable metadata, retain the screenshot and clearly omit or mark unknown fields. Do not invent a published course ID or creator. Handle sub-areas and transitions without associating an image with the wrong course.

Define whether the overlay menu, HUD and save notification are included. A useful default is to capture gameplay without the settings menu or capture notification, with an explicit option for including overlays.

Avoid overwriting existing screenshots, sanitize filenames, and report disk/permission failures clearly. Captures remain local; sharing is an explicit player action. Do not include account credentials or configuration files in metadata.

#### Acceptance criteria

- [ ] A screenshot can be taken through a configurable hotkey and menu action.
- [ ] Images save as PNGs without overwriting earlier captures.
- [ ] Available course name, ID, creator and capture date match the captured gameplay.
- [ ] Missing metadata and unpublished local courses are handled accurately.
- [ ] Players can choose whether to add a course-details caption.
- [ ] An uncaptioned image and companion metadata remain available.
- [ ] Overlay/menu inclusion follows a documented setting or behavior.
- [ ] Save success/failure is clear and the screenshot folder can be opened.
- [ ] Captures remain local unless the player chooses to share them.

Related: #4 (personal course library), #28 (custom HUD).

**Status:** Feature proposal. First establish a reliable gameplay-frame capture path and identify where the current course's metadata can be read.

### dx-21 Add controller ordering and independent bindings for players 1–4

*Labels: menu-ui, controller, roadmap, enhancement. Opened 2026-11-16.*

#### Goal

Let players explicitly choose which connected controller controls each player, using a Switch-style Change Grip/Order screen under Controls.

Reference: [smm2recomp PR #103](https://github.com/smm2recomp/smm2recomp/pull/103). Adapt the behavior to SMM2-DX's Windows runtime and menu; upstream file names and implementation are reference material, not evidence of a bug in this fork.

#### Proposed behavior

- Show four numbered player slots. Opening the screen starts a draft without changing the active assignment.
- Press L + R (LB + RB on Xbox) to join the lowest available slot.
- After joining, release the shoulder buttons and hold them again for two seconds to leave that slot. Show progress; other players do not shift up.
- Confirm commits the draft. Controllers that did not join fill remaining available slots in their previous relative order.
- Cancel, leave the tab, or close the menu discards the draft and preserves existing assignments for devices that remain connected.
- The controller in the lowest occupied slot controls confirm/cancel. Before anyone joins, any controller can cancel. Confirm requires slot 1 to be occupied unless it is reserved for the keyboard.
- If a keyboard-only player 1 / “Controllers start at player 2” option is supported, reserve slot 1 and allow controllers to join slots 2–4.
- Controller bindings follow the assigned player. Reuse the input visualization work in #40 to show held buttons, triggers, and stick movement, with controller-family prompt names.

#### Input and implementation requirements

- Consume shoulder presses and stick navigation while arranging controllers so they cannot change tabs or control the game underneath.
- Preserve deliberate menu-close shortcuts, including Guide/Home and Back + Start where supported. Closing cancels the draft.
- Keep releases and held-input state consistent so applying or cancelling cannot leave stuck buttons.
- Resolve menu confirm/cancel and prompt bindings from the same active controller/player, including keyboard-reserved player 1; coordinate with #6.
- Keep assignment mutations in the input-owning thread and give rendering a safe snapshot.
- Initial scope: session-only ordering. Restart and disconnect policy is a separate follow-up.

#### Acceptance criteria

- [ ] Two to four physical controllers can be assigned in an order different from discovery order.
- [ ] Join, hold-to-leave, gaps, confirm, and cancel behave as described.
- [ ] Keyboard-reserved player 1 works without misrouting controller bindings or prompts.
- [ ] Inputs do not leak to gameplay; close shortcuts work and no buttons remain stuck.
- [ ] Unplugging/reconnecting while the screen is open does not crash, trap navigation, or apply a stale device ID.
- [ ] Live input visualization uses the actual connected device and clear prompt names.
- [ ] Automated assignment tests cover slot filling, gaps, cancellation, and disconnection; Windows manual testing includes multiple simultaneous controllers.

Related: #40 (controller testing/dead zones), #6 (menu confirm/cancel).

#### Independent bindings per player

Include the missing per-player binding capability in this controller-assignment work. The reviewed DX controls editor uses one shared controller mapping; assigning a device to a player must select that player's table.

Reference: [upstream PR #102](https://github.com/smm2recomp/smm2recomp/pull/102).

- Add a player 1–4 selector showing the assigned controller name and connection state.
- Players 2–4 initially follow player 1. Editing one creates a custom table from the inherited mapping.
- Offer Same as Player 1 and Reset to Defaults with distinct meanings.
- Capture input only from the selected player's controller; explain when it is disconnected.
- Keep the keyboard assigned to player 1 unless a separate keyboard-multiplayer design is adopted.
- Preserve existing player-1 configuration on upgrade, and persist custom tables for players 2–4.
- Coordinate binding selection, action routing and prompt display with #6, assignment changes with #49, and the selected-device preview with #40.

##### Additional acceptance criteria

- [ ] Players 1–4 can have different bindings at the same time.
- [ ] Editing player 2 does not change players 1, 3 or 4.
- [ ] Inherited/custom/default states are clear and survive restart.
- [ ] Input from another player's controller cannot complete the selected player's binding capture.
- [ ] Reordering controllers changes which physical device uses each player's bindings.
- [ ] Keyboard-reserved player 1 and disconnected player slots behave correctly.

### dx-22 Handle controller reconnection and optional remembered player order

*Labels: menu-ui, controller, roadmap, enhancement. Opened 2026-11-16.*

#### Goal

Keep player assignments predictable when controllers disconnect, reconnect, or are unavailable at the next launch.

Follow-up to #48. These are open design questions in [the upstream PR #103 discussion](https://github.com/smm2recomp/smm2recomp/pull/103#issuecomment-6908210599), not completed upstream features or confirmed defects in SMM2-DX.

#### Proposed work

- Inspect the current Windows/SDL device identity and assignment behavior before changing it.
- Define how an explicitly assigned controller recovers its player slot after a temporary disconnect during the same session.
- Preserve other connected players' assignments; do not silently renumber everyone when one controller disappears.
- Let players deliberately replace a missing controller through #48's Controller order screen. Keep keyboard/mouse access available.
- Respect keyboard-reserved player 1 when enabled.
- Document startup behavior when only a subset of previously used controllers is connected.
- Evaluate an optional “Remember controller order” preference. Keep session-only ordering as the initial default; if persistence is added, missing devices must not leave a lone connected controller unable to play.
- Persist only identities that can actually distinguish devices. Identical controllers or devices without stable identifiers need a documented fallback; an SDL connection ID alone is not a persistent identity.

#### Decisions to resolve during implementation

- How long, and under what conditions, is a disconnected player's slot reserved?
- Should a reconnecting controller reclaim its slot automatically if another device has since been explicitly assigned there?
- Should losing the active controller show a notification or offer Controller order? Account for the keyboard still controlling player 1.
- If remembered order is supported, how are missing devices and a single connected controller handled?

Record the chosen rules in the implementation/PR and user-facing setting text before considering this complete.

#### Acceptance criteria

- [ ] A temporary disconnect/reconnect follows documented assignment rules without moving unrelated players.
- [ ] Players can recover from a dead battery or replace a controller without restarting.
- [ ] Keyboard-reserved player 1 remains reserved.
- [ ] Unplugged controllers leave no stuck inputs or stale references.
- [ ] Startup with one connected device remains playable even when other remembered devices are absent.
- [ ] Persistence, if implemented, handles identical/unstable device identities without claiming reliable identification.
- [ ] Windows validation covers multiple controllers, reconnecting the same device, connecting a replacement, and restarting with a different subset of devices.

Related: #48 (controller ordering), #40 (device diagnostics), #6 (menu mappings and prompts).

### dx-24 Save and switch named mod profiles

*Labels: menu-ui, roadmap, enhancement. Opened 2026-11-16.*

#### Goal

Let players switch between named combinations such as Vanilla, Visual Mods and Streaming without manually toggling and reordering every mod.

DX already supports installed-mod toggles, conflict detection, load order and crash recovery. Preserve and reuse those systems. Reference: [WWHD mod profiles](https://github.com/ZeldaWWHDRecomp/ZeldaWWHDRecomp/blob/main/docs/mod-manager.md).

#### Proposed behavior

- Create a profile from the current configuration, name/rename it, duplicate it, select it and delete it.
- Store enabled mod identities and load order; include supported per-mod configuration if/when such configuration exists.
- Reference installed packages rather than duplicating their files.
- Show missing packages and retain their references without silently substituting another mod.
- Validate conflicts using existing rules and explain what must change before a profile can apply.
- Make pending versus active configuration clear; use the existing restart-to-apply flow.
- Keep crash recovery effective when a profile is selected and do not silently reactivate mods disabled after a crash.
- Save atomically and preserve the last valid configuration after failed writes. Deleting a profile must not uninstall packages.

#### Acceptance criteria

- [ ] Profiles can be created, renamed, duplicated, switched and deleted from Mods.
- [ ] Enabled mods and order survive restart and are restored accurately.
- [ ] Missing/conflicting packages are explained before activation.
- [ ] The UI distinguishes selected/pending configuration from the configuration currently running.
- [ ] Crash recovery remains effective after a profile switch.
- [ ] Deleting a profile leaves installed mods intact.

Related: #10 (completed Mods-page polish). This extends existing mod management rather than reopening that completed issue.

### dx-25 Save course-search presets and exclude courses from roulette

*Labels: ocw, menu-ui, roadmap, enhancement. Opened 2026-11-16.*

#### Goal

Extend the existing Search tab with reusable filter presets and local exclusions from random course selection.

The roulette search/direct navigation feature in #24 is shipped, and #45's zero-second clear-check filter is shipped. This issue adds new behavior without reopening either. The downloaded-course library is tracked separately in #4.

#### Proposed behavior

- Save the current filter combination under a name; select, rename, update and delete presets.
- Include existing style/theme/tag, uncleared/unplayed, clear-condition, attempts, clear-check time and zero-second options.
- Add Hide This Course / Exclude from Roulette for the displayed result, stored by stable course ID.
- Apply exclusions before picking a result, including cached results; allow reviewing and removing exclusions.
- Persist preferences locally across restart. Do not send dislikes, reports or account changes to OCW.
- Keep an explicit excluded-course list separate from “Unplayed”: hiding a course does not mark it played.
- Handle no matching results and deleted/unavailable courses clearly; offer reset/clear actions.
- Share stable course IDs and preference storage with #4 when practical, without requiring downloaded course files.

#### Acceptance criteria

- [ ] Named presets restore all supported filters accurately and survive restart.
- [ ] Excluded courses are not selected by roulette until unhidden.
- [ ] Players can inspect/remove exclusions and restore default filters.
- [ ] No-match results explain the active constraints and remain recoverable.
- [ ] Unplayed status and OCW account activity are unaffected by local exclusions.
- [ ] Cache refreshes do not erase presets or exclusions.

Related: #4 (personal course library), #24 (completed roulette/direct navigation), #45 (completed zero-second filter).

### dx-26 IME composition and non-ASCII input in text prompts and the on-screen keyboard

*Labels: menu-ui, editor, roadmap, enhancement. Opened 2026-11-21.*

Follow-up to #53, closed by [v0.7.6](https://github.com/sometimes-steve/smm2-dx/releases/tag/v0.7.6). That release made Japanese, Chinese, Korean and Cyrillic text **draw** in the keyboard dialog and reach the game intact (pasted or set by `LARECOMP_KBD_AUTO`). What is left is **entering** it, and the places the new font handling does not reach yet.

#### Remaining work

- [ ] **IME composition**: typing with a Japanese, Chinese or Korean IME in the keyboard dialog, with the candidate window positioned at the caret, in windowed and fullscreen modes. Commit and cancel must leave valid text within the prompt limit. Needs a machine with the IMEs installed to reproduce.
- [ ] **Controller on-screen keyboard** (`osk_keys` in `runtime/ui/osk.c`): only types ASCII (`0x20`-`0x7e`). Needs a way to enter other scripts, for example kana / pinyin / Hangul layouts, or a layout switch.
- [ ] **Other text drawn by the overlay**: only the keyboard dialog's text is scanned for the on-demand font set (`font_want_text` in `runtime/ui/menu.c`). The menu window's Baloo font and the other text fields (`ui_input_text`, course lists, OCW names) still show `?` for these scripts. The start screen has its own ImGui context and is not covered either.
- [ ] **Selection, caret movement, Backspace and paste limits** with CJK text: not checked in v0.7.6.
- [ ] **Emoji** (outside the basic plane): ImGui here is built with 16-bit `ImWchar`, so they stay `?`. Decide whether that is acceptable.
- [ ] **Course ID / Maker ID** prompts must stay restricted and Esc / B must still cancel: re-check once IME input is wired in.

#### Notes

- ImGui is 1.91.9 (static atlas). The on-demand rebuild is bounded at 512 characters per session; revisit if IME input makes real use hit that.
- `recomp/tools/test_text_utf.py` covers the conversion and limits; IME and rendering still need testing in the app.
- Related: #44, #17.

### dx-27 Auto translate

*Labels: none. Opened 2026-11-23.*

#### Status (2026-12-18): first part shipped in 0.9.0 as Experimental

Done: offline Bergamot in the runtime, Japanese to English, model download pinned by sha256, an Extras switch (off by default) and a Translation Model delete row, course titles and descriptions in Course World's lists marked `[文A]` / `[Auto-translated]`, the Search tab's name. See CHANGELOG 0.9.0.

Still to do: comments, maker names and profiles, the course page and the other screens that show course text; other languages (ko, zh, ru; `recomp/tools/gen_translate_manifest.py` lists the pairs); text in the player's own language detected for Latin scripts; the original shown beside the translation on the game's lists (the title has no room); the model licence checked; colour for the mark (the game draws the text itself).

Translate text from other languages automatically, so players can read what other makers wrote.

#### What to translate

- Course names and descriptions
- Course comments
- Maker names and profiles

#### Requirement: it must be clear that text was translated

A translation must never pass as what the maker wrote. Every translated piece of text is marked as translated, for example with a small label or icon next to it, and the original is one step away. Text that was not translated carries no mark, so the mark can be trusted.

#### Notes to work out

- Where the translation shows (next to the original, or replacing it, with a way to see the original). Whichever it is, see the requirement above.
- Which translation service to use, and what that means for the project's one-game, one-platform, one-online-service scope.
- Off by default or on; per-item switch or one global setting.
- What leaves the player's PC: translating means sending text to a service, so this needs to be clear to the player.

#### Decision: offline, in the runtime, marked Experimental

- Translate on the player's PC with Bergamot (the engine Firefox's built-in translation uses), called from the runtime itself. No worker process, no online service, so nothing the player reads leaves the PC and the one-online-service scope is untouched.
- Everywhere it shows in the menus, the feature is labelled **Experimental** (the setting, its page and the translated-text mark's explanation), and it stays off by default.
- Models are an optional download, one per language pair, pinned by sha256 like the other fetched pieces. Mozilla's models come from Firefox's Remote Settings collection `translations-models`; their licence still needs checking before anything ships.

#### Spike result (2026-12-18): it builds under zig and translates

Built in a scratch folder with the project's zig (`zig c++ -target x86_64-windows-gnu`), no cmake. A 7.8 MB test exe translated Japanese to English with Mozilla's `jaen` model (54 MB: model 44, shortlist 9.3, vocab 1.4).

| Measure | Result |
|---|---|
| Model load | about 100 ms |
| Translating one comment-length line | 3 to 150 ms (the first call is the slow one) |
| Memory while loaded | about 330 MB working set with `workspace: 128`; lower it before shipping |
| Threads | none (`BlockingService`), so no worker |

Quality on test lines was readable ("The last jump is really hard...", "Take Yoshi with you."). One line was a miss: "ノーミスでクリアできたらすごい！" came out as "It would be great if you could clear it with a no-mistake!". Course comments will be uneven.

What the build needed, so the real integration knows:
- **Spike code:** `recomp/tools/bergamot_spike.py` (`setup`, `build`, `run`) and `recomp/tools/bergamot_spike/`; output goes to `dist/smm2-dx_data/work/bergamot-spike`.
- **Sources:** bergamot-translator v0.4.5 with its marian-dev, sentencepiece (builtin protobuf-lite), yaml-cpp, pathie-cpp, intgemm, onnxjs sgemm (Eigen, header only) and ssplit-cpp. About 190 translation units, about a minute to compile on this PC.
- **Marian's "WASM compatible source" set**, built natively: no training code, no BLAS, no threads, no zlib.
- **PCRE2 10.44** (C, BSD) for the sentence splitter. It is a new fetched piece.
- **Windows fixes:** `aligned.h` used `posix_memalign` (switch to `_aligned_malloc` when `_WIN32`); pathie's `ifstream`/`ofstream` need libstdc++ (left out); `half_float/stdint.h` must not be on the include path; a few generated headers (`git_revision.h`, `project_version.h`, `build_info.cpp`, intgemm's config, sentencepiece's `config.h`); two stubs (sentencepiece training, `pcre2_jit_compile_8`).
- **Not tried yet:** linking into the runtime (it is C, this is C++17 with libc++), running on the UI thread budget (translate on a background task or in small batches per frame), and the on-disk cache.
- **Languages:** Mozilla's collection has about 58 languages into English and the same out of it, including ja, ko, zh-Hans, zh-Hant and the European ones. A pair that does not involve English has to pivot through English (two models). Text in the player's own language must be detected and left unmarked, so a language-detection step is still needed.

### dx-28 On-screen controller button view (input display)

*Labels: menu-ui, controller, enhancement. Opened 2026-11-24.*

Add an optional on-screen view that shows the controller buttons currently being pressed (an input display).

- Toggle from the menu, off by default.
- Shows the d-pad, A/B/X/Y, shoulders/triggers and sticks, lit up while held.
- Useful for streaming, recording and sharing clears or deaths.
- Choose a corner and a size so it stays clear of the course.

### dx-29 Colour swap characters

*Labels: enhancement. Opened 2026-11-28.*

Logged for later. Details to be filled in.

### dx-35 Show OpenCourse World's custom tag names

*Labels: ocw, enhancement. Opened 2026-12-30.*

OpenCourse World has tags of its own, such as "Troll". The Switch version with the OCW mod installed shows their names; the recomp shows the original game's names.

Requested upstream in [smm2recomp/smm2recomp#177](https://github.com/smm2recomp/smm2recomp/issues/177). The reporter says the OCW tags appear to be the original ones renamed, not new ones: searching for "Single Player" returns the courses OCW tags "Troll". Not checked here: whether SMM2-DX shows the same thing, and the full list of renames.

### dx-36 Place story mode parts and set its clear conditions in the Course Maker

*Labels: editor, enhancement. Opened 2026-12-30.*

Requested in [smm2recomp/smm2recomp#80](https://github.com/smm2recomp/smm2recomp/issues/80). Story Mode uses parts the Course Maker never offers, such as Stone, Toad and caged Toadette, and clear conditions of its own.

Upstream's answer: make them placeable as a mod, off by default. To work out first: whether the editor can save them, and whether a course using them can be uploaded to and played from OpenCourse World.

### dx-37 Build over the spawn point

*Labels: editor, enhancement. Opened 2026-12-30.*

Requested in [smm2recomp/smm2recomp#171](https://github.com/smm2recomp/smm2recomp/issues/171). Allow placing parts in the start area of a course, which the Course Maker keeps clear. As with any editor mod, check what happens to such a course on OpenCourse World.

### dx-38 Show part descriptions when the mouse is over them in the Course Maker

*Labels: editor, enhancement. Opened 2026-12-30.*

Requested in [smm2recomp/smm2recomp#180](https://github.com/smm2recomp/smm2recomp/issues/180): a part's description appears as a tooltip on hover.

### dx-39 Frame skipping for slow PCs

*Labels: performance, enhancement. Opened 2026-12-30.*

Requested in [smm2recomp/smm2recomp#39](https://github.com/smm2recomp/smm2recomp/issues/39): draw fewer frames so the game keeps full speed on a PC that can't manage 60. The game's own 30 fps mode does not work for this in SMM2, and upstream says its attempt at running two updates per drawn frame broke. See also dx-33.

### dx-40 Lower the 3D resolution without lowering the 2D

*Labels: performance, enhancement. Opened 2026-12-30.*

Requested in [smm2recomp/smm2recomp#168](https://github.com/smm2recomp/smm2recomp/issues/168): for weak PCs, scale down the 3D models while menus and 2D art stay sharp. The rest of that request (a choice of resolutions) the Video tab already has in part.

### dx-41 Draw on a render thread for more frame rate

*Labels: performance. Opened 2026-12-30.*

From [smm2recomp/smm2recomp#169](https://github.com/smm2recomp/smm2recomp/pull/169), open upstream when noted: the CPU and GPU work at the same time and the GPU copies fewer textures. Its author measures about 38% more fps in 3D World when the CPU is the limit. Not measured here.

### dx-42 Choose which courses the benchmark plays

*Labels: menu-ui, performance. Opened 2026-12-30.*

From [smm2recomp/smm2recomp#167](https://github.com/smm2recomp/smm2recomp/issues/167): more test courses (other game styles, a night course, a crowd of enemies) and a screen to pick them.

### dx-43 Bring over upstream's Windows fixes

*Labels: performance, bug. Opened 2026-12-30.*

**Implemented in 0.9.5 "Good Timing" (2026-12-30), not tested.** All the fixes below, including the two listed as not checked, are in (see `CHANGELOG.md`). Only the memory figure has been checked in a running game. Still to test: frame pacing and sound timing, the pop, the 1440p picture and the edge column.

Found by reading the code here: each of these appears to be missing. None has been reproduced.

- Guest thread stacks are committed, not reserved, so Windows counts about 12 GB against its limit ([smm2recomp/smm2recomp#153](https://github.com/smm2recomp/smm2recomp/pull/153)).
- Short waits use `nanosleep`, which on Windows can wake 15.6 ms late: frame pacing, audio and guest waits ([smm2recomp/smm2recomp#143](https://github.com/smm2recomp/smm2recomp/pull/143), [smm2recomp/smm2recomp#144](https://github.com/smm2recomp/smm2recomp/pull/144), [smm2recomp/smm2recomp#147](https://github.com/smm2recomp/smm2recomp/pull/147)).
- A new voice starts from the last voice's mix volumes, a loud pop on some course-start jumps ([smm2recomp/smm2recomp#150](https://github.com/smm2recomp/smm2recomp/issues/150)).
- At 1440p, Match display draws at 2304 x 1296 and stretches it, which looks soft ([smm2recomp/smm2recomp#92](https://github.com/smm2recomp/smm2recomp/issues/92)).

Not checked: [smm2recomp/smm2recomp#141](https://github.com/smm2recomp/smm2recomp/pull/141) (a scaled viewport falling a pixel short) and [smm2recomp/smm2recomp#148](https://github.com/smm2recomp/smm2recomp/pull/148) (display waits counted as the frame's work).

### dx-44 No freeze on player death

*Labels: enhancement. Opened 2026-12-30.*

A mod upstream added in [smm2recomp/smm2recomp#175](https://github.com/smm2recomp/smm2recomp/pull/175): the game does not pause the action when a player dies. Related to dx-11.

## On hold

### dx-30 Restart from the checkpoint once acquired

*Labels: menu-ui, on hold. Opened 2026-11-11.*

#### Goal
**Restart from the checkpoint once you have reached it.** After you pick up a checkpoint (the midway flag), any restart of the course puts you back at that checkpoint, not at the start. Today the game only does this on some paths, and a restart from the pause menu or a quick retry can send the player all the way back to the beginning of a long course.

#### Proposed experience
- A **Restart From Checkpoint** setting in the menu (off by default), with no restart needed.
- With it on: once a checkpoint has been acquired in the current attempt of a course, dying and retrying, and restarting from the pause menu, all return to that checkpoint.
- Before a checkpoint is reached, restarts begin at the start, as they do now.
- Works together with **Fast Retry** (#27): a death skips the animation and puts you straight back at the checkpoint, playing.
- Optionally, a way to start over from the very beginning on purpose (a second button, or a menu choice), so a player can still practise the first half. This must be one press away, or the setting would trap the player in the second half.
- It must not change what counts as a clear. A course finished by restarting from a checkpoint is a normal clear, as it is in the game today. If the game or OpenCourse World treats a run from a checkpoint differently (for example a world record or a first clear needs a run from the start), that behaviour is kept and is not hidden.

#### Open questions
- Where does the game keep the checkpoint state (reached or not, and where the respawn is)? A normal retry already uses it, so the work may be a matter of keeping that state when a restart would otherwise clear it. Find where it is cleared.
- Which restarts clear it today: the pause menu's Start Over, a retry after a game over, leaving and re-entering the course?
- Multiple checkpoints: SMM2 courses can have more than one (the game places up to two, with sub-areas). Return to the last one reached.
- Interaction with clear conditions and with the OpenCourse World's records. See above: nothing should be faked.
- Does it apply in Course World, Endless Challenge and multiplayer, or only in Course Practice and playlist play? Multiplayer is probably out.

#### Acceptance criteria
- [ ] A Restart From Checkpoint setting in the menu.
- [ ] After a checkpoint is acquired, a death-and-retry and a pause-menu restart both return to it.
- [ ] Before a checkpoint is acquired, restarts start at the beginning as before.
- [ ] There is a one-press way to start from the beginning on purpose.
- [ ] Clears, records and first clears are recorded exactly as the game would record them without the setting.
- [ ] No effect outside a level, and none in modes where it would not be allowed.

**Status:** Feature proposal. First find where the game stores the checkpoint state and which restarts clear it. Related: #27 (fast retry), #28 (custom HUD, whose attempt and death counters would count these restarts).

#### Note, 2026-11-27

##### Shelved: where this stands (2026-11-27)

The work is on the local branch `shelf/restart-from-checkpoint` (one commit on top of `b07bcaf`, not pushed). `main` is back to the last stable build. Everything below is what was learned, so it can be picked up later.

###### What works (in the test driver's play)
- After the midway flag is touched, a pause-menu Start Over can put Mario back at the checkpoint, as a death does. `recomp/tools/test_checkpoint_restart.py` plays an OpenCourse World course with a midway flag (`28J-RXW-HD5`, data id 1000076314) and checks this, and that the same button before the flag starts over. With the option off it fails, as it should.
- A pause menu with two half-width buttons (Start Over, Restart From Checkpoint) in the game's own style, made by patching the player's own `Pack/LayoutStatic.pack` at start-up (see below), with L / R choosing the half and the checkpoint half dimmed until a flag is touched.
- Extras switches `Restart from checkpoint` and `Debug messages` (a toast "Checkpoint reached", and a live status line).
- A `course <ID>` command for the test driver (`RECOMP_CTL`, `autoplay.py course ID [--play]`) that takes a course to the game by ID.

###### What does not work: the blocker
In the player's own play, touching the flag (walking into the pole on the ground) never writes the checkpoint record the mod reads, so "Checkpoint reached" never shows and the right button never lights. The same course, build and settings in the test driver's play does write it. Not found why. Logs from the player's runs show ticks running, `kind 2`, the record at `info+0x1D0` staying 0, and `info+0x58` staying 1. Open questions: does the player respawn at the flag if they die after touching it (that would mean the game has the checkpoint but stores it elsewhere in their play)? Is it something about how a person plays (speed, 30 fps mode, input) or how the course is started? Next step if resumed: ask the player to touch the pole on the ground and then die on purpose, and watch the debug line.

###### Game state (3.0.3, offsets in `main`)
- `*0x2c57d58` = H. `H+0x38` = why the course comes down (5 Start Over, 2 death, 0 Exit Course). `*(H+0x30)` = the course info object (`+0x10` kind, 0 = Course Maker, 2 = Course World course; `+0x14` sub id; `+0x58` goes 1 -> 2 when the flag is touched, and also at a Start Over).
- Touching the flag writes a record at `info+0x1D0` (u32 1, then x at `+0x1D8`, y at `+0x1DC`; x is Mario's position at the touch), mirrored in H at `+0x240..`. A death keeps it and also sets `info+0x28 = 2`, `+0xAC/+0xB0` = x, y as floats, `+0xB4 = 0` (-1 = none). A Start Over makes the game clear all of these.
- What works: remember the record at every play tick; on a Start Over take-down (reason 5) with the option on, a thread rewrites those words until the first play tick of the restarted course (`mods/checkpoint_restart.c`).
- Dead ends, do not repeat: rewriting the reason 5 -> 2; restoring `+0x58`/`+0x60`/`+0xAC`/`+0xB0`/`+0xB4` at the take-down; the entity pool records; memory diffs of the heap; the session record at `[0x2a67b70]`. `hle_override` only works for functions the game reaches through dispatch, not direct `bl` calls.
- The raised red M flag looks the same whether or not it was touched, and a normal jump clears the pole (with a goomba beside it, that is easy to do by accident).

###### The pause menu button
- The text is in `Message/LayoutMsg_<lang>.szs` (`Cmn_PauseMenu_00.msbt`, label `L_RestartBtn_Start`; `L_RestartBtn_CheckPoint` = "Retry" is a built-in second variant). The pause menu reads its text, and picks Start Over or Retry, only once, when it is first built after a course loads (`main+0x1b71e70`); nothing updates it later, and its own copy of the string is not what is drawn. So a button that follows the checkpoint cannot work by changing text. (An early version moved the string's offset in the loaded message table; it works, but only for the first pause of a load.)
- What was built instead: the layout is `Layout/Cmn_PauseMenu_00.Nin_NX_NVN.szs` inside `Pack/LayoutStatic.pack` (the standalone file is not read). `mods/usermods_overlay.c` patches it like the font fix does: Yaz0 -> SARC -> SARC -> `blyt/Cmn_PauseMenu_00.bflyt`, the part pane `L_RetryBtn_00` is given the part's own scale 211/430 (the pane size is ignored) and x -109, and a copy `L_RetryBtn_01` at x +109 gets a text of its own (the text pane is embedded in the part record; textBufBytes at +0x54 is the capacity, +0x56 the string bytes, `textIdOffset` at +0x80 set to 0 so nothing fills it). It is only made with the option on, at start-up, and only if the file is what 3.0.3 has. Remaining polish: the second line of the new text sits low, and the pause menu's focus (which button has it) was not found, so L / R choose the half instead.

###### Tooling found
- `LARECOMP_LOG_FILES=1` logs every romfs file the game reads (that is how the pack was found).
- `recomp/tools/memdiff.py` needs numpy, which the bundled Python does not have; the system Python does.
- Throwaway Yaz0 / SARC / MSBT / BFLYT readers were written in Python for this; they are not in the branch.
- Test runs play the course as the signed-in OpenCourse World player (a play, maybe a death) and the test restores `course-deaths.txt`.

### dx-31 Draw the terrain across the whole width of an ultrawide window

*Follow-up to the experimental Ultrawide setting (#68).*

#### Goal

In a 21:9 or 32:9 window the course's ground and walls should reach the sides of the picture, not stop about one tile outside the 16:9 view.

#### Background

The Ultrawide setting fills the window and keeps the picture's proportions. Sprites (enemies, coins, the start sign) are already drawn well beyond the 16:9 view, and so are most backgrounds at 21:9 (at 32:9 some backgrounds stay inside 16:9). The terrain tiles stop about a tile outside it: the game
builds them in rows of about 26 tiles (24 visible plus a margin), which is a loop bound in the game's code. Tried without result: the only 16:9 constant in `main` (`0x2318ee0`; changing it, even before a course loads, does
nothing), the display size (the game never asks for it), and searching the heap for the view size as floats.

#### Proposed work

- Find the tile-row builder in `main` (walk the guest call chain from the terrain draws, `trace_draw` in `runtime/nvn/cmdbuf.c`, or compare function entry counts with `autoplay.py fnprof_start`/`fnprof_stop`).
- Widen its column range by the window's shape (`g_settings.ultrawide`), with a patch in `games/smm2/patches.py` or a host hook.
- Check every game style, the sub-area and the Course Maker, and the cost of the extra tiles.

#### Tools

`recomp/tools/ultrawide_shots.py` takes the pictures (`LARECOMP_WIDE_TEST` forces the window shape: 1.31 is 21:9, 2.0 is 32:9). `autoplay.py` has `poke`, `scan` and `fnprof_*` for probing the game's memory.

### dx-32 Handheld mode for the Course Maker, for editing with mouse and keyboard

*Labels: enhancement. Opened 2026-12-17.*

A v0.7.15 report on the RecompLauncher page: "No Handheld mode (for editing with KBM useful)".

#### Goal

Let the Course Maker run as it does when the Switch is handheld, so a player editing with the mouse and keyboard gets the handheld editor, not the docked one.

#### Open questions

- What exactly does the reporter mean? The likely reading is the handheld editor layout (touch-style editing and the handheld UI) in place of the docked, controller-style one. Ask on the report or in a GitHub issue before building.
- How does the game choose between docked and handheld (the operation mode the OS stand-in reports), and can the runtime switch it per setting, or does it only read it at start-up?
- Does it change anything outside the Course Maker (resolution, the controller prompts)? It must not break docked play.
- Where would the setting live: the Settings tab, with the mouse and keyboard controls?

#### Acceptance criteria

- [ ] A Handheld mode setting in the menu, off by default.
- [ ] With it on, the Course Maker uses the handheld editor and the mouse works there.
- [ ] Docked behaviour is unchanged with it off.

**Status:** Feature proposal. First find how the game reads the operation mode.

### dx-33 Frame interpolation for smoother motion on high refresh rate displays

*Labels: enhancement. Opened 2026-12-17.*

A v0.7.13 report on the RecompLauncher page: "Frame interpolation (not generation) would be nice for smoother visuals on high refresh rate displays." (The same report says the window is locked to 16:9, which the experimental Ultrawide setting from #68 now covers.)

#### Goal

The game runs at 60 fps. On a 120 Hz or faster display, draw extra frames between the game's own so motion looks smoother, without changing how the game plays.

#### Open questions

- Interpolation of the game's own state (draw each object at a position between its last two updates) or of the finished picture (blend or warp two frames)? The first looks better and adds no artifacts but needs the object positions the game draws from; the second works for everything but smears and costs a frame of latency.
- Latency: interpolating between two frames means showing the older one. Is that acceptable in a platformer, and should it be an off-by-default setting with the delay said plainly?
- Course Maker and menus, camera cuts, and screen transitions must not be interpolated across a cut (no ghosting through a pipe or a respawn).
- The game's 30 fps mode (see dx-30's notes) and the display's refresh rate: how does the host pick the multiple, and what happens on 144 Hz, which is not a multiple of 60?
- Cost on the GPUs in the reports where stutter was already mentioned (the Debug page's frame-time graph and benchmark show it).

#### Acceptance criteria

- [ ] An Interpolation setting in the menu, off by default.
- [ ] With it on at 120 Hz or more, motion is visibly smoother and the game logic still runs at its normal 60 updates a second.
- [ ] No ghosting across scene changes, pipes, respawns or menus.
- [ ] Clears, timing and inputs are unaffected, and the added latency is stated next to the setting.

**Status:** Feature proposal. First find how the host presents a frame and whether the game's draw data carries the previous positions.

### dx-34 GPU timings and shader-preparation status in the performance report

*Labels: performance, enhancement. Opened 2026-12-17. What is left of dx-23 after the Debug page's benchmark (0.8.0).*

The benchmark reports frame time and busy time, which tell a player whether the program is the limit or is waiting, but not what the GPU spent.

#### Proposed work

- GPU time per frame and per pass, from Vulkan timestamp queries (`LARECOMP_GPUPROF_AT` in `nvn/vulkan/` already reads them for one frame), kept for every frame of a benchmark without blocking the render path on the results.
- The shader preparation's state (how many shaders and pipelines are made, how many are waiting) in the report, next to the compile counts it already has.
- The game's own update rate, apart from the presented frame rate (the benchmark already counts frame generation's frames and the game's 30 fps mode).
- The window's size and the internal resolution in the report.

#### Acceptance criteria

- [ ] The report has GPU time per frame (average, 95th and 99th percentile) where the driver supports timestamps, and says so where it does not.
- [ ] Taking the timings adds no stall to the render thread and is on only during a benchmark.
- [ ] The report names the shader preparation's state at the start and end of a run.

**Status:** Feature proposal.

## Done

### dx-13 No-Skip Endless Mode

*Labels: roadmap. Opened 2026-11-11. Done in 0.9.1 "Full Commitment" (see `CHANGELOG.md`).*

An Endless Challenge mode where skipping courses is disabled.

### dx-23 Add a frame-time graph and copyable performance report

*Labels: menu-ui, performance, roadmap, enhancement. Opened 2026-11-16. Done in 0.8.0 "Frame Check" (see `CHANGELOG.md`); what was left of it is dx-34.*

Summary: help players explain stutter with a live frame-time graph and a copyable performance report, extending the tools DX already had (FPS, memory, shader preparation,
frame generation). Shipped as the Debug page: a 30 s / 1 min / 2 min benchmark (frame times, busy time, memory, shader compiles, the first 10 s reported apart), frame-time,
frame-rate and memory graphs, a Show Performance Graph switch (off by default), and Copy / Export Performance Report with hints and personal details taken out. The original item
also asked for GPU timings and shader-preparation status; those moved to dx-34, and the item's full text (goal, proposed work, acceptance criteria) is in the git history of this file.
