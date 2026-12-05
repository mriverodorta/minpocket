# Optional installed runtime-image declarations

The installer validates optional `runtime_images` with `runtime-image-declaration.c`. This does **not** yet enable a qualified managed image launch. Producer/transport source and component tests now exist; deployed lifecycle, coherent SDK provider, app helper, managed-game and boot qualification remain required. Applications without this field retain existing behavior. See the [SDK reader contract](../../sdk/RUNTIME-IMAGES.md).

Version1 has `format:1` and `profiles`, an object with1–64named profiles. Profile identifiers/object labels have1–63ASCII letters/digits/underscore/hyphen/dot and cannot begin with a dot. Each profile has exactly `images`, an array of1–4image declarations. A core-aware caller selects the exact generic core profile; ordinary apps can declare `default`. Missing profiles mean fallback, not selection of another core. All profiles are validated even when selecting one.

Each image has exactly these fields:

| Field | Meaning |
|---|---|
| `data` | Physical relative SquashFS path |
| `tree` | Different physical relative verity-tree path |
| `data_bytes` | Exact size,8192through536870912bytes, multiple4096 |
| `tree_bytes` | Exact tree size for the fixed geometry below |
| `root` |64lowercase hexadecimal SHA256 root digits |
| `salt` |64lowercase hexadecimal salt digits |
| `objects` | Nonempty array of typed objects |

Verity geometry is fixed: format1, SHA256,4096-byte data/hash blocks, hash_start0, no hash superblock. Starting with `data_bytes/4096`data blocks, repeatedly round up by128until one block remains and sum those hash-level blocks. Multiply by4096for exact `tree_bytes`. Example:256data blocks require2+1hash blocks,12288bytes. Total image/tree bytes per profile cannot exceed1GiB.

Each object has exactly `label`, `path`, `kind` and `bytes`. `kind` is `file` or `directory`. Files have1through256MiB; directories have0bytes. Up to16objects across all roots have unique labels. Paths have1–255ASCII letters/digits/underscore/hyphen/dot/plus/slash, without absolute/traversal/empty components. Only directories can use `.`. Paths identify physical entries. Loader-relative aliases remain within the authenticated library directory.

Data/tree paths cannot repeat within a profile. The installer checks opened backing type, exact length, Root ownership, single link and non-publicly-writable ancestry. Pinned readonly CLOEXEC descriptors use secure `openat2` without a weaker unsupported-kernel fallback. Replacing a pathname after open cannot redirect that descriptor. The producer must use those same descriptors. Backing opens do not hash/read whole runtime images.

Only authoritative Root-managed installed metadata can authorize the producer. Parsing/open checks do not make client-created manifests, writable Data-side declarations or SDK headers authoritative. The Root caller must bind app/version/generation. Existing installation refuses replacement of an installed version; rollback switches registries without rewriting old versions. Active lifetimes must remain protected against later destructive prune/write operations.

The JSON schema covers structure/basic bounds. The parser additionally enforces exact geometry, combined limits, duplicate paths/labels, embedded NUL rejection, all-profile validation and filesystem identity. The strict metadata reader rejects duplicate JSON keys first. Declaration acceptance alone is not native verification, runtime activation or a speed result.

Installation must finish durable image/tree publication before activation. The current installer calls syncfs on the unpacked tree before renaming it into the installed generation. Linux loop configuration can flush its backing file even for a readonly loop; a freshly written unsynchronized diagnostic image can therefore charge pending setup writes to the mount interval. Record those writes as setup, preserve the flush, and distinguish clean/durable preparation from real cold-boot reads. Do not remove required synchronization to improve a reported startup number.

## Interrupted-producer recovery

The producer source now writes a versioned ownership record in its Root-owned0700 `/run/minpocket-image-NONCE` directory before allowing mapper creation. A Root-owned0600 single-link lease file remains locked in both controller and worker. The worker sets PDEATHSIG and waits for the parent's private start token; the parent publishes both process birth identities before sending it. The record includes the current boot identity and exact mapper nonce/root count. It is internal OS authority, never client metadata.

Root-only `mp_image_recover` refuses a locked lease or an original live process. After acquiring the lease, it validates record ownership/type/size, boot and birth identities, private entries, and exact kernel mapper UUIDs before scheduling deferred removal. PID reuse does not identify the original owner. Missing/corrupt/foreign records remain untouched. Published mounts retain normal kernel-managed file/directory lifetime; recovery never force-removes a live consumer.

Appctl performs recovery on activation/admin events. Its internal `recover-images` command needs no mounted application store or admin lock, reports bounded counts/error, and returns0for clean completion,75for live preparations, or1for an error. The shared session starts a bounded independent recovery child after an installed app exits. Child deaths coalesce during recovery; a busy preparation retries only after another child-exit event, including PID1 reaping the orphan worker. Shutdown and restart storage gates wait for that child/live-lease boundary. The render/input thread never scans job directories. There is no polling service.

The actual producer/CLI fault tests cover controller/worker loss after mapper creation/table load, invalid record refusal, published UID2000 file-only lifetime and exact last-consumer cleanup. Host session lifecycle/Power/checkpoint checks and native builds pass. These prerequisites do not qualify the deployed shared-session lifecycle, installed generation/update/prune behavior, managed games, SDK provider or boot timing. Ordinary sealed/installed fallback remains required until those gates pass.


Actual deployed installed/shared-session qualification now covers controller loss after create/table load, real launcher adoption/busy-lease child-exit retry, and an independent UID2000 published file through registered-app death. Current installed generation trials additionally verify same-version refusal, side-by-side update/rollback/forward, old-generation file validity and actual data/tree flock retention until final consumer close. Root-owned0644 backing is valid; group/other write remains forbidden. The store prune (`appctl` `store_prune`, run after install/rollback/trial decisions and in the next boot write window when `registry/prune-pending` exists) is the only destructive generation operation. Before it removes a superseded installed version it takes `LOCK_EX|LOCK_NB` on every data/tree backing that version's history manifest declares (all profiles) and holds those locks until the files are unlinked. A backing still share-locked by a live producer/consumer keeps the whole version and records `prune-pending`; the next prune retries (T046, host test `check-store-prune.sh`; device qualification T052). Do not interpret a registry rollback as permission to rewrite or unlink a live backing. Native shutdown, dynamic SDK provider, managed-game integration and boot timing remain separate gates. Private evidence: `runtime-backing/managed-images/INSTALLED-{FAULTS,GENERATIONS}-DECISION.md`.
