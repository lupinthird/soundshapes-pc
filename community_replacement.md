# Community service replacement blueprint

Research snapshot: 2026-11-15.

## Scope and status

This is a living research document for a possible **separate community-service
project**, not an implementation backlog for adding a backend to this repository.
Its goal is to support uploading, discovering and downloading new user-created
Sound Shapes levels without the defunct original services.

The proposed compatibility boundary is the retail GameMonkey API. A future
C++ client adapter could preserve unchanged retail scripts while communicating
with an independently developed service. Client integration would require its
own explicitly scoped port task; this document does not authorize either
implementation.

Labels used below:

- **Confirmed:** observed in the installed scripts or mapped executable.
- **Proposed:** a replacement design, not an established original behavior.
- **Open:** requires additional investigation.

## Evidence and limitations

The initial analysis used the installed, layered `game_data.psarc` and
`patch_data001.psarc`, plus the matching PS3 1.14 `EBOOT.elf`.

- Scanned 919 scripts; 55 contain lexical online API references.
- Located 67 `Watermelon_*` native registration candidates in the ELF.
- Script references include comments, inactive code and non-PS3 variants.
- Registration scanning is conservative and can omit singleton entries.
- Neither inventory establishes complete runtime coverage or wire semantics.

Script citations below are archive-relative paths and original script line
numbers, not files that must be added to the checkout.

The read-only registration mapper can regenerate executable anchors:

```sh
python pc/tools/ps3_native_inventory.py /path/to/1.14/EBOOT.elf \
  --name '^(Watermelon_|OnlineCoordinator_|Network_)' \
  > community-native-entrypoints.csv
```

The initially inspected ELF has SHA-256:

```text
372e65cf1cf3fe728ae52d74d7a101d1e06e16d1018b0ed77a5fe9bd48cd776b
```

The detailed initial contract JSON and reference inventory are retained in
session artifacts. This document carries the portable findings; future research
should not depend on that session directory remaining available.

## What the original client exposes

**Confirmed:** `Watermelon_*` covers several distinct responsibilities, not
just HTTP requests.

| Area | Representative API families |
| --- | --- |
| Identity/session | `GetUserIdentityId`, `IsOnline`, separate `OnlineCoordinator_*` states |
| Discovery | `Index_Page`, `ActivityStream_Page`, `Albums_Page`, `Album_Page` |
| Publishing/versioning | `PublishLevel`, `UnpublishLevel`, `GetSnapshot`, `GetLevelVersions` |
| Content | `GetLevelData`, `GetLevelThumbnail`, `GetContentImage`, `SaveLevelAndAssetsToDisk`, `GetSoundData` |
| Social features | `Following_*`, `Followers_Page`, `LevelHearts_*`, `Queued_*`, `FeaturedLevel_*` |
| Statistics | `Record_Post`, `Leaderboard_*`, metadata and ratings |
| Account/support | Cloud saves, EULA retrieval, grief reports |
| Local utilities | ID parsing, query-string conversion, URL encoding, score packing/comparison |

### Browsing and response objects

**Confirmed:** the PS3 community screen constructs queries with fields such as
`search`, `query`, `type`, `count`, `order`, `decorate`, `from` and `to`.
Examples include named searches `greatesthits`, `newest` and `tagged3`,
author filters and requests decorated with completion/metadata information.

Representative request:

```text
Watermelon_Index_Page(callback, callbackData, bucket, queryString)
```

Successful page responses expose `items`, `nextToken` and `previousToken`;
the error fallback also constructs `count`. Exact count semantics remain open.
Level cards consume:

```text
id, latestVersion, title
author.id, author.displayName
metadata.plays_of_ever_count, metadata.likes_of_ever_count
metadata.timestamp, metadata.featured
completed
```

IDs use legacy resource forms involving `~identity`, `~level`, `~version` and
`~album`. The adapter will need consistent parsing and formatting, not merely
replacement display names.

Terminal pagination tokens must be null, not zero: GameMonkey's retail
existence operator considers zero present. Preserve explicit false flags
rather than replacing them with null.

Sources:
`Platformer/MainMenu5PS3/CommunityScreen.gm:279-470,2161-2233`;
`Platformer/WatermelonHelperNew.gm:811-838`.

### Publishing and versions

**Confirmed:** publishing loads three local files through save-request tickets:
level data `.json.z`, thumbnail `.png` and an audio payload `.jef`.
The scripts check featured metadata before allowing a replacement publication.

```text
Watermelon_PublishLevel(
  callback, callbackData, bucket,
  levelTicket, imageTicket, audioTicket,
  title, description, levelID, uploadID
)
```

Its callback is **not** the usual error-code callback:

```text
callback(callbackData, levelID, uploadID)
```

Null returned IDs indicate failure. Successful IDs update the local level TOC.
Existing publications first fetch a snapshot; the script handles 403/404 by
clearing stored publication IDs and preparing a new publication.

**Proposed:** keep a stable level identity and separate immutable version
identities. Validate ownership and update preconditions server-side. The exact
original conflict/version policy is open.

Sources:
`Platformer/SaveDataHelper.gm:1755-1845`;
`Platformer/WinScreenProcess.gm:46-155,241-274`.

### Playing, thumbnails and offline downloads

**Confirmed:**

```text
Watermelon_GetLevelData(callback, callbackData, bucket, levelID, uploadID)
```

The returned level table is passed to `Platformer_Main.configure` in
`playOnline` mode.

Thumbnail callbacks receive a renderable texture, not a raw JSON response:

```text
callback(callbackData, texture, serverMessage)
```

A null texture indicates failure. A replacement client must decode image
bytes and create the appropriate host texture before invoking the callback.

Offline downloads use:

```text
Watermelon_SaveLevelAndAssetsToDisk(
  callback, callbackData, bucket, levelID, uploadID, localBasePath, optionalFlag
)
```

The result exposes `levelSize`, `screenshotSize` and `audioSize`. Successful
downloads update the offline TOC stored in the patchfile. Offline paths use
`offline/<id>.json.z`, `.png` and `.jef`.

The script comments describe native staging of the related files before
creating save requests. Preserve coherent downloads and avoid committing a
TOC entry for incomplete content. The final optional flag's full meaning is
not yet recovered.

Sources:
`Platformer/CommunityLevelInfoPopupTableBase.gm:1232-1250`;
`Platformer/MainMenu5PS3/CommunityScreen.gm:1837-1850,2080-2125`;
`Platformer/CommonCommunityStuff.gm:614-626`;
`Platformer/OfflineLevelsTOC.gm:46-145,438-455`.

### Requests, cancellation and connection state

**Confirmed:** callers distinguish immediate enqueue failure from later
completion. Many callbacks use `(callbackData, result, errCode)`, with zero
indicating success, but publishing and texture callbacks differ. Inspect each
native contract individually.

Request buckets group work; `Watermelon_Purge(bucket)` is used during cleanup.
The complete cancellation/cache semantics are open.

Callbacks must be deferred: some callers assign `WAITING_FOR_RESPONSE` after
the request returns. Calling a success callback inline could have its state
overwritten and leave the UI waiting.

**Proposed client requirement:** perform network work outside the simulation
path, retain callbacks/data in GC-visible roots, and dispatch GM callbacks on
the game thread. Handle cancelled requests and closed processes safely.

Connection scripts distinguish offline, connecting, EULA acceptance and online
states. Error definitions separately cover PSN failures, Watermelon login,
HTTP errors, TLS, DNS and timeouts. This exposes the client state machine, not
the original authentication handshake or HTTP body layout.

Sources:
`Platformer/WatermelonHelperNew.gm:1157-1159`;
`Platformer/CommunityLevelInfoPopupTableBase.gm:432`;
`Platformer/LoginPopup.gm:76-128`;
`Platformer/NetworkErrors.gm:5-34`.

### Records and local functionality

**Confirmed:** community record posts include:

```text
date, score, tokenCount, playTime, deaths, completed, golded
```

Community records feed statistics and leaderboards; campaign scores are posted
directly through `Watermelon_Leaderboard_Post`. Offline best runs can be marked
dirty and sent after a later sign-in.

Local utilities do not require a replacement server:

```text
Watermelon_BaseKeyValue, Watermelon_ParseLevelObjectString
Watermelon_GetLevelObject
Watermelon_GameMonkey2QueryString, Watermelon_QueryString2GameMonkey
Watermelon_UrlEncode
Watermelon_PackScore, Watermelon_UnpackScore, Watermelon_IsScoreGreaterThan
```

Preserve packed-score precision and ordering; do not route scores through GM
floating-point values or assume a larger packed decimal means a better run.

`PERSISTENTDATAHELPER_SetOnlineLevelPanelToComplete` is also local: the shipped
`PersistentDataHelper.gm` marks a cached community panel completed. Its missing
platform preload has been restored; it does not need a backend.

Sources:
`Platformer/WinScreenProcessBase.gm:933-1031`;
`Platformer/LoginPopup.gm:318-363`;
`Platformer/PersistentDataHelper.gm:449-459`.

### Current offline port support

**Confirmed:** the port now supplies an empty identity, coherent offline
coordinator state and empty `WatermelonGlobals_GetFeaturedSearches` /
`WatermelonGlobals_GetNews` tables so the 1.14 menu can initialize without a
service. Attempts to connect report the original unavailable-server error;
optional PSN activity posts return false.

These are offline compatibility bindings, not an HTTP client or replacement
backend. Cached news/search globals are an additional API surface outside the
initial `Watermelon_*` inventory. Their original population/refresh transport
remains open.

## Proposed separate-project architecture

```text
Unchanged retail GameMonkey scripts
                 |
        C++ compatibility adapter
                 |
         Configurable HTTPS API
                 |
  Independent community service project
         |                    |
   Metadata database    User-content object storage
```

The adapter should translate script-visible contracts into a new API. We need
not reproduce Sony's exact endpoints or PSN authentication to support the PC
host. Native investigation is still valuable for formats, return values and
compatibility edge cases.

Suggested data model:

- Accounts and public profiles, independent of PSN credentials.
- Levels, authorship, visibility and publication status.
- Immutable versions and manifests describing their associated blobs.
- Asset hashes, sizes and content types.
- Moderation reports and publication/removal history.
- Optional later tables for records, hearts, follows, queues and albums.

Use server-issued identities and an adapter mapping to legacy resource forms.
Define migration behavior for local TOCs containing defunct-service IDs;
those IDs must not establish ownership on the replacement service.

### Initial service scope

1. Define the API and compatibility fixtures before choosing an implementation stack.
2. Support replacement accounts, catalog browsing/search and basic level metadata.
3. Support publish/update/unpublish with author-only mutation and versioned assets.
4. Support coherent download/play and thumbnail handling.
5. Provide basic reporting, moderation and operational controls.

Preserve JEF payloads as opaque assets initially if decoding is not yet
understood. Audible preview support is a separate compatibility milestone.
The selected `WatermelonHelperNew.gm:1197-1203` returns before requesting
`Watermelon_GetSoundData`; do not mistake that inactive code for functioning
preview playback.

Full social feeds, following, albums, cloud saves and leaderboards can be
later phases. Deferred features still need explicit client capability/error
behavior; blanket success stubs may break the existing UI.

### Validation and operations

**Proposed requirements, not a completed security review:**

- Validate level schemas, entity types and asset references.
- Reject executable GM uploads and arbitrary filesystem paths.
- Limit compressed and expanded sizes, image dimensions, request rates and quotas.
- Stage uploads/downloads coherently and verify blob hashes before publication.
- Enforce author permissions and moderation decisions on the server.
- Use modern HTTPS and replacement account authentication; never reuse PSN
  credentials or embed service secrets in the client.
- Keep backups, useful failure logs and a documented account/content deletion policy.
- Treat client-submitted scores as untrusted if competitive leaderboards are added.
- Distribute user content, not copies of retail archives or core game assets.

DLC availability is independent of replacement-service login. The PC host's
requested always-available DLC policy should not become an online entitlement
dependency.

## Open ELF and format investigations

### Initial executable anchors

These are virtual code addresses from the initially mapped 1.14 ELF, not file
offsets. PPC64 function descriptors and ELF load segments must be resolved
correctly. Revalidate against the executable hash before using them.

| Native entrypoint | Code VA |
| --- | --- |
| `OnlineCoordinator_GoOnline` | `0x1b1ca8` |
| `Watermelon_Purge` | `0x1b93f0` |
| `Watermelon_GetUserIdentityId` | `0x1b94a0` |
| `Watermelon_PublishLevel` | `0x1b9804` |
| `Watermelon_GetLevelThumbnail` | `0x1b9e60` |
| `Watermelon_GetLevelData` | `0x1b9f50` |
| `Watermelon_SaveLevelAndAssetsToDisk` | `0x1ba040` |
| `Watermelon_GetSoundData` | `0x1ba648` |
| `Watermelon_Index_Page` | `0x1ba738` |
| `Watermelon_Record_Post` | `0x1bc774` |

### HTTP/client framing

- [ ] Trace the native wrappers into shared request builders and serializers.
- [ ] Recover parameter types, defaults, enqueue returns and callback conversion.
- [ ] Identify methods, paths, headers, MIME types and upload framing; do not assume multipart.
- [ ] Determine JSON encoding, compression and separate blob-transfer behavior.
- [ ] Map HTTP/native errors, including 403/404 snapshot handling.
- [ ] Trace connection/authentication and EULA state transitions.
- [ ] Determine bucket cancellation, request lifetime, cache keys and retry behavior.
- [ ] Record original service details separately from the proposed replacement API.

Public website/share-image URLs found in scripts are not proof of the private
service API endpoints. Do not record credentials, tokens or private keys in
this document or research fixtures.

### JEF container/codec

**Open:** the `.jef` extension establishes a payload path, not its codec.
It must not be renamed to WAV or decoded under an assumed format.

- [ ] Follow `GetSoundData` and download paths into audio loading/decoding.
- [ ] Locate preview export/recording writers as well as readers.
- [ ] Identify magic bytes, headers, versioning, endianness and compression.
- [ ] Determine codec(s), channels, sample rate, duration, framing and loop semantics.
- [ ] Establish whether the payload contains PCM, compressed audio, events or a combination.
- [ ] Obtain lawful local fixtures, preferably exported from simple user-created levels.
- [ ] Compare reader/writer behavior and validate decoded duration and audio.
- [ ] Cover truncated/corrupt inputs and resource limits before accepting uploads.

### Compatibility acceptance criteria

- [ ] Browse empty and populated pages with correct terminal-token behavior.
- [ ] Publish a new level, update it and preserve its stable identity.
- [ ] Reject unauthorized edits and handle missing/removed versions.
- [ ] Download related assets, reload the offline TOC and play without a connection.
- [ ] Cancel requests or close a screen without stale callbacks or GC errors.
- [ ] Return usable host textures and handle failed thumbnails.
- [ ] Preserve local score comparisons and completion flags without a server.
- [ ] Exercise supported and deferred features through actual retail UI flows.

## Future discovery log

For each discovery, append the date, source version/hash, script lines or ELF
addresses, confidence and supporting fixture/trace. State whether it changes
the original-contract understanding or only the proposed replacement design.
Replace disproven claims explicitly rather than silently promoting hypotheses.

| Date | Finding | Status/evidence |
| --- | --- | --- |
| 2026-11-15 | Initial script contracts and native registration map established | Confirmed within the inventory limitations above |
| 2026-11-15 | Publish and thumbnail callbacks differ from generic error-code callbacks | Confirmed, cited script handlers |
| 2026-11-15 | JEF framing/codec and original HTTP/auth framing remain unrecovered | Open; executable anchors recorded |
| 2026-11-15 | Backend implementation is a separate prospective project | Scope decision |
| 2026-11-15 | Offline identity/status/news/search bindings and shared-helper preloads allow the patched menu to initialize | Confirmed by patched/base menu and patched campaign regressions |
