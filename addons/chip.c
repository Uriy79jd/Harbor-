/* The part that the system's Bluetooth layer leaves to the maker of the chip: here it is one of Harbor's kernel (kernel/bluetooth.c). */
#include <stddef.h>
#include <stdint.h>

typedef struct { size_t size; void (*ready)(int result); void *(*alloc)(int size); void (*dealloc)(void *p); size_t (*send)(uint16_t what, void *p); } callbacks;
typedef struct { size_t size; int (*init)(const callbacks *c, unsigned char *address); int (*op)(int what, void *p); void (*close)(void); } chip;
enum { CHANNEL_OPEN = 2, CHANNEL_CLOSE, INIT, IDLE_TIME, O_RDWR = 2, O_CLOEXEC = 02000000 };

int open(const char *path, int flags, ...);
int close(int fd);
int usleep(unsigned us);
int pthread_create(unsigned long *t, const void *how, void *(*run)(void *), void *with);
int pthread_detach(unsigned long t);

static const callbacks *system_;
static int fd = -1;
static _Atomic unsigned long opened;        /* goes up with every opening and closing */

static int init(const callbacks *c, unsigned char *address) { system_ = c; return 0; }
static void channel_close(void) { opened++; if (fd >= 0) close(fd); fd = -1; }
/* The system sets an alarm of five seconds only after it has asked for this, and stops it when it hears "ready": told at once, it would
   end its Bluetooth service five seconds later. */
static void *start(void *when) { usleep(500000); if (opened == (unsigned long)when) system_->ready(0); return NULL; }
static int op(int what, void *p) {
    switch (what) {
    case CHANNEL_OPEN:
        channel_close();
        fd = open("/dev/harbor-bluetooth", O_RDWR | O_CLOEXEC);
        *(int *)p = fd;
        return fd >= 0 ? 1 : -1;
    case CHANNEL_CLOSE: channel_close(); break;
    case INIT: { unsigned long t; if (pthread_create(&t, NULL, start, (void *)opened)) return -1; pthread_detach(t); break; }
    case IDLE_TIME: *(uint32_t *)p = 60000; break;          /* it never sleeps */
    }
    return 0;
}
__attribute__((visibility("default"))) const chip BLUETOOTH_VENDOR_LIB_INTERFACE = { sizeof(chip), init, op, channel_close };
