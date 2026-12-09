# How Muxxx differs from Mixxx

Muxxx is a community fork of [Mixxx](https://mixxx.org/). This file lists the differences. Anything not listed here works like upstream Mixxx.

## Platforms

- No Android target. Android code, builds, packaging and CI jobs are removed.
  Reasons: a phone display is not a suitable DJ interface for most users, the
  Android port seems to be not an official Mixxx release, and removing it makes the
  code base cleaner.
- Muxxx is mainly tested on Linux. Windows and macOS builds are produced by
  CI, but are tested less. Bug reports for all platforms are welcome.

## Releases

- Releases are published directly on GitHub. There is no upload to the
  Mixxx download server, no Flatpak repository and no PPA.
- A release is created when the version in CMakeLists.txt
  project(mixxx VERSION x.y.z) changes on main. The tag is vx.y.z.
- The release description lists the commit messages since the previous tag.
- Manual release runs are possible from the GitHub Actions page.

## YouTube Music

- New library feature "YouTube Music". Sign in with the cookies of a signed in
  YouTube Music session (paste the Cookie request header or import a
  cookies.txt file in Netscape format).
- Browse your liked music, playlists and albums, or search. Tracks are
  downloaded into a cache directory in the settings directory as ordinary
  audio files and then played from disk. Only audio streams in regular
  quality are used; streams reserved for YouTube Premium are not.
- The cache size can be set in ~/.muxxx/muxxx.cfg as cache_size_mb under
  [YouTubeMusic]; default is 2048. The cache can be cleared from the
  feature's home page.
- Requires a decoder for AAC (M4A), e.g. FFmpeg or an AAC decoder.
- Note: Cookies
  are stored unencrypted in your Muxxx settings.
- The feature can be hidden in the Library preferences.

## REST API

- Muxxx includes a built-in REST API (Preferences > Integrations > REST API).
- The server can reserve a port when enabled and serve HTTP JSON endpoints when started.
- Current endpoints: `/api/status`, `/api/decks`, `/api/deck/<deck_number>`, `/api/song/<song_id>`.
- Host binding supports localhost and direct IP addresses only (no DNS hostnames yet).

## Naming

- Name, binary and user-visible strings say Muxxx. C++ namespaces and
  QML module names were renamed too.

- Settings are stored in ~/.muxxx/ and the database is muxxxdb.sqlite.
  Existing Mixxx settings and libraries are not migrated automatically.

- The Linux application ID is org.muxxx.Muxxx.
- Upstream links (mixxx.org, github.com/mixxxdj, the Mixxx wiki and manual) keep
  pointing to Mixxx, because those resources belong to the Mixxx project.
