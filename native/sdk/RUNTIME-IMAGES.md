# Optional authenticated runtime-image capabilities

SDK 1.7.0 (first unambiguous release: 1.7.0-r2) adds the C API in `minpocket-runtime-image.h`, exported with symbol version `MINPOCKET_1_5`. Existing startup capsules retain their original sealed-memory API and ABI. This reader does not change the current application launch protocol or automatically activate an image. A new OS producer/transport must supply its trusted capabilities before applications can use this optimization.

## Authority and ownership

The privileged OS producer authenticates selected image roots and geometry against authoritative installed/boot metadata, constructs readonly verified mounts, and pins their generation/lifetime. A root stored beside writable image bytes is not that authority. The producer supplies a Root-owned fully sealed metadata memory file and directory capabilities for the image roots.

The SDK checks this received contract. It does not construct a mount, query device-mapper authority, hash an entire runtime, or make client-supplied metadata safe for a Root operation. Readonly flags and SquashFS identity alone do not establish cryptographic verification. No privileged API may accept this reader's structural result as authentication of a client request.

Supplied descriptors remain caller-owned. The reader duplicates them before checking/using them. Successful output is a new caller-owned readonly CLOEXEC descriptor at32or higher. Close previous output descriptors before reusing an output object. Regular file/directory kinds are explicit. An open file/directory capability pins a mount independently of the producer namespace; the producer must account for last-consumer lifetime, updates and crash cleanup.

## Metadata version1

The fixed5920byte little-endian header binds:

- Magic `MPIMAGE1`, version1, bounded app/release and authoritative declaration SHA256.
- Up to4directory capabilities, each with its descriptor, kernel mount ID, directory inode, device major/minor and verity root digest.
- Up to16unique labeled objects with root index, physical relative path, inode, kind and regular-file bytes.

Unused fields and reserved fields are zero. Regular files are1byte through256MiB. Directories use byte count0. Paths cannot be absolute, contain traversal/empty components, or exceed255bytes. The path `.` is allowed only for a directory label. Label/app/release strings follow bounded identifier rules.

The optional managed-launch producer reserves metadata descriptor17and roots18–21, beyond legacy capsule descriptors8–16. It supplies `MP_APP_IMAGE_FD=17` only when it installs a verified bundle. The reader itself takes an explicit metadata descriptor and validates the root descriptor numbers in that header, so standalone transports can use other slots. Absence of the environment variable does not authorize probing inherited descriptors. Producer/managed-game integration still requires qualification before deployment.

The Root metadata descriptor must be regular, exact-size and protected by WRITE/GROW/SHRINK/SEAL seals. Root directory capabilities must refer to readonly SquashFS and match the published kernel mount/inode/device identity. This is provenance validation of the producer's capability, not independent reconstruction of its cryptographic decision.

## C interface

```c
int mp_runtime_image_header_valid(const struct mp_runtime_image_header *);
int mp_runtime_image_inspect(int metadata_fd, struct mp_runtime_image_header *);
int mp_runtime_image_open(int metadata_fd, const char *expected_app,
                         const char *expected_release, const char *label,
                         struct mp_runtime_image_object *out);
```

Header validation is structural. Inspect additionally checks sealed Root metadata and every supplied root capability. These functions return0or a positive error. Inspect clears its output on failure.

Open returns0or-1/errno and clears its object on failure. It validates exact app/release, the selected label/root and resulting inode/mount/device/kind/size. It uses statx mount identity and openat2 BENEATH/NO_SYMLINKS/NO_MAGICLINKS/NO_XDEV. Required features missing from the kernel return ENOTSUP; there is no weaker openat fallback. Physical file labels cannot name symlinks. A loader can obtain a protected library-directory capability and follow the authenticated image's relative aliases through that directory.

The reader opens/maps no content on its own beyond small fixed metadata and filesystem lookups. It does not execute code, alter focus/input or create another UI. File reads, mappings and any exec descriptor preservation remain the caller's responsibility.

## Explicit fallback

Try the new image reader only when the OS supplies the metadata descriptor. On absence/staleness/error, the application can explicitly try `mp_startup_cache_open(label)`, then its ordinary installed-file path. The old API continues to require sealed memory files. It never accepts an unsealed mounted file merely because a new image API exists.

The complete reader example is `examples/runtime-image.c`:

```sh
runtime-image-example -1 org.example.demo 1.0 engine /installed/demo/engine
```

Here `-1` exercises fallback. The example never invents metadata or claims that a caller-created header authenticates an installed image. Dynamically linked applications require SDK runtime 1.7.0-r2 or later; a standalone launcher can compile the same SDK implementation with its associated source/license.

## Verification scope

The SDK contract test uses real Linux seals/descriptors/statx/openat2. Run it in a disposable Root Linux test process because metadata ownership is part of the contract. It creates only its own temporary fixture tree and does not mount filesystems. Its host positive cases mock only filesystem type/readonly state, so they do not establish native verity authentication. Actual producer/root authority, native verified mounts, producer-death/last-consumer cleanup, generation/update recovery, managed-application transport, game launch and boot/pacing measurements require their own integration qualification.
