/* Several threads in one program: starting, waiting, locks, conditions, thread-local data, and running truly in parallel. */
#include <pthread.h>
#include <semaphore.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <unistd.h>
#include "check.h"

enum { N = 4, ROUNDS = 20000 };
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cond = PTHREAD_COND_INITIALIZER;
static long counter, turns;
static atomic_long atomic_counter;
static __thread long mine = 5;
static int turn;
static sem_t ready;

static void *add(void *arg)
{
    long id = (long)arg;
    int good = mine == 5;
    mine = id;
    for (int i = 0; i < ROUNDS; i++) {
        pthread_mutex_lock(&lock);
        counter++;
        pthread_mutex_unlock(&lock);
        atomic_fetch_add(&atomic_counter, 1);
    }
    return (void *)(long)(good && mine == id);
}

static void *pass(void *arg)
{
    int me = (int)(long)arg;
    pthread_mutex_lock(&lock);
    for (int i = 0; i < 200; i++) {
        while (turn != me) pthread_cond_wait(&cond, &lock);
        turn = !me;
        turns++;
        pthread_cond_signal(&cond);
    }
    pthread_mutex_unlock(&lock);
    return NULL;
}

static void *on_its_own(void *arg) { (void)arg; sem_post(&ready); return NULL; }
static void *forever(void *arg) { volatile long *n = arg; for (;;) ++*n; }

static void *work(void *arg)
{
    volatile double x = 1;
    for (long i = 0; i < (long)arg; i++) x = x * 1.0000001 + 0.5;
    return NULL;
}

int main(void)
{
    pthread_t t[N];
    void *r;
    int good = 1;
    for (long i = 0; i < N; i++) good &= !pthread_create(&t[i], NULL, add, (void *)(i + 10));
    check("4 threads start", good);
    for (int i = 0; i < N; i++) good &= !pthread_join(t[i], &r) && r;
    check("thread-local storage is separate", good);
    check("locks", counter == N * ROUNDS);
    check("atomic operations", atomic_counter == N * ROUNDS);

    for (long i = 0; i < 2; i++) pthread_create(&t[i], NULL, pass, (void *)i);
    for (int i = 0; i < 2; i++) pthread_join(t[i], NULL);
    check("two threads taking turns", turns == 400);

    struct timespec until;
    clock_gettime(CLOCK_REALTIME, &until);
    until.tv_nsec += 30000000;
    if (until.tv_nsec >= 1000000000) { until.tv_nsec -= 1000000000; until.tv_sec++; }
    double t0 = now_ms();
    pthread_mutex_lock(&lock);
    int e = pthread_cond_timedwait(&cond, &lock, &until);
    pthread_mutex_unlock(&lock);
    check("waiting with a time limit", e != 0 && now_ms() - t0 >= 28);

    sem_init(&ready, 0, 0);
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    good = 1;
    for (int i = 0; i < 50; i++) good &= !pthread_create(&t[0], &a, on_its_own, NULL);
    for (int i = 0; i < 50; i++) sem_wait(&ready);
    check("50 short-lived threads", good);

    const long amount = 3000000;
    t0 = now_ms();
    work((void *)amount);
    double one = now_ms() - t0;
    t0 = now_ms();
    for (int i = 0; i < N; i++) pthread_create(&t[i], NULL, work, (void *)amount);
    for (int i = 0; i < N; i++) pthread_join(t[i], NULL);
    double four = now_ms() - t0;
    printf("  parallel_speedup=%.2f\n", 4 * one / four);

    /* Ending the program has to stop a thread that never stops by itself. */
    static long n;
    pthread_create(&t[0], NULL, forever, &n);
    usleep(5000);
    return finish();
}
