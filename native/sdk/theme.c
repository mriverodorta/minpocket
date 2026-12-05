/* SPDX-License-Identifier: GPL-2.0-only */
#define _POSIX_C_SOURCE 200809L
#include "include/minpocket-theme.h"
#include "theme-file.h"
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifndef MP_THEME_ASSET_ROOT
#define MP_THEME_ASSET_ROOT "/usr/share/minpocket-themes"
#endif
#ifndef MP_THEME_TEST_POLICY
#define MP_THEME_TEST_POLICY MP_THEME_POLICY_PATH
#endif
#ifndef MP_THEME_USER_ROOT
#define MP_THEME_USER_ROOT "/media/Data/System/Themes"
#endif
static mp_theme_profile profiles[MP_THEME_MAX] = {
    {.id = 0,
     .name = "MinPocket Default",
     .colors = {0x24283b, 0x1f2335, 0xc0caf5, 0x97a8d3, 0x7dcfff, 0xc0caf5,
                0x151827, 0x303b58, 0x414868, 0x414868, 0x151827, 0x8289a9,
                0x9ece6a, 0xe0af68, 0xf7768e, 0x7aa2f7, 0x090c16, 0x202436,
                0x1b1e2e, 0xc0caf5, 0x1b1e2e, 0x565f85, 0x567eaa, 0x30364f},
     .metrics = {0, 60, 288, 80, 52, 6, 8, 0, 3, 50, 32, 72, 32, 24, 24, 3, 52,
                 48},
     .recommended_font = 0,
     .recommended_icons = 0}};
static unsigned loaded[MP_THEME_MAX] = {1};
static _Atomic unsigned selected, explicit_theme;
static _Atomic uint64_t generation = 1, next_policy, next_catalog;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static uint64_t now_ms(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t))
    return 0;
  return (uint64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}
static uint32_t le32(const unsigned char *p) {
  return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 |
         (uint32_t)p[3] << 24;
}
static uint32_t crc32(const unsigned char *p, unsigned n) {
  uint32_t c = ~0u;
  while (n--) {
    c ^= *p++;
    for (unsigned b = 0; b < 8; b++)
      c = (c >> 1) ^ ((0u - (c & 1)) & 0xedb88320u);
  }
  return ~c;
}
int mp_theme_read_file(const char *path, mp_theme_profile *out) {
  enum { BYTES = 64 + (MP_TC_COUNT + MP_TM_COUNT + 2) * 4 };
  unsigned char data[BYTES];
  if (!path || !out) {
    errno = EINVAL;
    return -1;
  }
  int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  if (fd < 0)
    return -1;
  struct stat st;
  int ok = !fstat(fd, &st) && mp_theme_file_safe(fd,&st) &&
           st.st_size == BYTES;
  unsigned at = 0;
  while (ok && at < BYTES) {
    ssize_t n = read(fd, data + at, BYTES - at);
    if (n < 0 && errno == EINTR)
      continue;
    if (n <= 0) {
      ok = 0;
      break;
    }
    at += (unsigned)n;
  }
  close(fd);
  if (!ok || memcmp(data, "MPTHEME1", 8) || le32(data + 8) != 1 ||
      le32(data + 12) >= MP_THEME_MAX || le32(data + 16) != BYTES ||
      le32(data + 20) != crc32(data + 24, BYTES - 24) ||
      !memchr(data + 24, 0, 40) || !data[24])
    goto invalid;
  mp_theme_profile p = {.id = le32(data + 12)};
  memcpy(p.name, data + 24, 40);
  for (unsigned i = 0; i < 40 && p.name[i]; i++)
    if ((unsigned char)p.name[i] < 32 || (unsigned char)p.name[i] > 126)
      goto invalid;
  at = 64;
  for (unsigned i = 0; i < MP_TC_COUNT; i++, at += 4) {
    p.colors[i] = le32(data + at);
    if (p.colors[i] > 0xffffff)
      goto invalid;
  }
  static const unsigned minimum[MP_TM_COUNT] = {
      0, 48, 240, 64, 40, 2, 6, 0, 2, 20, 12, 48, 16, 12, 12, 2, 35, 40};
  static const unsigned maximum[MP_TM_COUNT] = {
      3, 88, 340, 100, 56, 8, 16, 12, 3, 64, 48, 72, 40, 32, 32, 4, 65, 64};
  for (unsigned i = 0; i < MP_TM_COUNT; i++, at += 4) {
    p.metrics[i] = le32(data + at);
    if (p.metrics[i] < minimum[i] || p.metrics[i] > maximum[i])
      goto invalid;
  }
  p.recommended_font = le32(data + at);
  p.recommended_icons = le32(data + at + 4);
  if (p.recommended_font >= 38 || p.recommended_icons >= 37)
    goto invalid;
  /* Protected semantic error colors and readable foreground/background pairs.
   */
  if (p.colors[MP_TC_TEXT] == p.colors[MP_TC_BACKGROUND] ||
      p.colors[MP_TC_FOCUS_BG] == p.colors[MP_TC_FOCUS_TEXT] ||
      p.colors[MP_TC_DANGER] == p.colors[MP_TC_BACKGROUND] ||
      (p.colors[MP_TC_DANGER]>>16&255) <= (p.colors[MP_TC_DANGER]>>8&255) ||
      (p.colors[MP_TC_DANGER]>>16&255) <= (p.colors[MP_TC_DANGER]&255))
    goto invalid;
  *out = p;
  return 0;
invalid:
  errno = EINVAL;
  return -1;
}
static int load(unsigned id) {
  if (id >= MP_THEME_MAX) {
    errno = EINVAL;
    return -1;
  }
  if (loaded[id])
    return 0;
  char path[256];
  mp_theme_profile p;
  snprintf(path, sizeof path, MP_THEME_USER_ROOT "/%u/theme.mpt", id);
  if (mp_theme_read_file(path, &p)) {
    snprintf(path, sizeof path, MP_THEME_ASSET_ROOT "/%u.mpt", id);
    if (mp_theme_read_file(path, &p)) return -1;
  }
  if(p.id!=id)return -1;
  profiles[id] = p;
  loaded[id] = 1;
  return 0;
}
static int activate(unsigned id) {
  pthread_mutex_lock(&lock);
  int rc = load(id);
  if (!rc && selected != id) {
    selected = id;
    generation++;
  }
  pthread_mutex_unlock(&lock);
  return rc;
}
int mp_theme_configure(unsigned id) {
  int rc = activate(id);
  if (!rc)
    explicit_theme = 1;
  return rc;
}
int mp_theme_refresh(void) {
  if (explicit_theme)
    return 0;
  uint64_t now = now_ms();
  if (now < next_policy)
    return 0;
  next_policy = now + 250;
  int fd = open(MP_THEME_TEST_POLICY, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
  if (fd < 0)
    return 0;
  struct stat st;
  char text[64] = {0};
  ssize_t n = -1;
  if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_uid == 0 &&
      !(st.st_mode & 0022) && st.st_size > 0 && st.st_size < 64)
    n = read(fd, text, 63);
  close(fd);
  unsigned version, id;
  char extra;
  if (n <= 0 || memchr(text, 0, (size_t)n) ||
      sscanf(text, "%u %u %c", &version, &id, &extra) != 2 || version != 1)
    return 0;
  uint64_t before = generation;
  return !activate(id) && before != generation;
}
const mp_theme_profile *mp_theme_get(void) {
  (void)mp_theme_refresh();
  return &profiles[atomic_load(&selected)];
}
uint64_t mp_theme_generation(void) {
  (void)mp_theme_refresh();
  return generation;
}
uint32_t mp_theme_color(enum mp_theme_role role) {
  return (unsigned)role < MP_TC_COUNT ? mp_theme_get()->colors[role] : 0;
}
unsigned mp_theme_metric(enum mp_theme_metric metric) {
  return (unsigned)metric < MP_TM_COUNT ? mp_theme_get()->metrics[metric] : 0;
}
static void catalog(void) {
  uint64_t now = now_ms();
  if (now < next_catalog)
    return;
  next_catalog = now + 1000;
  pthread_mutex_lock(&lock);
  for (unsigned i = 1; i < MP_THEME_MAX; i++)
    (void)load(i);
  pthread_mutex_unlock(&lock);
}
unsigned mp_theme_count(void) {
  catalog();
  unsigned count = 0;
  pthread_mutex_lock(&lock);
  for (unsigned i = 0; i < MP_THEME_MAX; i++)
    count += loaded[i] != 0;
  pthread_mutex_unlock(&lock);
  return count;
}
unsigned mp_theme_at(unsigned index) {
  catalog();
  unsigned id = 0;
  pthread_mutex_lock(&lock);
  for (unsigned i = 0; i < MP_THEME_MAX; i++)
    if (loaded[i] && index-- == 0) {
      id = i;
      break;
    }
  pthread_mutex_unlock(&lock);
  return id;
}
const char *mp_theme_name(unsigned id) {
  if (id >= MP_THEME_MAX)
    return profiles[0].name;
  catalog();
  pthread_mutex_lock(&lock);
  const char *name = loaded[id] ? profiles[id].name : profiles[0].name;
  pthread_mutex_unlock(&lock);
  return name;
}
