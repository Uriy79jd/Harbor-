/* A port that runs nothing, for tests that only need the rest. */
#include "../runtime/harbor_internal.h"
bool hb_port_load(hb_program *p) { (void)p; return false; }
bool hb_port_place(const hb_program *p, uint8_t *at) { (void)p; (void)at; return false; }
void hb_port_enter(hb_thread *t, const hb_ctx *c) { (void)t; (void)c; }
void hb_port_leave(hb_thread *t) { (void)t; }
void hb_port_interrupt(hb_thread *t) { (void)t; }
bool hb_port_thread_begin(hb_thread *t) { (void)t; return false; }
void hb_port_thread_end(hb_thread *t) { (void)t; }
void hb_port_set_tls(hb_thread *t, uint64_t tls) { (void)t; (void)tls; }
uint64_t hb_port_get_tls(hb_thread *t) { (void)t; return 0; }
void hb_port_slots(hb_manifest *m) { (void)m; }
bool hb_port_writable(uint64_t at) { (void)at; return false; }
void *hb_port_save(uint64_t at, uint64_t len) { (void)at; (void)len; return NULL; }
void hb_port_restore(void *saved, uint64_t at, uint64_t len) { (void)saved; (void)at; (void)len; }
