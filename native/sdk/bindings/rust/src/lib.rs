// SPDX-License-Identifier: GPL-2.0-only
//! Single-thread-owned safe bindings over the shared MinPocket C ABI.
use std::{
    ffi::{c_char, c_int, c_void, CString},
    marker::PhantomData,
    ptr::NonNull,
};
pub const WIDTH: usize = 960;
pub const HEIGHT: usize = 720;
pub const ERROR: u32 = 13;
#[repr(i32)]
#[derive(Clone, Copy, Debug)]
pub enum NotificationType {
    Neutral = 0,
    Info,
    Alert,
    Warning,
    Error,
}
#[repr(i32)]
#[derive(Clone, Copy, Debug)]
pub enum SystemOperation {
    ClipboardGet = 1,
    ClipboardSet,
    StorageList,
    StorageMount,
    StorageUnmount,
    StorageEject,
    PowerWatch,
    PowerAck,
    Log,
    NetworkStatus,
    NetworkProbe,
    SecretGet,
    SecretSet,
    SecretDelete,
    ResumeReady,
    StorageGamesWritable,
    StorageGamesReadonly,
    InstallRequest,
}
pub const SYSTEM_REPLY: u32 = 30;
pub const POWER_PREPARE: u32 = 31;
pub const POWER_RESUMED: u32 = 32;
pub const POWER_SLEEP: i32 = 1;
pub const POWER_SHUTDOWN: i32 = 2;
pub const COMMAND_SUBSCRIBE: i32 = 15;
pub const COMMAND_UNSUBSCRIBE: i32 = 16;
pub const COMMAND_PUBLISH: i32 = 17;
pub const COMMAND_WATCH: i32 = 19;
pub const COMMAND_UNWATCH: i32 = 20;
pub const COMMAND_CRON: i32 = 21;
pub const COMMAND_INTERVAL: i32 = 22;
pub const COMMAND_OPEN_FILE: i32 = 24;
pub const APP: u32 = 0;
pub const LIBRARY: u32 = 1;
pub const READ: u32 = 0;
pub const WRITE: u32 = 1;
pub const APPEND: u32 = 2;
pub const LIST: u32 = 3;
pub const TASK: i32 = 0;
pub const DOWNLOAD: i32 = 1;
pub const WARNING: i32 = 2;
pub const HIDDEN: i32 = -1;
pub const BUSY: i32 = -2;
pub const INPUT: u32 = 4;
pub const FOCUS: u32 = 5;
pub const FRAME_DONE: u32 = 6;
pub const QUIT: u32 = 9;
pub const SYSTEM: u32 = 18;
pub const TIMER: u32 = 23;
pub const FILE: u32 = 25;
pub const RESULT: u32 = 27;
#[repr(C)]
#[derive(Clone, Copy, Debug)]
pub struct Event {
    pub kind: u32,
    pub serial: u32,
    pub a: i32,
    pub b: i32,
    pub c: i32,
    text: [u8; 64],
}
impl Event {
    pub fn text(&self) -> &str {
        let n = self.text.iter().position(|&b| b == 0).unwrap_or(64);
        std::str::from_utf8(&self.text[..n]).unwrap_or("")
    }
}
mod ffi {
    use super::*;
    extern "C" {
        pub fn mp_client_now_ms() -> u64;
        pub fn mp_client_wait(c: *mut c_void, extra_fd: c_int, timeout: c_int) -> c_int;
        pub fn mp_client_progress(c: *mut c_void, percent: c_int, label: *const c_char) -> c_int;
        pub fn mp_client_abi() -> u32;
        pub fn mp_client_open(headless: c_int) -> *mut c_void;
        pub fn mp_client_close(c: *mut c_void);
        pub fn mp_client_poll(c: *mut c_void, e: *mut Event, timeout: c_int) -> c_int;
        pub fn mp_client_focused(c: *mut c_void) -> c_int;
        pub fn mp_client_begin_frame(c: *mut c_void) -> *mut u32;
        pub fn mp_client_present(c: *mut c_void) -> c_int;
        pub fn mp_client_text(
            c: *mut c_void,
            x: i32,
            y: i32,
            height: u32,
            text: *const c_char,
            color: u32,
        ) -> c_int;
        pub fn mp_client_home(c: *mut c_void) -> c_int;
        pub fn mp_client_tray(
            c: *mut c_void,
            icon: c_int,
            percent: c_int,
            text: *const c_char,
        ) -> c_int;
        pub fn mp_client_tray_text(
            c: *mut c_void,
            icon: c_int,
            text: *const c_char,
            visible: c_int,
        ) -> c_int;
        pub fn mp_client_system_request(
            c: *mut c_void,
            id: u32,
            operation: c_int,
            argument: c_int,
            data: *const u8,
            size: usize,
        ) -> c_int;
        pub fn mp_client_system_data(c: *mut c_void, data: *mut u8, size: usize) -> c_int;
        pub fn mp_client_notify(
            c: *mut c_void,
            kind: c_int,
            message: *const c_char,
            icon: *const u8,
        ) -> c_int;
        pub fn mp_client_audio(c: *mut c_void, s: *const i16, frames: usize) -> c_int;
        pub fn mp_client_subscribe(c: *mut c_void, text: *const c_char) -> c_int;
        pub fn mp_client_unsubscribe(c: *mut c_void, text: *const c_char) -> c_int;
        pub fn mp_client_publish(c: *mut c_void, text: *const c_char, value: c_int) -> c_int;
        pub fn mp_client_watch(c: *mut c_void, id: u32, scope: u32, text: *const c_char) -> c_int;
        pub fn mp_client_unwatch(c: *mut c_void, id: u32) -> c_int;
        pub fn mp_client_cron(c: *mut c_void, id: u32, text: *const c_char) -> c_int;
        pub fn mp_client_interval(c: *mut c_void, id: u32, seconds: u32) -> c_int;
        pub fn mp_client_open_file(
            c: *mut c_void,
            id: u32,
            scope: u32,
            text: *const c_char,
            mode: u32,
        ) -> c_int;
        pub fn mp_client_take_fd(c: *mut c_void) -> c_int;
    }
}
#[derive(Debug)]
pub enum Error {
    Abi,
    Disconnected,
    TextNul,
    Command,
}
fn status(rc: c_int) -> Result<(), Error> {
    if rc < 0 {
        Err(Error::Command)
    } else {
        Ok(())
    }
}
fn text(value: &str) -> Result<CString, Error> {
    CString::new(value).map_err(|_| Error::TextNul)
}
pub fn now_ms() -> u64 {
    unsafe { ffi::mp_client_now_ms() }
}
pub struct App {
    context: NonNull<c_void>,
    _single_thread: PhantomData<*mut ()>,
}
impl App {
    pub fn wait(
        &mut self,
        extra: Option<std::os::fd::BorrowedFd<'_>>,
        timeout_ms: u32,
    ) -> Result<u32, Error> {
        use std::os::fd::AsRawFd;
        let rc = unsafe {
            ffi::mp_client_wait(
                self.context.as_ptr(),
                extra.map(|f| f.as_raw_fd()).unwrap_or(-1),
                timeout_ms.min(i32::MAX as u32) as i32,
            )
        };
        if rc < 0 {
            Err(Error::Command)
        } else {
            Ok(rc as u32)
        }
    }
    pub fn progress(&mut self, percent: i32, label: &str) -> Result<(), Error> {
        let t = text(label)?;
        status(unsafe { ffi::mp_client_progress(self.context.as_ptr(), percent, t.as_ptr()) })
    }
    pub fn open(headless: bool) -> Result<Self, Error> {
        unsafe {
            if ffi::mp_client_abi() != 1 {
                return Err(Error::Abi);
            }
            let context =
                NonNull::new(ffi::mp_client_open(headless as c_int)).ok_or(Error::Disconnected)?;
            Ok(Self {
                context,
                _single_thread: PhantomData,
            })
        }
    }
    pub fn poll(&mut self, timeout_ms: u32) -> Result<Option<Event>, Error> {
        let mut e = Event {
            kind: 0,
            serial: 0,
            a: 0,
            b: 0,
            c: 0,
            text: [0; 64],
        };
        match unsafe {
            ffi::mp_client_poll(
                self.context.as_ptr(),
                &mut e,
                timeout_ms.min(i32::MAX as u32) as i32,
            )
        } {
            rc if rc < 0 => Err(Error::Disconnected),
            0 => Ok(None),
            _ => Ok(Some(e)),
        }
    }
    pub fn focused(&self) -> bool {
        unsafe { ffi::mp_client_focused(self.context.as_ptr()) != 0 }
    }
    pub fn frame(&mut self) -> Option<Frame<'_>> {
        let pixels = NonNull::new(unsafe { ffi::mp_client_begin_frame(self.context.as_ptr()) })?;
        Some(Frame { app: self, pixels })
    }
    pub fn text(
        &mut self,
        x: i32,
        y: i32,
        height: u32,
        label: &str,
        color: u32,
    ) -> Result<(), Error> {
        let t = text(label)?;
        status(unsafe {
            ffi::mp_client_text(self.context.as_ptr(), x, y, height, t.as_ptr(), color)
        })
    }
    pub fn home(&mut self) -> Result<(), Error> {
        status(unsafe { ffi::mp_client_home(self.context.as_ptr()) })
    }
    pub fn tray(&mut self, icon: i32, percent: i32, label: &str) -> Result<(), Error> {
        let t = text(label)?;
        status(unsafe { ffi::mp_client_tray(self.context.as_ptr(), icon, percent, t.as_ptr()) })
    }
    pub fn tray_text(&mut self, icon: i32, label: &str, visible: bool) -> Result<(), Error> {
        let t = text(label)?;
        status(unsafe {
            ffi::mp_client_tray_text(self.context.as_ptr(), icon, t.as_ptr(), visible as i32)
        })
    }
    pub fn system_request(
        &mut self,
        id: u32,
        operation: SystemOperation,
        argument: i32,
        data: &[u8],
    ) -> Result<(), Error> {
        status(unsafe {
            ffi::mp_client_system_request(
                self.context.as_ptr(),
                id,
                operation as i32,
                argument,
                data.as_ptr(),
                data.len(),
            )
        })
    }
    pub fn system_data(&mut self, out: &mut [u8]) -> Result<usize, Error> {
        let size = unsafe {
            ffi::mp_client_system_data(self.context.as_ptr(), out.as_mut_ptr(), out.len())
        };
        status(size)?;
        Ok(size as usize)
    }

    pub fn notify(
        &mut self,
        kind: NotificationType,
        message: &str,
        icon: Option<&[u8; 1024]>,
    ) -> Result<(), Error> {
        let message = text(message)?;
        let icon = icon.map_or(std::ptr::null(), |mask| mask.as_ptr());
        status(unsafe {
            ffi::mp_client_notify(self.context.as_ptr(), kind as i32, message.as_ptr(), icon)
        })
    }
    pub fn audio(&mut self, samples: &[i16; 960]) -> Result<(), Error> {
        status(unsafe { ffi::mp_client_audio(self.context.as_ptr(), samples.as_ptr(), 480) })
    }
    pub fn subscribe(&mut self, topic: &str) -> Result<(), Error> {
        let t = text(topic)?;
        status(unsafe { ffi::mp_client_subscribe(self.context.as_ptr(), t.as_ptr()) })
    }
    pub fn unsubscribe(&mut self, topic: &str) -> Result<(), Error> {
        let t = text(topic)?;
        status(unsafe { ffi::mp_client_unsubscribe(self.context.as_ptr(), t.as_ptr()) })
    }
    pub fn publish(&mut self, topic: &str, value: i32) -> Result<(), Error> {
        let t = text(topic)?;
        status(unsafe { ffi::mp_client_publish(self.context.as_ptr(), t.as_ptr(), value) })
    }
    pub fn watch(&mut self, id: u32, scope: u32, path: &str) -> Result<(), Error> {
        let t = text(path)?;
        status(unsafe { ffi::mp_client_watch(self.context.as_ptr(), id, scope, t.as_ptr()) })
    }
    pub fn unwatch(&mut self, id: u32) -> Result<(), Error> {
        status(unsafe { ffi::mp_client_unwatch(self.context.as_ptr(), id) })
    }
    pub fn cron(&mut self, id: u32, expression: &str) -> Result<(), Error> {
        let t = text(expression)?;
        status(unsafe { ffi::mp_client_cron(self.context.as_ptr(), id, t.as_ptr()) })
    }
    pub fn interval(&mut self, id: u32, seconds: u32) -> Result<(), Error> {
        status(unsafe { ffi::mp_client_interval(self.context.as_ptr(), id, seconds) })
    }
    pub fn open_file(&mut self, id: u32, scope: u32, path: &str, mode: u32) -> Result<(), Error> {
        let t = text(path)?;
        status(unsafe {
            ffi::mp_client_open_file(self.context.as_ptr(), id, scope, t.as_ptr(), mode)
        })
    }
    pub fn take_fd(&mut self) -> Option<std::os::fd::OwnedFd> {
        use std::os::fd::FromRawFd;
        let fd = unsafe { ffi::mp_client_take_fd(self.context.as_ptr()) };
        if fd < 0 {
            None
        } else {
            Some(unsafe { std::os::fd::OwnedFd::from_raw_fd(fd) })
        }
    }
}
impl Drop for App {
    fn drop(&mut self) {
        unsafe { ffi::mp_client_close(self.context.as_ptr()) }
    }
}
pub struct Frame<'a> {
    app: &'a mut App,
    pixels: NonNull<u32>,
}
impl Frame<'_> {
    pub fn pixels(&mut self) -> &mut [u32] {
        unsafe { std::slice::from_raw_parts_mut(self.pixels.as_ptr(), WIDTH * HEIGHT) }
    }
    pub fn text(
        &mut self,
        x: i32,
        y: i32,
        height: u32,
        label: &str,
        color: u32,
    ) -> Result<(), Error> {
        let t = text(label)?;
        status(unsafe {
            ffi::mp_client_text(self.app.context.as_ptr(), x, y, height, t.as_ptr(), color)
        })
    }
    pub fn present(self) -> Result<(), Error> {
        status(unsafe { ffi::mp_client_present(self.app.context.as_ptr()) })
    }
}
