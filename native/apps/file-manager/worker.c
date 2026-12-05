#include "../../sdk/include/minpocket-document.h"
// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "copy-files.h"
#include "../../sdk/include/minpocket.h"
#include "../../button-prompts-app.h"
#include <errno.h>
#include <linux/input.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <sys/socket.h>
#include <unistd.h>

struct job {
    struct transfer_message message;
    int folders[2];
    struct copy_state state;
    atomic_bool done;
    int result;
    atomic_bool waiting;
    atomic_int choice;
    int can_merge;
    char conflict_name[256];
};

static volatile sig_atomic_t stopping;

static void stop(int signal_number)
{
    (void)signal_number;
    stopping = 1;
}

static enum copy_choice resolve_conflict(void *context, const char *name, int can_merge)
{
    struct job *job = context;
    snprintf(job->conflict_name, sizeof job->conflict_name, "%s", name);
    job->can_merge = can_merge;
    atomic_store(&job->choice, COPY_WAIT);
    atomic_store(&job->waiting, true);
    enum copy_choice choice;
    while ((choice = atomic_load(&job->choice)) == COPY_WAIT &&
           !atomic_load(&job->state.cancel)) {
        struct timespec delay = {.tv_nsec = 20000000};
        nanosleep(&delay, NULL);
    }
    atomic_store(&job->waiting, false);
    return atomic_load(&job->state.cancel) ? COPY_CANCEL : choice;
}

static void *run_copy(void *context)
{
    struct job *job = context;
    job->result = copy_files(&job->message, job->folders, &job->state);
    atomic_store(&job->done, true);
    return NULL;
}

static int accept_job(int listener, struct job *job, pthread_t *thread, int *active_fd)
{
    int fd = accept4(listener, NULL, NULL, SOCK_CLOEXEC | SOCK_NONBLOCK);
    if (fd < 0)
        return 0;
    char accepted = 0;
    struct pollfd readable = {.fd=fd,.events=POLLIN};
    if (poll(&readable, 1, 100) > 0 && !fm_transfer_receive(fd, job->folders, &job->message)) {
        atomic_store(&job->state.percent, 0);
        atomic_store(&job->state.cancel, false);
        atomic_store(&job->done, false);
        job->state.completed = job->state.skipped = job->state.renamed = 0;
        if (!pthread_create(thread, NULL, run_copy, job)) {
            *active_fd = fm_transfer_mark_active();
            accepted = 1;
        } else {
            close(job->folders[0]);
            close(job->folders[1]);
        }
    }
    (void)send(fd, &accepted, 1, MSG_NOSIGNAL);
    close(fd);
    return accepted;
}

static mp_ui_document *document;
static void draw_conflict(mp_client *client, uint32_t *pixels, const char *name,
                          int can_merge, int selected) {
  (void)client;
  static const mp_ui_choice choices[] = {
      {"Skip", 0}, {"Replace", 1}, {"Merge", 2}};
  char title[96];
  snprintf(title, sizeof title, "Item exists: %.65s", name);
  mp_ui_dialog dialog;
  mp_ui_dialog_config config = {.kind = MP_UI_WORKSPACE_CHOICE_MODAL,
                                .title = title,
                                .choices = choices,
                                .choice_count = can_merge ? 3u : 2u,
                                .value = selected};
  if (!mp_ui_dialog_open(&dialog, &config)) {
    mp_ui_canvas c = {pixels, MP_WIDTH, MP_HEIGHT, 1, MP_WIDTH};
    (void)mp_ui_dialog_draw(&dialog, NULL, &c);
  }
}
static void form_custom(const mp_ui_canvas *c, mp_ui_bounds b, void *payload,
                        uint32_t color, void *context) {
  (void)color;
  (void)context;
  mp_ui_form_paint(c, b, payload);
}
static void draw(mp_client *client, uint32_t *pixels, int running,
                 unsigned percent, const char *result, int confirm) {
  if (!document)
    document = mp_ui_document_create(96, 128);
  if (!document || mp_ui_document_begin(document, MP_WIDTH, MP_HEIGHT))
    return;
  char title[80], value[24];
  snprintf(title, sizeof title,
           running ? "Copying items  %u%%" : "No active copy", percent);
  snprintf(value, sizeof value, "%u", percent);
  mp_ui_form_item items[] = {
      {.kind = MP_UI_FORM_TITLE, .text = "File Transfers"},
      {.kind = MP_UI_FORM_ROW, .text = title},
      {.kind = MP_UI_FORM_PROGRESS, .value = value},
      {.kind = MP_UI_FORM_NOTE,
       .text = running ? "You can leave this screen while the copy runs."
                       : result}};
  CLAY({.layout = {.sizing = {CLAY_SIZING_GROW(0), CLAY_SIZING_GROW(0)},
                   .layoutDirection = CLAY_TOP_TO_BOTTOM,
                   .padding = {32, 32, 64, 76},
                   .childGap = 16},
        .backgroundColor = mp_ui_clay_color(MP_TC_BACKGROUND)}) {
    for (unsigned i = 0; i < 4; i++) {
      if (i == 2 && !running)
        continue;
      unsigned height = i == 0 ? 64 : i == 2 ? 18 : 56;
      CLAY({.layout = {.sizing = {CLAY_SIZING_GROW(0),
                                  CLAY_SIZING_FIXED(height)}},
            .custom = {.customData = &items[i]}}) {}
    }
  }
  mp_ui_canvas canvas = {pixels, MP_WIDTH, MP_HEIGHT, 1, MP_WIDTH};
  if (mp_ui_document_end(document, &canvas, form_custom, NULL))
    return;
  const struct mp_button_legend footer[] = {
      {mp_icon_font_mp1_button_x_outline, "Cancel copy", NULL},
      {mp_ui_controls_back_glyph(), "Home", NULL}};
  if (!confirm) {
    mp_app_button_footer(client, pixels, footer + !running, running ? 2 : 1,
                         mp_theme_color(MP_TC_TEXT));
    return;
  }
  mp_ui_dialog dialog;
  mp_ui_dialog_config config = {.kind = MP_UI_WORKSPACE_CONFIRM_MODAL,
                                .title = "Cancel this copy?",
                                .message =
                                    "Completed items will stay in place.",
                                .accept = "Cancel"};
  if (!mp_ui_dialog_open(&dialog, &config)) {
    dialog.state.choice = 1;
    (void)mp_ui_dialog_draw(&dialog, NULL, &canvas);
  }
}

int main(void) {
  mp_client *client = mp_client_open(0);
  if (!client)
    return 1;
  (void)mp_client_system_request(client, 0, MP_SYSTEM_POWER_WATCH, 1, NULL, 0);
  uint32_t shutdown_token = 0;
  int listener = fm_transfer_listener();
  if (listener < 0) {
    mp_client_close(client);
    return 1;
  }
  struct sigaction action = {.sa_handler = stop};
  sigaction(SIGTERM, &action, NULL);
  sigaction(SIGINT, &action, NULL);
  struct job job = {0};
  job.state.conflict = resolve_conflict;
  job.state.context = &job;
  pthread_t thread;
  int was_waiting = 0, selected = 0, can_merge = 0;
  char conflict_name[256] = "";
  int running = 0, confirm = 0, dirty = 1, last_percent = -3;
  int active_fd = -1;
  uint64_t idle_deadline = mp_client_now_ms() + 3500;
  char result[112] = "";
  while (1) {
    if (running && atomic_load(&job.done)) {
      if (active_fd >= 0) {
        close(active_fd);
        active_fd = -1;
      }
      pthread_join(thread, NULL);
      close(job.folders[0]);
      close(job.folders[1]);
      if (job.result == ECANCELED)
        snprintf(result, sizeof result, "Copy canceled. %u completed.",
                 job.state.completed);
      else if (job.result)
        snprintf(result, sizeof result, "Copy stopped: %.56s",
                 strerror(job.result));
      else if (job.state.renamed)
        snprintf(result, sizeof result, "%u copied, %u already present, %u renamed for the SD card.",
                 job.state.completed, job.state.skipped, job.state.renamed);
      else
        snprintf(result, sizeof result, "%u copied, %u already present.",
                 job.state.completed, job.state.skipped);
      running = confirm = 0;
      dirty = 1;
      idle_deadline = mp_client_now_ms() + 3500;
    }
    if (shutdown_token && !running) {
      (void)mp_client_system_request(client, 0, MP_SYSTEM_POWER_ACK,
                                     (int)shutdown_token, NULL, 0);
      shutdown_token = 0;
    }
    if (stopping) {
      if (!running)
        break;
      atomic_store(&job.state.cancel, true);
    }
    if (!running && mp_client_now_ms() >= idle_deadline)
      break;
    int waiting = running && atomic_load(&job.waiting) &&
                  atomic_load(&job.choice) == COPY_WAIT &&
                  !atomic_load(&job.state.cancel);
    if (waiting && !was_waiting) {
      selected = 0;
      can_merge = job.can_merge;
      memcpy(conflict_name, job.conflict_name, sizeof conflict_name);
    }
    if (waiting != was_waiting)
      dirty = 1;
    was_waiting = waiting;
    int progress =
        running ? (int)atomic_load(&job.state.percent) : MP_PROGRESS_HIDDEN;
    int indicator = waiting ? MP_PROGRESS_BUSY : progress;
    if (last_percent != indicator) {
      int sent = waiting ? mp_client_tray_text(client, MP_INDICATOR_WARNING,
                                               "Copy needs input", 1)
                         : mp_client_tray(client, MP_INDICATOR_TASK, indicator,
                                          "File Transfers");
      if (!sent) {
        last_percent = indicator;
        dirty = 1;
      }
    }
    uint32_t *pixels = dirty ? mp_client_begin_frame(client) : NULL;
    if (pixels) {
      draw(client, pixels, running, running ? (unsigned)progress : 0, result,
           confirm);
      if (waiting && !confirm)
        draw_conflict(client, pixels, conflict_name, can_merge, selected);
      if (!mp_client_present(client))
        dirty = 0;
    }
    int ready = mp_client_wait(client, running || stopping ? -1 : listener,
                               running ? 60 : 250);
    if (ready < 0)
      stopping = 1;
    if (ready > 0 && (ready & 2) && !running && !stopping) {
      running = accept_job(listener, &job, &thread, &active_fd);
      if (running) {
        result[0] = 0;
        dirty = 1;
      }
    }
    mp_event event;
    int received = mp_client_poll(client, &event, 0);
    if (received < 0 || (received && event.type == MP_EVENT_QUIT))
      stopping = 1;
    if (received > 0 && event.type == MP_EVENT_POWER_PREPARE) {
      if (event.a == MP_POWER_SHUTDOWN) {
        shutdown_token = event.serial;
        stopping = 1;
      } else
        (void)mp_client_system_request(client, 0, MP_SYSTEM_POWER_ACK,
                                       (int)event.serial, NULL, 0);
    }
    if (received > 0 &&
        (event.type == MP_EVENT_FOCUS ||
         (event.type == MP_EVENT_THEME || event.type == MP_EVENT_STYLE)))
      dirty = 1;
    if (received > 0 && event.type == MP_EVENT_INPUT && event.a == EV_KEY &&
        event.c == 1) {
      unsigned code=mp_ui_controls_code((unsigned)event.b);
      if (code == BTN_SOUTH) {
        if (confirm)
          confirm = 0;
        else if (running)
          mp_client_home(client);
        else
          stopping = 1;
      } else if (code == BTN_NORTH && running) {
        confirm = 1;
      } else if (code == BTN_EAST && confirm) {
        atomic_store(&job.state.cancel, true);
        confirm = 0;
      } else if (waiting && (code == KEY_LEFT || code == KEY_RIGHT || code == KEY_UP || code == KEY_DOWN)) {
        int options = can_merge ? 3 : 2;
        selected =
            (selected + ((code == KEY_RIGHT || code == KEY_DOWN) ? 1 : options - 1)) % options;
      } else if (waiting && code == BTN_EAST) {
        const enum copy_choice choices[] = {COPY_SKIP, COPY_REPLACE,
                                            COPY_MERGE};
        was_waiting = 0;
        atomic_store(&job.choice, choices[selected]);
      }
      dirty = 1;
    }
  }
  close(listener);
  mp_ui_document_destroy(document);
  mp_client_close(client);
  return 0;
}
