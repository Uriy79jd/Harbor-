/* /proc and /sys: made up when somebody looks. */
#include "kernel.h"
#include <stdio.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <sys/sysctl.h>
#else
#include <sys/sysinfo.h>
#endif

/* What stays the same, or is only remembered. Folders follow from the names. */
#define INPUT "/sys/devices/virtual/input/input"
static struct { const char *path, *text; char *now; } fixed[] = {
    { "/sys/devices/platform/harbor/uevent", "DRIVER=harbor\nOF_NAME=gpu\nOF_FULLNAME=/harbor\nOF_COMPATIBLE_0=harbor,screen\nOF_COMPATIBLE_N=1\nMODALIAS=of:Ngpu\n" },
    { "/sys/devices/platform/harbor/drm/card0/uevent", "MAJOR=226\nMINOR=0\nDEVNAME=dri/card0\nDEVTYPE=drm_minor\n" },
    { "/sys/devices/platform/harbor/drm/renderD128/uevent", "MAJOR=226\nMINOR=128\nDEVNAME=dri/renderD128\nDEVTYPE=drm_minor\n" },
    { INPUT "0/uevent", "PRODUCT=6/4842/1/1\nNAME=\"Harbor touch screen\"\nPHYS=\"harbor/input0\"\nPROP=2\nEV=b\nKEY=400 0 0 0 0 0\nABS=260800000000003\n" }, { INPUT "0/name", "Harbor touch screen\n" },
    { INPUT "0/event0/uevent", "MAJOR=13\nMINOR=64\nDEVNAME=input/event0\n" }, { INPUT "0/event0/dev", "13:64\n" },
    { INPUT "1/uevent", "PRODUCT=6/4842/2/1\nNAME=\"Harbor buttons\"\nPHYS=\"harbor/input1\"\nPROP=0\nEV=3\nKEY=1 0 0 0 0 0 0 0 100040000000 1c000000000000 0\n" }, { INPUT "1/name", "Harbor buttons\n" },
    { INPUT "1/event1/uevent", "MAJOR=13\nMINOR=65\nDEVNAME=input/event1\n" }, { INPUT "1/event1/dev", "13:65\n" },
    { "/proc/version", "Linux version 6.6.101 (harbor) #1 SMP PREEMPT\n" },
    { "/proc/cmdline", "loglevel=4 init=init ohos.boot.hardware=emulator ohos.boot.timeout_ratio=1 ohos.boot.appfreeze_ratio=1\n" },
    { "/proc/filesystems", "nodev\tsysfs\nnodev\ttmpfs\nnodev\tproc\n\text4\n" },
    { "/proc/loadavg", "1.00 1.00 1.00 1/500 1000\n" },
    { "/proc/swaps", "Filename\t\t\t\tType\t\tSize\t\tUsed\t\tPriority\n" },
    { "/proc/modules", "" }, { "/proc/interrupts", "" }, { "/proc/diskstats", "" }, { "/proc/partitions", "major minor  #blocks  name\n" }, { "/proc/devices", "Character devices:\n\nBlock devices:\n" },
    { "/proc/vmstat", "nr_free_pages 100000\npgpgin 0\npgpgout 0\npswpin 0\npswpout 0\npgfault 0\npgmajfault 0\n" },
    { "/proc/zoneinfo", "" }, { "/proc/buddyinfo", "" }, { "/proc/slabinfo", "" }, { "/proc/vmallocinfo", "" }, { "/proc/pagetypeinfo", "" },
    { "/proc/sysrq-trigger", "" }, { "/proc/softirqs", "" },
    { "/proc/sys/kernel/random/boot_id", "5b8f0f8a-7a8e-4d8c-9d0c-3a6f2f9b1c11\n" },
    { "/proc/sys/kernel/random/entropy_avail", "256\n" }, { "/proc/sys/kernel/random/poolsize", "256\n" },
    { "/proc/sys/kernel/hostname", "localhost\n" }, { "/proc/sys/kernel/domainname", "(none)\n" }, { "/proc/sys/kernel/osrelease", "6.6.101\n" }, { "/proc/sys/kernel/ostype", "Linux\n" },
    { "/proc/sys/kernel/pid_max", "4194304\n" }, { "/proc/sys/kernel/threads-max", "31000\n" }, { "/proc/sys/kernel/panic", "5\n" }, { "/proc/sys/kernel/panic_on_oops", "0\n" }, { "/proc/sys/kernel/printk", "4\t4\t1\t7\n" },
    { "/proc/sys/kernel/printk_devkmsg", "on\n" }, { "/proc/sys/kernel/kptr_restrict", "2\n" }, { "/proc/sys/kernel/dmesg_restrict", "1\n" }, { "/proc/sys/kernel/perf_event_paranoid", "3\n" }, { "/proc/sys/kernel/perf_event_max_sample_rate", "100000\n" },
    { "/proc/sys/kernel/perf_cpu_time_max_percent", "25\n" }, { "/proc/sys/kernel/perf_event_mlock_kb", "516\n" }, { "/proc/sys/kernel/core_pattern", "core\n" }, { "/proc/sys/kernel/randomize_va_space", "2\n" }, { "/proc/sys/kernel/sysrq", "0\n" }, { "/proc/sys/kernel/cap_last_cap", "40\n" },
    { "/proc/sys/kernel/sched_rt_runtime_us", "950000\n" }, { "/proc/sys/kernel/sched_rt_period_us", "1000000\n" }, { "/proc/sys/kernel/sched_child_runs_first", "0\n" }, { "/proc/sys/kernel/hung_task_timeout_secs", "0\n" },
    { "/proc/sys/vm/overcommit_memory", "1\n" }, { "/proc/sys/vm/max_map_count", "1048576\n" }, { "/proc/sys/vm/swappiness", "60\n" }, { "/proc/sys/vm/min_free_kbytes", "8000\n" }, { "/proc/sys/vm/page-cluster", "3\n" }, { "/proc/sys/vm/mmap_min_addr", "32768\n" },
    { "/proc/sys/vm/drop_caches", "0\n" }, { "/proc/sys/vm/dirty_ratio", "20\n" }, { "/proc/sys/vm/dirty_background_ratio", "10\n" }, { "/proc/sys/vm/watermark_scale_factor", "10\n" }, { "/proc/sys/vm/extra_free_kbytes", "0\n" }, { "/proc/sys/vm/vfs_cache_pressure", "100\n" },
    { "/proc/sys/vm/dirty_writeback_centisecs", "500\n" }, { "/proc/sys/vm/dirty_expire_centisecs", "3000\n" }, { "/proc/sys/vm/mmap_rnd_bits", "18\n" },
    { "/proc/sys/fs/file-max", "400000\n" }, { "/proc/sys/fs/nr_open", "1048576\n" }, { "/proc/sys/fs/file-nr", "1000\t0\t400000\n" }, { "/proc/sys/fs/pipe-max-size", "1048576\n" }, { "/proc/sys/fs/suid_dumpable", "0\n" }, { "/proc/sys/fs/protected_hardlinks", "1\n" }, { "/proc/sys/fs/protected_symlinks", "1\n" },
    { "/proc/sys/fs/inotify/max_queued_events", "16384\n" }, { "/proc/sys/fs/inotify/max_user_instances", "8192\n" }, { "/proc/sys/fs/inotify/max_user_watches", "65536\n" }, { "/proc/sys/fs/epoll/max_user_watches", "200000\n" },
    { "/proc/sys/net/core/somaxconn", "4096\n" }, { "/proc/sys/net/core/rmem_max", "8388608\n" }, { "/proc/sys/net/core/wmem_max", "8388608\n" }, { "/proc/sys/net/core/rmem_default", "212992\n" }, { "/proc/sys/net/core/wmem_default", "212992\n" }, { "/proc/sys/net/core/xfrm_acq_expires", "30\n" },
    { "/proc/sys/net/unix/max_dgram_qlen", "600\n" }, { "/proc/sys/net/ipv4/ip_forward", "0\n" }, { "/proc/sys/net/ipv4/ping_group_range", "0\t2147483647\n" }, { "/proc/sys/net/ipv4/tcp_rmem", "4096\t131072\t6291456\n" }, { "/proc/sys/net/ipv4/tcp_wmem", "4096\t16384\t4194304\n" },
    { "/proc/sys/net/ipv4/ip_local_port_range", "32768\t60999\n" }, { "/proc/sys/net/ipv4/tcp_congestion_control", "cubic\n" }, { "/proc/sys/net/ipv4/conf/all/forwarding", "0\n" }, { "/proc/sys/net/ipv6/conf/all/disable_ipv6", "0\n" }, { "/proc/sys/net/ipv6/conf/all/forwarding", "0\n" }, { "/proc/sys/net/ipv6/conf/default/disable_ipv6", "0\n" },
    { "/proc/net/dev", "Inter-|   Receive                                                |  Transmit\n face |bytes    packets errs drop fifo frame compressed multicast|bytes    packets errs drop fifo colls carrier compressed\n    lo:       0       0    0    0    0     0          0         0        0       0    0    0    0     0       0          0\n  eth0:       0       0    0    0    0     0          0         0        0       0    0    0    0     0       0          0\n" },
    { "/proc/net/arp", "IP address       HW type     Flags       HW address            Mask     Device\n" }, { "/proc/net/route", "Iface\tDestination\tGateway \tFlags\tRefCnt\tUse\tMetric\tMask\t\tMTU\tWindow\tIRTT\n" },
    { "/proc/net/if_inet6", "00000000000000000000000000000001 01 80 10 80       lo\n" }, { "/proc/net/unix", "Num       RefCount Protocol Flags    Type St Inode Path\n" }, { "/proc/net/tcp", "  sl  local_address rem_address   st tx_queue rx_queue tr tm->when retrnsmt   uid  timeout inode\n" }, { "/proc/net/tcp6", "  sl  local_address                         remote_address\n" }, { "/proc/net/udp", "  sl  local_address rem_address\n" }, { "/proc/net/udp6", "  sl  local_address\n" }, { "/proc/net/netstat", "" }, { "/proc/net/snmp", "" }, { "/proc/net/ipv6_route", "" },
    { "/proc/pressure/memory", "some avg10=0.00 avg60=0.00 avg300=0.00 total=0\nfull avg10=0.00 avg60=0.00 avg300=0.00 total=0\n" }, { "/proc/pressure/cpu", "some avg10=0.00 avg60=0.00 avg300=0.00 total=0\n" }, { "/proc/pressure/io", "some avg10=0.00 avg60=0.00 avg300=0.00 total=0\nfull avg10=0.00 avg60=0.00 avg300=0.00 total=0\n" },
    { "/sys/power/state", "freeze mem\n" }, { "/sys/power/wake_lock", "" }, { "/sys/power/wake_unlock", "" }, { "/sys/power/wakeup_count", "1\n" }, { "/sys/power/autosleep", "off\n" }, { "/sys/power/mem_sleep", "[s2idle]\n" },
    { "/sys/kernel/mm/transparent_hugepage/enabled", "always madvise [never]\n" }, { "/sys/kernel/mm/transparent_hugepage/hpage_pmd_size", "33554432\n" }, { "/sys/kernel/notes", "" }, { "/sys/kernel/uevent_seqnum", "1\n" },
    { "/sys/fs/cgroup/cgroup.controllers", "" }, { "/sys/module/binder/parameters/debug_mask", "7\n" }, { "/sys/bus/platform/uevent", "" }, { "/sys/bus/usb/uevent", "" }, { "/sys/block/none", "" },
    { "/sys/class/thermal/thermal_zone0/type", "battery\n" }, { "/sys/class/thermal/thermal_zone0/temp", "30000\n" },
    { "/sys/class/power_supply/battery/type", "Battery\n" }, { "/sys/class/power_supply/battery/capacity", "80\n" }, { "/sys/class/power_supply/battery/status", "Discharging\n" }, { "/sys/class/power_supply/battery/health", "Good\n" }, { "/sys/class/power_supply/battery/present", "1\n" }, { "/sys/class/power_supply/battery/voltage_now", "4000000\n" }, { "/sys/class/power_supply/battery/temp", "300\n" }, { "/sys/class/power_supply/battery/technology", "Li-ion\n" }, { "/sys/class/power_supply/battery/current_now", "-200000\n" },
    { "/sys/class/power_supply/battery/uevent", "POWER_SUPPLY_NAME=battery\nPOWER_SUPPLY_TYPE=Battery\nPOWER_SUPPLY_STATUS=Discharging\nPOWER_SUPPLY_HEALTH=Good\nPOWER_SUPPLY_PRESENT=1\nPOWER_SUPPLY_TECHNOLOGY=Li-ion\nPOWER_SUPPLY_CAPACITY=80\nPOWER_SUPPLY_VOLTAGE_NOW=4000000\nPOWER_SUPPLY_TEMP=300\n" },
    { "/sys/class/power_supply/ac/type", "Mains\n" }, { "/sys/class/power_supply/ac/online", "0\n" },
    { "/sys/class/net/eth0/address", "02:15:b2:00:00:01\n" }, { "/sys/class/net/eth0/mtu", "1500\n" }, { "/sys/class/net/eth0/operstate", "up\n" }, { "/sys/class/net/eth0/carrier", "1\n" }, { "/sys/class/net/eth0/ifindex", "2\n" }, { "/sys/class/net/eth0/type", "1\n" }, { "/sys/class/net/eth0/speed", "1000\n" },
    { "/sys/class/net/lo/address", "00:00:00:00:00:00\n" }, { "/sys/class/net/lo/mtu", "65536\n" }, { "/sys/class/net/lo/operstate", "unknown\n" },
    { "/sys/class/input/event0/device/name", "Harbor touch screen\n" }, { "/sys/class/drm/card0/uevent", "" }, { "/sys/class/graphics/fb0/uevent", "" },
};
#define N_FIXED ((int)LEN(fixed))
static k_lock fixed_l = K_LOCK_INIT;

static int cpus(void) { static int n; if (!n) n = (int)sysconf(_SC_NPROCESSORS_ONLN); return n; }
static bool is(const char *a, const char *b) { return !strcmp(a, b); }

/* /sys/devices/system/cpu: one folder a core. */
static const char *cpu_text(const char *path, char b[64]) {
    if (strncmp(path, "/sys/devices/system/cpu", 23)) return NULL;
    const char *r = path + 23; int c, n = 0;
    if (is(r, "/online") || is(r, "/possible") || is(r, "/present")) { snprintf(b, 64, "0-%d\n", cpus() - 1); return b; }
    if (is(r, "/kernel_max")) return "31\n";
    if (sscanf(r, "/cpu%d%n", &c, &n) != 1 || c >= cpus()) return NULL;
    r += n;
    static const struct { const char *n, *t; } f[] = { { "/online", "1\n" }, { "/cpu_capacity", "1024\n" }, { "/topology/core_id", NULL }, { "/topology/physical_package_id", "0\n" }, { "/topology/cluster_id", "0\n" },
        { "/cpufreq/cpuinfo_max_freq", "3780000\n" }, { "/cpufreq/cpuinfo_min_freq", "1000000\n" }, { "/cpufreq/scaling_max_freq", "3780000\n" }, { "/cpufreq/scaling_min_freq", "1000000\n" }, { "/cpufreq/scaling_cur_freq", "2000000\n" }, { "/cpufreq/cpuinfo_cur_freq", "2000000\n" }, { "/cpufreq/scaling_governor", "schedutil\n" }, { "/cpufreq/scaling_available_governors", "schedutil\n" }, { "/cpufreq/scaling_available_frequencies", "1000000 2000000 3780000\n" }, { "/cpufreq/related_cpus", "0\n" }, { "/cpufreq/affected_cpus", "0\n" } };
    for (size_t i = 0; i < LEN(f); i++) if (is(r, f[i].n)) { if (f[i].t) return f[i].t; snprintf(b, 64, "%d\n", c); return b; }
    return NULL;
}
static bool cpu_dir(const char *p) { int c, n = 0; return is(p, "/sys/devices") || is(p, "/sys/devices/system") || is(p, "/sys/devices/system/cpu") || (sscanf(p, "/sys/devices/system/cpu/cpu%d%n", &c, &n) == 1 && c < cpus() && (!p[n] || is(p + n, "/cpufreq") || is(p + n, "/topology"))); }

static const char *const of_process[] = { "status", "stat", "statm", "cmdline", "comm", "maps", "smaps", "smaps_rollup", "mounts", "mountinfo", "exe", "cwd", "root", "fd", "fdinfo", "task", "ns", "oom_score_adj", "oom_score", "oom_adj", "attr", "cgroup", "environ", "limits", "wchan", "io", "loginuid", "sessionid", "timerslack_ns", "auxv", "schedstat", "sched", "sched_group_id", "sched_rtg_ctrl", "sched_init_task_load", "uid_map", "gid_map", "setgroups", "personality", "tokenid", "clear_refs", "coredump_filter" };

/* "/proc/N/rest", also "/proc/N/task/M/rest": the process, with k_tasks held, or NULL. */
static k_process *process_in(const char *path, const char **rest, k_thread **t) {
    int pid, n = 0, tid;
    if (sscanf(path, "/proc/%d%n", &pid, &n) != 1 || (path[n] && path[n] != '/')) return NULL;
    k_process *p = k_process_find(pid);
    if (!p) for (k_process *q = k_processes; q && !p; q = q->next) for (k_thread *x = q->threads; x; x = x->next) if (x->tid == pid) p = q;
    if (!p) return NULL;
    *rest = path + n + (path[n] == '/');
    *t = p->threads;
    for (k_thread *x = p->threads; x; x = x->next) if (x->tid == p->pid) *t = x;
    if (!strncmp(*rest, "task/", 5) && sscanf(*rest + 5, "%d%n", &tid, &n) == 1) {
        k_thread *x = p->threads;
        while (x && x->tid != tid) x = x->next;
        if (!x) return NULL;
        *t = x, *rest += 5 + n, *rest += **rest == '/';
    }
    return p;
}

static void fd_name(k_file *f, char *out, size_t n) {
    if (f->ops == &k_shm_ops) { extern char *k_shm_name(k_file *); const char *name = k_shm_name(f); snprintf(out, n, "%s%s (deleted)", *name == '/' ? "" : "/dev/ashmem/", name); }
    else if (f->path) snprintf(out, n, "%s", f->path);
    else if (is(f->ops->name, "socket") || is(f->ops->name, "pipe")) snprintf(out, n, "%s:[%u]", f->ops->name, (unsigned)((uint64_t)f->p >> 4 & 0xFFFFFFFF));
    else snprintf(out, n, "%s", f->ops->name);
}

/* Links below /sys: a device by its number, and by its kind. */
static const char *const sys_links[][2] = {
    { "/sys/dev/char/13:64", "../../devices/virtual/input/input0/event0" }, { "/sys/dev/char/13:65", "../../devices/virtual/input/input1/event1" },
    { "/sys/class/input/event0", "../../devices/virtual/input/input0/event0" }, { "/sys/class/input/event1", "../../devices/virtual/input/input1/event1" },
    { "/sys/class/input/input0", "../../devices/virtual/input/input0" }, { "/sys/class/input/input1", "../../devices/virtual/input/input1" },
    { "/sys/dev/char/226:0", "../../devices/platform/harbor/drm/card0" }, { "/sys/dev/char/226:128", "../../devices/platform/harbor/drm/renderD128" },
    { "/sys/devices/platform/harbor/drm/card0/device", "../../../harbor" }, { "/sys/devices/platform/harbor/drm/renderD128/device", "../../../harbor" },
    { "/sys/devices/platform/harbor/subsystem", "../../../bus/platform" },
    { INPUT "0/subsystem", "../../../../class/input" }, { INPUT "1/subsystem", "../../../../class/input" }, { INPUT "0/event0/subsystem", "../../../../../class/input" }, { INPUT "1/event1/subsystem", "../../../../../class/input" },
};

int k_proc_kind(const char *path, char *link, size_t cap) {
    char b[64];
    if (is(path, "/proc") || is(path, "/sys")) return 'd';
    if (is(path, "/proc/self")) { snprintf(link, cap, "%d", k_self() ? PROC->pid : 1); return 'l'; }
    if (is(path, "/proc/thread-self")) { snprintf(link, cap, "%d/task/%d", PROC->pid, k_self()->tid); return 'l'; }
    if (is(path, "/proc/mounts")) { snprintf(link, cap, "self/mounts"); return 'l'; }
    if (is(path, "/proc/meminfo") || is(path, "/proc/cpuinfo") || is(path, "/proc/stat") || is(path, "/proc/uptime") || is(path, "/proc/sys/kernel/random/uuid")) return 'f';
    if (cpu_text(path, b)) return 'f';
    if (cpu_dir(path)) return 'd';
    size_t l = strlen(path);
    for (size_t i = 0; i < LEN(sys_links); i++) if (!strncmp(sys_links[i][0], path, l)) { if (!sys_links[i][0][l]) { snprintf(link, cap, "%s", sys_links[i][1]); return 'l'; } if (sys_links[i][0][l] == '/') return 'd'; }
    for (int i = 0; i < N_FIXED; i++) if (!strncmp(fixed[i].path, path, l)) { if (!fixed[i].path[l]) return 'f'; if (fixed[i].path[l] == '/') return 'd'; }
    if (path[1] != 'p') return 0;
    int kind = 0; const char *r; k_thread *t;
    lock(&k_tasks);
    k_process *p = process_in(path, &r, &t);
    if (p) {
        size_t n = strcspn(r, "/");
        if (!*r) kind = 'd';
        else for (size_t i = 0; i < LEN(of_process) && !kind; i++) {
            const char *o = of_process[i];
            if (strlen(o) != n || strncmp(o, r, n)) continue;
            bool dir = is(o, "fd") || is(o, "fdinfo") || is(o, "task") || is(o, "attr") || is(o, "ns");
            if (!r[n]) kind = dir ? 'd' : is(o, "exe") || is(o, "cwd") || is(o, "root") ? 'l' : 'f';
            else if (is(o, "fd") || is(o, "fdinfo")) {
                int fd = atoi(r + n + 1);
                lock(&p->files_l);
                if (r[n + 1] >= '0' && r[n + 1] <= '9' && fd < p->nfd && p->fd[fd]) { kind = is(o, "fd") ? 'l' : 'f'; if (kind == 'l' && link) fd_name(p->fd[fd], link, cap); }
                unlock(&p->files_l);
            } else if (is(o, "attr")) kind = is(r + n + 1, "current") || is(r + n + 1, "exec") || is(r + n + 1, "fscreate") || is(r + n + 1, "keycreate") || is(r + n + 1, "sockcreate") || is(r + n + 1, "prev") ? 'f' : 0;
            else if (is(o, "ns")) { kind = 'l'; snprintf(link, cap, "%s:[%u]", r + n + 1, 4026531836u); }
        }
        if (kind == 'l' && !strncmp(r, "exe", 3)) snprintf(link, cap, "%s", p->exe ? p->exe : "");
        if (kind == 'l' && !strncmp(r, "cwd", 3)) snprintf(link, cap, "%s", p->cwd);
        if (kind == 'l' && !strncmp(r, "root", 4)) snprintf(link, cap, "/");
    }
    unlock(&k_tasks);
    return kind;
}

int k_proc_list(const char *path, void (*add)(void *, char, const char *), void *arg) {
    size_t l = strlen(path); char b[32];
    for (int i = 0; i < N_FIXED; i++) {
        const char *f = fixed[i].path;
        if (strncmp(f, path, l) || f[l] != '/') continue;
        size_t n = strcspn(f + l + 1, "/"); char name[256];
        snprintf(name, sizeof name, "%.*s", (int)n, f + l + 1);
        add(arg, f[l + 1 + n] ? 'd' : 'f', name);
    }
    for (size_t i = 0; i < LEN(sys_links); i++) {
        const char *f = sys_links[i][0];
        if (strncmp(f, path, l) || f[l] != '/') continue;
        size_t n = strcspn(f + l + 1, "/"); char name[64];
        snprintf(name, sizeof name, "%.*s", (int)n, f + l + 1);
        add(arg, f[l + 1 + n] ? 'd' : 'l', name);
    }
    if (is(path, "/sys")) add(arg, 'd', "devices");
    if (is(path, "/sys/devices")) add(arg, 'd', "system");
    if (is(path, "/sys/devices/system")) add(arg, 'd', "cpu");
    if (is(path, "/sys/devices/system/cpu")) { for (int i = 0; i < cpus(); i++) { snprintf(b, sizeof b, "cpu%d", i); add(arg, 'd', b); } add(arg, 'f', "online"), add(arg, 'f', "possible"), add(arg, 'f', "present"); }
    if (path[1] != 'p') return 0;
    if (is(path, "/proc")) {
        static const char *const more[] = { "meminfo", "cpuinfo", "stat", "uptime" };
        for (size_t i = 0; i < LEN(more); i++) add(arg, 'f', more[i]);
        add(arg, 'l', "self"), add(arg, 'l', "thread-self"), add(arg, 'l', "mounts");
        lock(&k_tasks);
        for (k_process *p = k_processes; p; p = p->next) { snprintf(b, sizeof b, "%d", p->pid); add(arg, 'd', b); }
        unlock(&k_tasks);
        return 0;
    }
    lock(&k_tasks);
    const char *r; k_thread *t; k_process *p = process_in(path, &r, &t);
    if (p) {
        if (!*r) for (size_t i = 0; i < LEN(of_process); i++) { const char *o = of_process[i]; add(arg, is(o, "fd") || is(o, "fdinfo") || is(o, "task") || is(o, "attr") || is(o, "ns") ? 'd' : is(o, "exe") || is(o, "cwd") || is(o, "root") ? 'l' : 'f', o); }
        else if (is(r, "task")) for (k_thread *x = p->threads; x; x = x->next) { snprintf(b, sizeof b, "%d", x->tid); add(arg, 'd', b); }
        else if (is(r, "fd") || is(r, "fdinfo")) { lock(&p->files_l); for (int i = 0; i < p->nfd; i++) if (p->fd[i]) { snprintf(b, sizeof b, "%d", i); add(arg, 'l', b); } unlock(&p->files_l); }
        else if (is(r, "attr")) add(arg, 'f', "current"), add(arg, 'f', "exec"), add(arg, 'f', "fscreate");
        else if (is(r, "ns")) { static const char *const n[] = { "mnt", "pid", "net", "ipc", "uts", "user", "cgroup" }; for (size_t i = 0; i < LEN(n); i++) add(arg, 'l', n[i]); }
    }
    unlock(&k_tasks);
    return 0;
}

/* total, and what is still to be had, in KB */
void k_memory_state(uint64_t *total, uint64_t *left) {
#ifdef __APPLE__
    uint64_t t = 0; size_t n = sizeof t; sysctlbyname("hw.memsize", &t, &n, NULL, 0);
    vm_statistics64_data_t v; mach_msg_type_number_t c = HOST_VM_INFO64_COUNT;
    host_statistics64(mach_host_self(), HOST_VM_INFO64, (host_info64_t)&v, &c);
    *total = t / 1024, *left = ((uint64_t)v.free_count + v.inactive_count + v.speculative_count) * (vm_kernel_page_size / 1024);
#else
    struct sysinfo s; sysinfo(&s);
    *total = (uint64_t)s.totalram * s.mem_unit / 1024, *left = (uint64_t)(s.freeram + s.bufferram) * s.mem_unit / 1024;
#endif
}

static uint64_t sum(k_process *p, int kind) {              /* KB: 0 everything, 1 code and files, 2 private and writable */
    uint64_t n = 0; k_memory *m = p->mem;
    if (!m) return 0;
    lock(&m->l);
    for (int i = 0; i < m->n; i++) { k_region *r = &m->r[i]; if (!kind || (kind == 1 ? r->obj && !r->shared : !r->obj && (r->prot & 2))) n += r->len; }
    unlock(&m->l);
    return n / 1024;
}

static void maps(FILE *f, k_process *p, bool more) {
    k_memory *m = p->mem;
    if (!m) return;
    lock(&m->l);
    for (int i = 0; i < m->n; i++) {
        k_region *r = &m->r[i];
        fprintf(f, "%08llx-%08llx %c%c%c%c %08llx %s %-10u %*s%s\n", (unsigned long long)r->at, (unsigned long long)(r->at + r->len), r->prot & 1 ? 'r' : '-', r->prot & 2 ? 'w' : '-', r->prot & 4 ? 'x' : '-', r->shared ? 's' : 'p', (unsigned long long)r->off,
                r->obj || (r->name && *r->name == '/') ? "fd:00" : "00:00", r->obj ? (unsigned)((uint64_t)r->obj >> 4 & 0xFFFFFF) + 1 : 0, r->name ? 16 : 0, "", r->name ? (*r->name == '/' || *r->name == '[' ? r->name : "") : "");
        if (r->name && *r->name != '/' && *r->name != '[') { fseek(f, -1, SEEK_CUR); fprintf(f, "[anon:%s]\n", r->name); }
        if (more) fprintf(f, "Size:           %8llu kB\nKernelPageSize:       16 kB\nMMUPageSize:          16 kB\nRss:            %8llu kB\nPss:            %8llu kB\nShared_Clean:          0 kB\nShared_Dirty:          0 kB\nPrivate_Clean:         0 kB\nPrivate_Dirty:         0 kB\nReferenced:            0 kB\nAnonymous:             0 kB\nSwap:                  0 kB\nSwapPss:               0 kB\n", (unsigned long long)r->len / 1024, (unsigned long long)(r->obj ? r->len / 1024 : 0), (unsigned long long)(r->obj ? r->len / 1024 : 0));
    }
    unlock(&m->l);
}

static char state(k_process *p) { return p->zombie ? 'Z' : p->stopped ? 'T' : 'S'; }
void k_mounts_text(k_process *p, bool info, char **out, size_t *n);

static bool process_text(FILE *f, k_process *p, k_thread *t, const char *r) {
    int tid = t ? t->tid : p->pid; const char *name = t ? t->name : p->comm;
    uint64_t start = p->started / 10000000;
    if (is(r, "status")) {
        fprintf(f, "Name:\t%s\nUmask:\t%04o\nState:\t%c (%s)\nTgid:\t%d\nNgid:\t0\nPid:\t%d\nPPid:\t%d\nTracerPid:\t0\nUid:\t%u\t%u\t%u\t%u\nGid:\t%u\t%u\t%u\t%u\nFDSize:\t%d\nGroups:\t", name, p->umask, state(p), p->zombie ? "zombie" : "sleeping", p->pid, tid, p->ppid, p->uid, p->euid, p->suid, p->euid, p->gid, p->egid, p->sgid, p->egid, p->nfd);
        for (int i = 0; i < p->ngroups; i++) fprintf(f, "%u ", p->groups[i]);
        uint64_t all = sum(p, 0), files = sum(p, 1), own = sum(p, 2), ign = 0, cgt = 0;
        for (int s = 1; s <= 64; s++) if (p->act[s].handler == 1) ign |= 1ull << (s - 1); else if (p->act[s].handler) cgt |= 1ull << (s - 1);
        fprintf(f, "\nNStgid:\t%d\nNSpid:\t%d\nNSpgid:\t%d\nNSsid:\t%d\nVmPeak:\t%8llu kB\nVmSize:\t%8llu kB\nVmLck:\t       0 kB\nVmPin:\t       0 kB\nVmHWM:\t%8llu kB\nVmRSS:\t%8llu kB\nRssAnon:\t%8llu kB\nRssFile:\t%8llu kB\nRssShmem:\t       0 kB\nVmData:\t%8llu kB\nVmStk:\t    8192 kB\nVmExe:\t%8llu kB\nVmLib:\t%8llu kB\nVmPTE:\t     100 kB\nVmSwap:\t       0 kB\nThreads:\t%d\n",
                p->pid, tid, p->pgid, p->sid, (unsigned long long)all, (unsigned long long)all, (unsigned long long)(files / 4 + 4000), (unsigned long long)(files / 4 + 4000), 4000ull, (unsigned long long)files / 4, (unsigned long long)own, (unsigned long long)files, (unsigned long long)files, p->nthreads);
        fprintf(f, "SigQ:\t0/15695\nSigPnd:\t%016llx\nShdPnd:\t%016llx\nSigBlk:\t%016llx\nSigIgn:\t%016llx\nSigCgt:\t%016llx\nCapInh:\t%016llx\nCapPrm:\t%016llx\nCapEff:\t%016llx\nCapBnd:\t000001ffffffffff\nCapAmb:\t%016llx\nNoNewPrivs:\t0\nSeccomp:\t0\nCpus_allowed:\t%x\nCpus_allowed_list:\t0-%d\nvoluntary_ctxt_switches:\t100\nnonvoluntary_ctxt_switches:\t100\n",
                t ? (unsigned long long)t->pending : 0ull, (unsigned long long)p->pending, t ? (unsigned long long)t->blocked : 0ull, (unsigned long long)ign, (unsigned long long)cgt, (unsigned long long)p->caps, (unsigned long long)p->caps, (unsigned long long)p->caps, (unsigned long long)p->caps, (1u << cpus()) - 1, cpus() - 1);
    } else if (is(r, "stat"))
        fprintf(f, "%d (%s) %c %d %d %d 0 -1 4194560 100 0 0 0 10 10 0 0 20 0 %d 0 %llu %llu %llu 18446744073709551615 0 0 0 0 0 0 0 0 0 0 0 0 17 0 0 0 0 0 0 0 0 0 0 0 0 0 0\n", tid, name, state(p), p->ppid, p->pgid, p->sid, p->nthreads, (unsigned long long)start, (unsigned long long)sum(p, 0) * 1024, (unsigned long long)sum(p, 1) / 64);
    else if (is(r, "statm")) fprintf(f, "%llu %llu %llu 1 0 %llu 0\n", (unsigned long long)sum(p, 0) / 16, (unsigned long long)sum(p, 1) / 64, (unsigned long long)sum(p, 1) / 64, (unsigned long long)sum(p, 2) / 16);
    else if (is(r, "cmdline")) { if (p->cmdline_len) fwrite(p->cmdline, 1, p->cmdline_len, f); }
    else if (is(r, "comm")) fprintf(f, "%s\n", name);
    else if (is(r, "maps")) maps(f, p, false);
    else if (is(r, "smaps")) maps(f, p, true);
    else if (is(r, "smaps_rollup")) fprintf(f, "00000000-ffffffff ---p 00000000 00:00 0 [rollup]\nRss:            %8llu kB\nPss:            %8llu kB\nPrivate_Dirty:      4000 kB\nSwapPss:               0 kB\n", (unsigned long long)sum(p, 1) / 4, (unsigned long long)sum(p, 1) / 8 + 4000);
    else if (is(r, "mounts") || is(r, "mountinfo")) { char *b; size_t n; k_mounts_text(p, r[5] == 'i', &b, &n); fwrite(b, 1, n, f); free(b); }
    else if (is(r, "oom_score_adj")) fprintf(f, "%s\n", p->oom);
    else if (is(r, "oom_score") || is(r, "oom_adj") || is(r, "loginuid") || is(r, "sessionid") || is(r, "wchan") || is(r, "sched_group_id") || is(r, "sched_init_task_load") || is(r, "personality")) fprintf(f, "0");
    else if (is(r, "timerslack_ns")) fprintf(f, "50000\n");
    else if (is(r, "tokenid")) fprintf(f, "%llu\n", (unsigned long long)(p->threads ? p->threads->token : 0));
    else if (is(r, "attr/current")) fprintf(f, "u:r:init:s0");
    else if (!strncmp(r, "attr/", 5) || is(r, "environ") || is(r, "auxv") || is(r, "sched") || is(r, "clear_refs") || is(r, "sched_rtg_ctrl")) { }
    else if (is(r, "coredump_filter")) fprintf(f, "00000033\n");
    else if (is(r, "schedstat")) fprintf(f, "1000000 1000000 100\n");
    else if (is(r, "cgroup")) fprintf(f, "0::/\n");
    else if (is(r, "io")) fprintf(f, "rchar: 0\nwchar: 0\nsyscr: 0\nsyscw: 0\nread_bytes: 0\nwrite_bytes: 0\ncancelled_write_bytes: 0\n");
    else if (is(r, "uid_map") || is(r, "gid_map")) fprintf(f, "         0          0 4294967295\n");
    else if (is(r, "setgroups")) fprintf(f, "allow\n");
    else if (is(r, "limits")) fprintf(f, "Limit                     Soft Limit           Hard Limit           Units     \nMax stack size            8388608              unlimited            bytes     \nMax open files            32768                32768                files     \n");
    else if (!strncmp(r, "fdinfo/", 7)) fprintf(f, "pos:\t0\nflags:\t02\nmnt_id:\t1\n");
    else return false;
    return true;
}

/* What is written goes where it belongs when it is written, not when the file is closed. */
typedef struct { char path[256]; char *text; int which; } note_file;
static int64_t note_read(k_file *f, void *to, uint64_t n, int64_t at) {
    note_file *o = f->p; uint64_t from = (uint64_t)(at < 0 ? f->pos : at);
    if (from >= f->size) return 0;
    n = MIN(n, f->size - from);
    memcpy(to, o->text + from, n);
    if (at < 0) f->pos += (int64_t)n;
    return (int64_t)n;
}
static int64_t note_write(k_file *f, const void *p, uint64_t n, int64_t at) {
    note_file *o = f->p; char b[4096];
    uint64_t k = MIN(n, sizeof b - 1);
    memcpy(b, p, k), b[k] = 0;
    if (o->which >= 0 && strstr(fixed[o->which].path, "/uevent")) return (int64_t)n;      /* asks for the device to be announced again */
    if (o->which >= 0) { lock(&fixed_l); free(fixed[o->which].now); fixed[o->which].now = strdup(b); unlock(&fixed_l); return (int64_t)n; }
    b[strcspn(b, "\n")] = 0;
    const char *r; k_thread *t; int64_t e = (int64_t)n;
    lock(&k_tasks);
    k_process *q = process_in(o->path, &r, &t);
    if (!q) e = -L_ESRCH;
    else if (is(r, "oom_score_adj")) snprintf(q->oom, sizeof q->oom, "%s", b);
    else if (is(r, "comm")) { if (t) snprintf(t->name, 16, "%s", b); if (!t || t->tid == q->pid) snprintf(q->comm, 16, "%s", b); }
    unlock(&k_tasks);
    return e;
}
static int64_t note_seek(k_file *f, int64_t off, int how) { int64_t p = off + (how == 1 ? f->pos : how == 2 ? (int64_t)f->size : 0); return p < 0 ? -L_EINVAL : (f->pos = p); }
static void note_stat(k_file *f, struct l_stat *s) { s->mode = 0100644, s->dev = 4; }
static void note_close(k_file *f) { note_file *o = f->p; free(o->text), free(o); }
static const k_ops note_ops = { .name = "proc", .read = note_read, .write = note_write, .seek = note_seek, .stat = note_stat, .close = note_close };

/* A way back to how a process sees the file tree. */
static void ns_stat(k_file *f, struct l_stat *s) { s->mode = 0100444, s->dev = 4, s->ino = (uint64_t)f->p >> 4; }
static void ns_close(k_file *f) { if (f->p) k_names_put(f->p); }
static const k_ops ns_ops = { .name = "ns", .stat = ns_stat, .close = ns_close };
int64_t k_names_enter(int fd) {
    k_file *f = k_fd(fd);
    if (!f) return -L_EBADF;
    if (f->ops == &ns_ops && f->p) { k_names_use(PROC, k_names_hold(f->p)); strcpy(PROC->cwd, "/"); }
    k_put(f);
    return 0;
}

int64_t k_proc_open(const char *path, uint32_t flags, k_file **out) {
    char *text = NULL, b[64]; size_t n = 0; int which = -1; const char *s;
    lock(&k_tasks);
    { const char *r; k_thread *t; k_process *p = process_in(path, &r, &t);
      if (p && !strncmp(r, "fd/", 3)) {     /* the open file itself */
          int fd = atoi(r + 3); k_file *f = NULL;
          lock(&p->files_l); if (fd >= 0 && fd < p->nfd && p->fd[fd]) f = k_hold(p->fd[fd]); unlock(&p->files_l);
          unlock(&k_tasks);
          if (!f) return -L_ENOENT;
          if (f->ops == &k_host_ops && f->path) { int64_t e = k_open(f->path, flags & ~(uint32_t)O_L_NOFOLLOW, 0, out); if (e >= 0) { k_put(f); return e; } }
          *out = f;
          return 0;
      }
      if (p && !strncmp(r, "ns/", 3)) { *out = k_file_new(&ns_ops, is(r + 3, "mnt") && p->names ? k_names_hold(p->names) : NULL, flags); unlock(&k_tasks); return 0; } }
    unlock(&k_tasks);
    FILE *f = open_memstream(&text, &n);
    bool ok = true;
    if (is(path, "/proc/meminfo")) {
        uint64_t total, left; k_memory_state(&total, &left);
        fprintf(f, "MemTotal:       %8llu kB\nMemFree:        %8llu kB\nMemAvailable:   %8llu kB\nBuffers:           10000 kB\nCached:           800000 kB\nSwapCached:            0 kB\nActive:           500000 kB\nInactive:         500000 kB\nActive(anon):     300000 kB\nInactive(anon):   200000 kB\nActive(file):     200000 kB\nInactive(file):   300000 kB\nUnevictable:           0 kB\nMlocked:               0 kB\nSwapTotal:             0 kB\nSwapFree:              0 kB\nDirty:                 0 kB\nWriteback:             0 kB\nAnonPages:        500000 kB\nMapped:           300000 kB\nShmem:             10000 kB\nSlab:              50000 kB\nSReclaimable:      20000 kB\nSUnreclaim:        30000 kB\nKernelStack:       10000 kB\nPageTables:        20000 kB\nCommitLimit:    %8llu kB\nCommitted_AS:    2000000 kB\nVmallocTotal:   135288315904 kB\nVmallocUsed:       20000 kB\nVmallocChunk:          0 kB\nCmaTotal:              0 kB\nCmaFree:               0 kB\n",
                (unsigned long long)total, (unsigned long long)left, (unsigned long long)left, (unsigned long long)total / 2);
    } else if (is(path, "/proc/cpuinfo")) {
        for (int i = 0; i < cpus(); i++) fprintf(f, "processor\t: %d\nBogoMIPS\t: 48.00\nFeatures\t: fp asimd aes pmull sha1 sha2 crc32 atomics\nCPU implementer\t: 0x61\nCPU architecture: 8\nCPU variant\t: 0x0\nCPU part\t: 0x000\nCPU revision\t: 0\n\n", i);
    } else if (is(path, "/proc/stat")) {
        fprintf(f, "cpu  1000 0 1000 100000 0 0 0 0 0 0\n");
        for (int i = 0; i < cpus(); i++) fprintf(f, "cpu%d 100 0 100 10000 0 0 0 0 0 0\n", i);
        uint64_t w = k_wall();
        fprintf(f, "intr 0\nctxt 0\nbtime %lld\nprocesses 100\nprocs_running 1\nprocs_blocked 0\n", (long long)((w - k_now()) / 1000000000));
    } else if (is(path, "/proc/uptime")) fprintf(f, "%.2f %.2f\n", (double)k_now() / 1e9, (double)k_now() / 1e9);
    else if (is(path, "/proc/sys/kernel/random/uuid")) { uint8_t r[16]; arc4random_buf(r, 16); fprintf(f, "%02x%02x%02x%02x-%02x%02x-4%01x%02x-a%01x%02x-%02x%02x%02x%02x%02x%02x\n", r[0], r[1], r[2], r[3], r[4], r[5], r[6] & 15, r[7], r[8] & 15, r[9], r[10], r[11], r[12], r[13], r[14], r[15]); }
    else if ((s = cpu_text(path, b))) fputs(s, f);
    else {
        for (int i = 0; i < N_FIXED; i++) if (is(fixed[i].path, path)) which = i;
        if (which >= 0) { lock(&fixed_l); fputs(fixed[which].now ? fixed[which].now : fixed[which].text, f); unlock(&fixed_l); }
        else {
            const char *r; k_thread *t;
            lock(&k_tasks);
            k_process *p = process_in(path, &r, &t);
            ok = p && process_text(f, p, t, r);
            unlock(&k_tasks);
        }
    }
    fclose(f);
    if (!ok) { free(text); return -L_ENOENT; }
    note_file *o = calloc(1, sizeof *o);
    snprintf(o->path, sizeof o->path, "%s", path), o->text = text, o->which = which;
    *out = k_file_new(&note_ops, o, flags), (*out)->size = n;
    return 0;
}
