// SPDX-License-Identifier: GPL-2.0-only
#define _GNU_SOURCE
#include "status.h"
#include "boot-profile.h"
#include "dev-network.h"
#include "system-settings.h"
#include "library-paths.h"
#include "storage-layout.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <time.h>
#include <glob.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <stdio.h>
#include <string.h>
#include <sys/mount.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <sys/klog.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#define RUN MP_SYSTEM_RUN

void mp1_counter_sample(uint64_t *counter, uint64_t *frequency)
{
#if defined(__aarch64__)
    __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r" (*counter));
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r" (*frequency));
#else
    /* Non-AArch64 host builds have no MP1 hardware counter. */
    *counter = 0;
    *frequency = 0;
#endif
}

void mp1_launcher_report(const struct mp1_boot_profile *p, const struct mp1_display_profile *d)
{
    FILE *file = fopen("/run/minpocket-launcher-profile", "w");
    if (!file)
        return;
#define PHASE(label, a, b) fprintf(file, label " us=%llu\n", \
        (unsigned long long)(((b) - (a)) / 1000))
    fprintf(file, "Launcher entry us=%llu\n", (unsigned long long)(p->entry / 1000));
    PHASE("Devtmpfs mount", p->entry, p->devtmpfs);
    PHASE("Saved Home load and decode", p->home_start, p->home_ready);
    PHASE("DRM open and first buffer", p->drm_start, p->drm_ready);
    PHASE("Draw first menu", p->draw_start, p->drawn);
    PHASE("First modeset", p->drawn, p->modeset);
    PHASE("Confirm first refresh", p->modeset, p->refresh);
    PHASE("Post-first CPU boost handling", p->refresh, p->boost_released);
    PHASE("Wait second refresh", p->boost_released, p->second_refresh);
    PHASE("Post-second proc sysfs and hostname", p->second_refresh, p->interfaces);
    PHASE("Launcher total", p->entry, p->refresh);
    PHASE("Launcher to second refresh", p->entry, p->second_refresh);
#undef PHASE
    fprintf(file, "DRM attempts=%u modeset attempts=%u\n", p->drm_attempts, p->modeset_attempts);
    fprintf(file, "Refresh sequences first=%u second=%u\n", p->first_sequence, p->second_sequence);
    fprintf(file, "DRM detail us open=%llu master=%llu discovery=%llu allocation=%llu "
            "framebuffer=%llu map_ioctl=%llu mmap=%llu\n",
            (unsigned long long)(d->open / 1000), (unsigned long long)(d->master / 1000),
            (unsigned long long)(d->discovery / 1000), (unsigned long long)(d->allocation / 1000),
            (unsigned long long)(d->framebuffer / 1000), (unsigned long long)(d->map_ioctl / 1000),
            (unsigned long long)(d->mmap / 1000));
    fclose(file);
}

static int dev_network_address(char address[INET_ADDRSTRLEN]);

void mp1_dev_network_read(struct mp1_dev_network *network)
{
    *network = (struct mp1_dev_network){0};
    FILE *file = fopen(RUN "/network-state", "r");
    if (!file) {
        /* Keep saved switches visible when the controller fails. No invented
         * Running status; requests still use the FIFO and report failures. */
        if(!mp_setting_read(MP_DATA_ROOT MP_DATA_SETTINGS,MP_SETTING_SSH,&network->ssh)){
            network->available=1;
            (void)mp_setting_read(MP_DATA_ROOT MP_DATA_SETTINGS,MP_SETTING_WIFI,&network->wifi);
            network->wifi_sleep_available=!mp_setting_read(MP_DATA_ROOT MP_DATA_SETTINGS,MP_SETTING_WIFI_SLEEP,&network->wifi_sleep);
            network->wifi_sleep_applied=-1;
            snprintf(network->ssh_error,sizeof network->ssh_error,"Network service is unavailable. SSH cannot be started.");
            if(network->wifi)dev_network_address(network->address);
        }
        return;
    }
    int wifi, ssh, ssh_running,sleep=0,applied=-1;char line[512];
    int fields=fgets(line,sizeof line,file)?sscanf(line,"%d %d %d %d %d",&wifi,&ssh,&ssh_running,&sleep,&applied):0;
    if(fields==5){
        if(fgets(network->ssh_error,sizeof network->ssh_error,file))network->ssh_error[strcspn(network->ssh_error,"\r\n")]=0;
        if(fgets(network->wifi_sleep_error,sizeof network->wifi_sleep_error,file))network->wifi_sleep_error[strcspn(network->wifi_sleep_error,"\r\n")]=0;
    }
    fclose(file);
    if ((fields != 3&&fields != 5) || (wifi != 0 && wifi != 1) || (ssh != 0 && ssh != 1) ||
        (ssh_running != 0 && ssh_running != 1))
        return;
    network->available = 1;
    network->wifi = wifi;
    network->ssh = ssh;
    network->ssh_running = ssh_running;
    network->wifi_sleep_available=fields==5&&(sleep==0||sleep==1)&&applied>=-1&&applied<=1;
    network->wifi_sleep=sleep;network->wifi_sleep_applied=applied;
    for(char *p=network->ssh_error;*p;p++)if((unsigned char)*p<32)*p=' ';
    for(char *p=network->wifi_sleep_error;*p;p++)if((unsigned char)*p<32)*p=' ';
    if (wifi)
        dev_network_address(network->address);
}

static int dev_network_address(char address[INET_ADDRSTRLEN])
{
    int fd = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0)
        return 0;
    struct ifreq request = {.ifr_name = "wlan0"};
    int present = !ioctl(fd, SIOCGIFADDR, &request);
    if (present && address) {
        struct sockaddr_in value;
        memcpy(&value, &request.ifr_addr, sizeof value);
        inet_ntop(AF_INET, &value.sin_addr, address, INET_ADDRSTRLEN);
    }
    close(fd);
    return present;
}

int mp1_dev_network_ready(void)
{
    return dev_network_address(NULL);
}

static int dev_network_request(const char *command)
{
    int fd = open(RUN "/network-control", O_RDWR | O_NONBLOCK | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0)
        return -1;
    struct stat info;
    size_t size = strlen(command);
    int ok = !fstat(fd, &info) && S_ISFIFO(info.st_mode) && write(fd, command, size) == (ssize_t)size;
    close(fd);
    return ok ? 0 : -1;
}

int mp1_dev_network_set(int ssh, int enabled)
{
    const char *command = ssh ? (enabled ? "ssh on\n" : "ssh off\n")
                              : (enabled ? "wifi on\n" : "wifi off\n");
    return dev_network_request(command);
}

int mp1_dev_network_link(int ready)
{
    return dev_network_request(ready ? "link up\n" : "link down\n");
}

int mp1_dev_network_sleep_set(int enabled)
{return dev_network_request(enabled?"wifi-sleep on\n":"wifi-sleep off\n");}

int mp1_dev_network_suspend(void)
{
    const char *path = RUN "/network-suspend-ready";
    if (access(RUN "/network-control", F_OK) && errno == ENOENT)
        return 0;
    char command[48];
    unsigned long long token = (unsigned long long)mp1_boot_ns();
    snprintf(command, sizeof command, "suspend %llu\n", token);
    if (dev_network_request(command))
        return -1;
    const struct timespec pause = {.tv_nsec = 10000000};
    for (unsigned attempt = 0; attempt < 50; ++attempt) {
        FILE *file = fopen(path, "r");
        if (file) {
            unsigned long long received;
            int fields = fscanf(file, "%llu", &received);
            fclose(file);
            if (fields == 1 && received == token)
                return 0;
        }
        nanosleep(&pause, NULL);
    }
    errno = ETIMEDOUT;
    return -1;
}

void mp1_dev_network_wake(void)
{
    (void)dev_network_request("wake\n");
}

static void report_refresh(const struct mp1_boot_profile *profile)
{
    FILE *report = fopen("/run/minpocket-boot-report", "w");
    if (!report)
        return;
    uint64_t counter = profile->first_counter, frequency = profile->frequency;
    long linux_ms = profile->refresh / 1000000;
    fprintf(report, "Linux to display refresh %ld ms\n", linux_ms);
    fprintf(report, "Linux to second refresh %llu ms\n",
            (unsigned long long)(profile->second_refresh / 1000000));
    FILE *chosen = fopen("/sys/firmware/devicetree/base/chosen/minpocket,boot-counter", "rb");
    uint32_t words[6];
    if (chosen && fread(words, sizeof words[0], 6, chosen) == 6) {
        uint64_t entry = ((uint64_t)ntohl(words[0]) << 32) | ntohl(words[1]);
        uint64_t handoff = ((uint64_t)ntohl(words[2]) << 32) | ntohl(words[3]);
        uint64_t rate = ((uint64_t)ntohl(words[4]) << 32) | ntohl(words[5]);
        if (rate && rate == frequency && entry && entry <= handoff &&
            handoff <= counter && counter - entry < rate * 60) {
            fprintf(report, "U-Boot entry to handoff %llu ms\n",
                    (unsigned long long)((handoff - entry) * 1000 / rate));
            fprintf(report, "U-Boot entry to refresh %llu ms\n",
                    (unsigned long long)((counter - entry) * 1000 / rate));
            fprintf(report, "U-Boot entry to second refresh %llu ms\n",
                    (unsigned long long)((profile->second_counter - entry) * 1000 / rate));
        }
    }
    if (chosen)
        fclose(chosen);
    fclose(report);
}

void mp1_boot_reports(const struct mp1_boot_profile *profile, const struct mp1_display_profile *display)
{
    if (fork() != 0)
        return;
    report_refresh(profile);
    mp1_launcher_report(profile, display);
    _exit(0);
}

void mp1_dev_usb_visible(const char *phase, unsigned long long protected_ns,
                         unsigned long long visible_ns)
{
    const char *temp="/run/.minpocket-usb-visible";
    int fd=open(temp,O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
    if(fd<0) return;
    char boot[40]={0}; int identity=open("/proc/sys/kernel/random/boot_id",O_RDONLY|O_CLOEXEC);
    ssize_t bytes=identity>=0?read(identity,boot,sizeof boot-1):-1;
    if(identity>=0)close(identity);
    if(bytes!=37||boot[36]!='\n'){close(fd);unlink(temp);return;}
    boot[36]=0;
    int n=dprintf(fd,"MPUSB1 %s %llu %llu %s\n",phase,protected_ns,visible_ns,boot);
    if(close(fd) || n<=0 || rename(temp,"/run/minpocket-usb-visible")) unlink(temp);
}
