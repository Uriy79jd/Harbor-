/* A program must not be able to name a file outside its own folder. */
#define _GNU_SOURCE
#include "../runtime/harbor_calls.c"

/* The rest of the stand-in kernel, which this does not reach. */
pthread_mutex_t hb_lock = PTHREAD_MUTEX_INITIALIZER;
char hb_root[1024];
hb_output_fn hb_out;
void *hb_out_user;
_Thread_local hb_thread *hb_self;
#define UNUSED(name, type, ...) type name(__VA_ARGS__) { abort(); }
UNUSED(hb_end_process, void, hb_process *p, int s)
UNUSED(hb_clone, int64_t, hb_frame *f)
UNUSED(hb_execve, int64_t, const char *p, char *const *a, char *const *e)
UNUSED(hb_wait4, int64_t, int p, int *s, int o)
UNUSED(hb_kill, int64_t, int p, int s)
UNUSED(hb_crash, void, int s)
UNUSED(hb_region_add, void, hb_memory *m, uint64_t a, uint64_t l)
UNUSED(hb_region_owned, bool, hb_memory *m, uint64_t a, uint64_t l)
UNUSED(hb_region_unmap, int, hb_memory *m, uint64_t a, uint64_t l)
UNUSED(hb_map_new, void *, uint64_t l, int p)
UNUSED(hb_note_missing, void, int n)
UNUSED(hb_port_leave, void, hb_thread *t)

static int bad;
static void expect(const char *in, const char *want)
{
    char out[2048];
    bool ok = host_path(-100, in, out, sizeof out) && !strcmp(out, want);
    if (!ok) { printf("%s -> %s, expected %s\n", in, out, want); bad = 1; }
}
int main(void)
{
    strcpy(hb_root, "/app/root");
    expect("/data/a", "/app/root/data/a");
    expect("data//./a", "/app/root/data/a");
    expect("/data/../data/b", "/app/root/data/b");
    expect("../../../etc/passwd", "/app/root/etc/passwd");
    expect("/data/../../../../etc/passwd", "/app/root/etc/passwd");
    expect("/..", "/app/root");
    expect("/dev/null", "/dev/null");
    expect("/dev/../etc", "/app/root/etc");
    puts(bad ? "FAILED" : "paths ok");
    return bad;
}
