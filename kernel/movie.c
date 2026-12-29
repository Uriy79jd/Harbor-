/* /dev/harbor-movie: H.264 videos for addons/encoder.c, one for each time it is opened. The app makes them. */
#include "kernel.h"
#include "harbor.h"

static const harbor_movie_maker *maker;
void harbor_movies(const harbor_movie_maker *m) { maker = m; }
bool k_movie_there(void) { return maker != NULL; }

static int64_t movie_ioctl(k_file *f, uint64_t cmd, uint64_t arg) {
    switch (cmd & 0xFFFF) {
    case 'H' << 8 | 1: {
        harbor_movie m;
        if (!k_copy(&m, (void *)arg, sizeof m)) return -L_EFAULT;
        if (f->p || m.width < 16 || m.height < 16 || m.width > 8192 || m.height > 8192 || m.width % 2 || m.height % 2) return -L_EINVAL;
        return (f->p = maker->begin(&m)) ? 0 : -L_EIO;
    }
    case 'H' << 8 | 2: {
        harbor_movie_picture p;
        if (!k_copy(&p, (void *)arg, sizeof p)) return -L_EFAULT;
        if (!f->p) return -L_EINVAL;
        if (!maker->picture(f->p, &p)) return -L_EIO;
        return k_copy((void *)arg, &p, sizeof p) ? 0 : -L_EFAULT;
    }
    }
    return -L_ENOTTY;
}
static void movie_close(k_file *f) { if (f->p) maker->end(f->p); }
static int movie_poll(k_file *f, k_poll *w) { return 0; }
static void movie_stat(k_file *f, struct l_stat *s) { s->mode = 020666, s->dev = 5, s->rdev = 241 << 8; }
static const k_ops movie_ops = { .name = "/dev/harbor-movie", .ioctl = movie_ioctl, .poll = movie_poll, .stat = movie_stat, .close = movie_close };
int64_t k_movie_open(k_file **out) { *out = k_file_new(&movie_ops, NULL, 2); return 0; }
