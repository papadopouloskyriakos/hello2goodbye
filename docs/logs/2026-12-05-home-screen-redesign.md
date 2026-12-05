# 2026-12-05: home screen redesign (title card, today's meetings, join by link)

The first home screen ([2026-12-03-home-screen.md](2026-12-03-home-screen.md)) showed the call
apps as large cards over the project banner. It worked with the remote but looked like a
template. The owner asked for a better design and for two additions: today's meetings from the
calendar, and a way to join a meeting from a link or a code.

## Design

- **Title card.** Whatever the remote is on is named in large type (up to 101 sp, smaller for long
  names) above a row of the call apps' icons: "Zoom" when the Zoom icon has the focus, "Google
  Meet" with "14:00 Weekly sync" under it when that meeting's Join has it, "Settings" with what
  Settings is for. From the sofa the room reads what OK will open before anyone presses it. A
  mouse pointer names items the same way.
- **Icons without cards.** The call apps are bare icons in one row, in one rounded-square shape
  (adaptive icons drawn into it; the system's own mask on this build is a circle), with a thick
  ring in the accent colour for the remote's focus and a thin one under a pointer.
- **Today.** The rest of today's meetings that carry a meeting link, with start time, title, the
  app the link opens in, and Join. Two are listed by name, the rest counted. A meeting that
  starts within ten minutes (or has started) takes the focus when the remote has been left alone
  for a minute, so one press of OK joins it.
- **Join with a link or code.** A field and Join. It takes web links (with or without
  `https://`), a Google Meet code (`abc-defg-hij`), a Zoom meeting ID (9 to 11 digits), and a
  Teams meeting ID followed by its passcode.
- **Footer.** Network state on the left ("Wi-Fi connected", or "No network: connect in Settings"
  in red), and quiet text buttons: Browser, All apps, Settings, and the light/dark switch, which
  changes the system theme so the call apps follow.
- **Colours** come from the boot animation's wordmark: slate `#182029` with white text in the dark
  skin, light grey `#ECEEF0` with slate text in the light one, and the orange of the "2" for
  focus and for Join only. The dark background is slate, not black, so that a TV with a crushed
  black level still shows edges.
- **Type:** Atkinson Hyperlegible Next (Braille Institute, SIL Open Font License 1.1), drawn so
  that similar letters and digits cannot be confused, which matters at a distance. Its zero is
  slashed by design. The wordmark stays in Roboto, as in the boot animation.

## Which app opens a link

Checked on the HELLO with the installed apps (`cmd package query-activities` for each link form):

| Link | Opens in |
|---|---|
| `https://meet.google.com/abc-defg-hij` | Google Meet (verified app link) |
| `https://zoom.us/j/<id>`, also company subdomains such as `us02web.zoom.us` | Zoom (verified) |
| `https://teams.microsoft.com/l/meetup-join/...`, `.../meet/<id>?p=<passcode>`, `https://teams.live.com/meet/<id>` | Microsoft Teams |
| `https://meet.jit.si/<room>` | Jitsi Meet |
| a Webex link | the browser only (no 32-bit Webex app) |

Nextcloud Talk (`com.nextcloud.talk2`, 25.1.2, 32-bit ARM libraries included, Android 8 or newer)
handles no web links, because every Nextcloud server has its own address. It opens only
`nextcloudtalk://[user@]host/[path/]call/<token>` (its `DeepLinkHandler`). The home screen rewrites
a Talk link `https://host/[path/]call/<token>` (also with `/index.php/`) to that form when Talk is
installed, else opens it in the browser. Talk needs a login to the Nextcloud server; guests join
in the browser.

## Calendar

The Today list reads the calendar provider (`CalendarContract.Instances`): events of the rest of
today, not all-day, not declined, not cancelled, from visible calendars. **Only events with a
meeting link are listed**: the screen faces a room, and other appointments of the account are
nobody else's business. The link is looked for in the description and the location.

Google's calendar sync adapter had never synced on this build: it holds no calendar permissions,
because MindTheGapps' default-permission files grant them to no package (every sync ended with
"Permission Denial: opening provider CalendarProvider2"). The build now grants them in
`permissions/default-permissions-hello2goodbye-gapps.xml` (only with Google apps), and the home
app's `READ_CALENDAR` in `default-permissions-hello2goodbye-home.xml`. Both apply on a fresh
system; on an installed one, `pm grant` them once.

A real event with Google Meet, created by the owner in Google Calendar, arrived on the HELLO
with the Meet link in the event's description (not in the location) and also in an extended
property named `hangoutLink`. The home screen finds it in the description.

## Result on the HELLO

Installed 2026-12-05 as a product partition update, then checked on the bench monitor with
injected keys and text (evidence level: injected, not yet seen by a person on a TV):

- Boot as before, SELinux enforcing, the home app in front, no crash and no denial. The
  privileged permissions survive (light ring control, system light/dark mode); the switch
  changed the system mode to light and back.
- The title follows the focus: "Google Meet", "Jitsi Meet", "Chrome" (Browser button), "Light
  screen" (theme button), "Join a meeting" (link field).
- Link field, typed text and the app the Join next to it names (read from the screen's view
  tree, nothing was opened): `123 456 7890` gives Zoom (`zoom.us/j/1234567890`), `abcdefghij`
  gives Google Meet (`abc-defg-hij`), `123456789012 Ab3dEf` gives Microsoft Teams
  (`teams.microsoft.com/meet/123456789012?p=Ab3dEf`), `hello` gives the red line "Not a meeting
  link, Meet code or Zoom meeting ID".
- Today, with a temporary local calendar on the HELLO (not the account's): a Meet meeting that
  had started 10 minutes before, a Zoom meeting in an hour, a Teams meeting in two hours and an
  appointment without a link. Listed: the Meet meeting ("Now", in the accent colour) and the
  Zoom meeting, each with the app's name and Join; "One more later today" for the Teams one; the
  appointment without a link left out. The running meeting's Join had the focus. The test
  calendar was deleted afterwards.
- Three layout faults found this way and fixed before the final install: the focus ring was
  clipped by the edge of the content area; with two meetings listed, "Today" ran into the date
  (date and time now share one line); when the focused meeting disappeared, the focus fell into
  the link field (it now goes back to the first app).

On this installed system `READ_CALENDAR` was granted with `pm grant`, because default grants are
applied on a fresh system only. The fresh-install path of the two new grant files is not tested.

Later the same day, with that real event (evidence level: a person, on the bench monitor, not a
TV): the home screen listed the meeting, and the owner opened it from the home screen. The
system log shows the home app starting the Meet link in Google Meet, which opened its pre-join
screen. The owner went back to the home screen without joining.

## Open

- Joining a real meeting (the pre-join screen opened; the call itself is not tested), and from
  the field.
- Zoom and Teams links in real events: where they arrive (only Meet has been seen).
- The screen seen from a sofa on a TV, in both skins.
