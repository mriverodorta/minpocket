# Bounded FIT reader checks

Run `./boot/tests/run-loader.sh` from the MinPocket root. It compiles the actual
`boot/loader.c` with U-Boot API test adapters and the cached U-Boot release's
real libfdt. Address and undefined-behavior sanitizers remain enabled. The test
uses simulated aligned SD reads; it does not access a physical device.

Coverage includes single-sector and growing payloads, exact partition bounds,
oversized or malformed headers, corrupted FDT structure, short reads, missing
inline image data, external-data rejection, wrong SD controller, eMMC rejection,
partition geometry errors, environment failures and a failing `bootm` call.
The existing `bootm` SHA-256 path remains responsible for image verification.

The same executable can load real inline FIT files without rebuilding:

```sh
docker run --rm --network none \
  -v "$PWD:/minpocket:ro" -v "$PWD/localdev/fit-reader:/out:ro" \
  minpocket-production-builder:2025.02.19 /out/test-loader \
  /minpocket/localdev/OLD_BUILD/payload.fit /minpocket/localdev/NEW_BUILD/payload.fit
```

`production/dev/test-update.py OLD_FIT LARGER_FIT` tests the network updater
inside the builder. It simulates SSH identity responses, then executes the
generated write/verification/rollback shell against temporary regular files.
It verifies a successful larger update, rollback after injected readback
corruption, legacy-loader refusal before a write, and unchanged U-Boot, GPT
and Data control files. These tests do not establish physical cold-boot timing.
