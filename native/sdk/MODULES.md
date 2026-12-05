# Optional executable module preparation

This extension is under boot-optimization qualification. Host Linux checks pass; native MP1 GUI/lifecycle qualification and release publication remain pending. Do not infer deployment from this document.

An application may declare immutable optional modules in its ordinary `.app` manifest:

```json
{
  "modules": {
    "menu-xmb": {
      "path": "mali/modules/menu-xmb.so",
      "bytes": 135936,
      "sha256": "65234eecbbf531f6772d5a02f0ff486076b9acfcc09860eef48a262444ed2829"
    }
  }
}
```

The illustrated size/digest identifies one development build, not a reusable declaration for different module bytes. Generate both from the actual packaged file. There are at most16modules, each1–16,777,216bytes. Keys contain1–40lowercase letters, digits, `_`, `-` or `.` and exclude `.`/`..`. Paths contain bounded ASCII letters/digits/`_+.-` components, with no empty, absolute or dot components. Each path is unique. Only `path`, `bytes` and lower-case64character `sha256` fields are accepted. The installer verifies every declared file. Directories/files must be root-owned, without group/other write access; modules cannot be symlinks or hardlink aliases.

Use `mp_client_open_module(client, request_id, key)` on the existing single-thread-owned SDK client. IDs are1–INT32_MAX. Requests accept no caller-supplied pathname, digest or installed version. One bounded worker runs system-wide; competing requests return `EBUSY`. It verifies only the selected module, copies exact bytes into a memfd, verifies SHA256 and applies all four immutable seals. Neither optional module code nor its hash/read enters ordinary game startup.

The sealed inode remains root-owned with read/execute permissions (`0555`). This permits the unprivileged consumer to reopen its received descriptor through `/proc/self/fd/N`, as `dlopen` requires. Loading must still use the supplied sealed descriptor, never the original installed pathname. Immutable seals prevent content changes even through an inherited writable descriptor.

The session binds the worker to the requesting process, original SDK socket and catalog-selected installed version. Managed launches use immutable installation history for that version. Updating the active installation cannot redirect an older process's request. A stale socket/process, Power handling, cancellation or a3second session deadline terminates preparation. Worker CPU and wall limits supply independent bounds. No synchronous file verification blocks the input/render/session thread.

Continue ordinary `mp_client_poll` dispatch while waiting. `MP_EVENT_FILE.a` contains the request ID and `.b` contains zero or positive errno. On success, call `mp_client_take_fd` before the next poll. The caller owns that descriptor and must close it after loading. Seals prevent mutation and resizing; the module's ABI/build compatibility remains a separate consumer responsibility. Do not reopen the original pathname before execution.

Cancel with `mp_client_cancel_module(client, request_id)`. Keep dispatching events and close any late descriptor. Power/focus/quit handlers must run immediately; cancellation is not a user-facing failure notification. The [developer example](examples/module-request.c) shares the application's existing event loop and never creates another SDK/input client.

The existing `mp_client_open_file` protocol also exposes `MP_SCOPE_MODULE` with `MP_OPEN_READ`/`MP_OPEN_CANCEL`. Write, append, list and other scopes' cancel operations do not grant module access. Older SDK/session builds do not provide this extension. Install compatible platform and client builds together before distributing a module-dependent application.

## Dynamic client runtime minimum

The dynamically linked `mp_client_open_module` and `mp_client_cancel_module` entry points require SDK runtime 1.7.0-r2 or later (the 1.7.0-r1 release name was used by two different builds, so it does not identify a provider; see the SDK README). The qualified installed 1.6.0-r2 runtime lacks these two symbols even though their common client-source implementation already existed. Applications which embed the matching SDK client source retain their separately qualified compatible session/platform requirement. Dynamic applications must declare the 1.7.0-r2 runtime minimum; source availability alone does not prove installed provider availability. The established symbol namespace stays MINPOCKET_1.0 for compatibility.
