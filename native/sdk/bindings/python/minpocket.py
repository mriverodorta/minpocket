# SPDX-License-Identifier: GPL-2.0-only
"""MinPocket ABI 1 binding. Contexts belong to one thread; no wire-layout exposure."""
import ctypes as C
import os

WIDTH, HEIGHT = 960, 720
ERROR = 13
INPUT, FOCUS, FRAME_DONE, QUIT, SYSTEM, TIMER, FILE, RESULT = 4, 5, 6, 9, 18, 23, 25, 27
SYSTEM_REPLY, POWER_PREPARE, POWER_RESUMED = 30, 31, 32
CLIPBOARD_GET, CLIPBOARD_SET, STORAGE_LIST, STORAGE_MOUNT, STORAGE_UNMOUNT, STORAGE_EJECT = range(1, 7)
POWER_WATCH, POWER_ACK, LOG, NETWORK_STATUS, NETWORK_PROBE, SECRET_GET, SECRET_SET, SECRET_DELETE = range(7, 15)
RESUME_READY, STORAGE_GAMES_WRITABLE, STORAGE_GAMES_READONLY, INSTALL_REQUEST = range(15, 19)
POWER_SLEEP, POWER_SHUTDOWN = 1, 2
APP, LIBRARY, READ, WRITE, APPEND, LIST = 0, 1, 0, 1, 2, 3
COMMAND_SUBSCRIBE, COMMAND_UNSUBSCRIBE, COMMAND_PUBLISH = 15, 16, 17
COMMAND_WATCH, COMMAND_UNWATCH, COMMAND_CRON, COMMAND_INTERVAL, COMMAND_OPEN_FILE = 19, 20, 21, 22, 24
TASK, DOWNLOAD, WARNING, HIDDEN, BUSY = 0, 1, 2, -1, -2
NOTIFICATION_NEUTRAL, NOTIFICATION_INFO, NOTIFICATION_ALERT, NOTIFICATION_WARNING, NOTIFICATION_ERROR = range(5)

class Event(C.Structure):
    _fields_ = [("type", C.c_uint32), ("serial", C.c_uint32),
                ("a", C.c_int32), ("b", C.c_int32), ("c", C.c_int32), ("text", C.c_char * 64)]

_lib = C.CDLL("libminpocket.so.1", use_errno=True)
def _signature(name, args, result=C.c_int):
    fn = getattr(_lib, "mp_client_" + name)
    fn.argtypes, fn.restype = args, result
    return fn
_P, _I, _U, _S = C.c_void_p, C.c_int, C.c_uint, C.c_char_p
_abi = _signature("abi", [], _U)
if _abi() != 1:
    raise ImportError("Unsupported MinPocket C ABI")
now_ms = _signature("now_ms", [], C.c_uint64)
_open = _signature("open", [_I], _P)
_close = _signature("close", [_P], None)
_poll = _signature("poll", [_P, C.POINTER(Event), _I])
_begin = _signature("begin_frame", [_P], _P)
_functions = {
    "wait": [_I, _I], "progress": [_I, _S], "focused": [], "present": [], "clear": [_U], "rect": [_I, _I, _I, _I, _U],
    "text": [_I, _I, _U, _S, _U], "home": [], "tray": [_I, _I, _S], "tray_text": [_I, _S, _I],
    "subscribe": [_S], "unsubscribe": [_S], "publish": [_S, _I],
    "watch": [_U, _U, _S], "unwatch": [_U], "cron": [_U, _S],
    "interval": [_U, _U], "open_file": [_U, _U, _S, _U], "take_fd": [],
    "audio": [C.POINTER(C.c_int16), C.c_size_t],
}
_calls = {name: _signature(name, [_P] + args) for name, args in _functions.items()}

def _text(value):
    value = value.encode("utf-8") if isinstance(value, str) else value
    if isinstance(value, bytes) and b"\0" in value:
        raise ValueError("Embedded NUL in MinPocket text")
    return value

class App:
    def __init__(self, headless=False):
        self._context = _open(bool(headless))
        if not self._context:
            error = C.get_errno()
            raise OSError(error, os.strerror(error))
    def _live(self):
        if not self._context:
            raise RuntimeError("MinPocket context is closed")
        return self._context
    def close(self):
        if self._context:
            _close(self._context)
            self._context = None
    def __enter__(self):
        return self
    def __exit__(self, *_):
        self.close()
    def poll(self, timeout_ms=250):
        event = Event()
        rc = _poll(self._live(), C.byref(event), timeout_ms)
        if rc < 0:
            raise ConnectionError("MinPocket session disconnected")
        return event if rc else None
    def begin_frame(self):
        return bool(_begin(self._live()))
    def system_request(self, request_id, operation, argument=0, data=b""):
        data = bytes(data)
        return _signature("system_request", [_P, _U, _I, _I, _S, C.c_size_t])(
            self._live(), request_id, operation, argument, data, len(data))
    def system_data(self):
        data = C.create_string_buffer(1024)
        size = _signature("system_data", [_P, _P, C.c_size_t])(self._live(), data, len(data))
        if size < 0:
            error = C.get_errno()
            raise OSError(error, os.strerror(error))
        return data.raw[:size]
    def notify(self, kind, message, icon=None):
        if icon is not None and (not isinstance(icon, bytes) or len(icon) != 1024):
            raise ValueError("Notification icon must be a 32x32 alpha mask")
        notify = _signature("notify", [_P, _I, _S, _S])
        return notify(self._live(), kind, _text(message), icon)
    def audio(self, samples):
        if len(samples) != 960:
            raise ValueError("PCM requires 480 interleaved stereo frames")
        return _calls["audio"](self._live(), (C.c_int16 * 960)(*samples), 480)

def _method(name):
    def call(self, *args):
        return _calls[name](self._live(), *(_text(a) for a in args))
    call.__name__ = name
    return call
for _name in _functions:
    if _name != "audio":
        setattr(App, _name, _method(_name))
