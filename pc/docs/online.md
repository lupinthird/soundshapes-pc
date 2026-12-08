# Online service

The PS3 game talks to a hard-coded server, `soundshapes.psvita.online.scea.com`,
which no longer exists. `gm_run` instead reads the server address and account
details from a JSON file. Without that file, the game behaves as before: going
online fails with the retail "cannot connect" message and everything else
works offline.

## Setup

```sh
cp pc/online.example.json pc/online.json
```

Then edit `pc/online.json`, or use Settings > Online Options when the
experimental settings overlay is present (see `settings-overlay.md`). `.gitignore` excludes it because it can contain a
password. Use `--online-config PATH` to load a different file.

| Field | Meaning |
| --- | --- |
| `serverUrl` | Server root, for example `https://sound.ture.fish`. Leave it empty to stay offline. |
| `accountId` | PSN/RPCN account number sent in the login ticket. |
| `onlineId` | Online ID (player name) sent with the account number. |
| `email`, `password` | Account on the server's website. When both are set, the host logs in with them instead of a ticket. |
| `region` | EULA region (default `SCEA`). |
| `language` | Language code (default `en`). It also selects the numeric PS3 language ID sent to the server. |
| `imageBaseUrl` | Base URL for relative community image keys (default `https://s3.amazonaws.com`, as on PS3). |

## Logging in

The PS3 logs in with a PSN ticket signed by Sony, or by RPCN on emulators.
The PC host cannot produce those signatures. It can only send an unsigned
ticket with `accountId` and `onlineId`, which some servers accept. Most public
servers, including sound.ture.fish, do not. They do not issue a session for
it, and the EULA tells you to sign up on the website.

For those servers:

1. Create an account on the server's website.
2. Put its email and password in `online.json`.

The host then uses the server's email/password login
(`POST /identity/login/account`). You can still link a PSN or RPCN account to
the same website account, so your PS3/RPCS3 levels and the PC share one
profile.

When a server is configured, `OnlineCoordinator_IsLoggedIntoPlatform()` reports
true, standing in for PSN sign-in. As on a signed-in PS3, the retail `Main.gm`
then goes online by itself once save data has loaded. The host never connects
on its own initiative. Without a configured server, it stays offline until the
scripts ask.

Account logins take a few seconds, so the Community screen is usually built
before the connection finishes. The retail Milkcrate (online albums) then
reloads its first page when it switches from its offline state. If the first
response arrives during that switch, the reloaded album covers can stay on
their loading spinners. This is retail script timing and the scripts are left
unchanged.

If the login is rejected, the game shows the retail "Sign In Failed" popup.
A server that cannot be reached shows the retail connection error.

## What works

After the EULA is accepted, the retail scripts use the server for:

- The Community screen, search and level thumbnails.
- Downloading levels.
- Publishing and unpublishing levels, with a thumbnail and recorded audio.
- Hearts, the play queue and follows.
- News, featured levels and albums.
- Records and leaderboards.
- Cloud saves.

Requests follow the retail URL, query-string, multipart and callback formats
recovered from the ELF.

## Debugging

Set `SS_ONLINE_TRACE=1` to print every successful request with its status and
size. Failed requests are always printed.

## Building

The online client uses libcurl (`libcurl` via pkg-config for Make;
`find_package(CURL)` for CMake).
