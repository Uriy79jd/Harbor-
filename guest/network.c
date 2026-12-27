/* Sockets: first between two threads on this device, then a real web server. */
#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <pthread.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#include "check.h"

static void *serve(void *arg)
{
    int l = *(int *)arg, c = accept(l, NULL, NULL);
    char b[32];
    ssize_t n = c < 0 ? -1 : recv(c, b, sizeof b, 0);
    if (n > 0) send(c, b, n, 0);
    close(c);
    return NULL;
}

int main(void)
{
    struct sockaddr_in a = { .sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK) };
    socklen_t n = sizeof a;
    int l = socket(AF_INET, SOCK_STREAM, 0);
    int good = l >= 0 && !bind(l, (struct sockaddr *)&a, sizeof a) && !listen(l, 1) && !getsockname(l, (struct sockaddr *)&a, &n);
    check("open a server", good && a.sin_family == AF_INET && a.sin_port);
    if (good) {
        pthread_t t;
        char b[32] = {0};
        pthread_create(&t, NULL, serve, &l);
        int c = socket(AF_INET, SOCK_STREAM, 0);
        good = !connect(c, (struct sockaddr *)&a, sizeof a) && send(c, "ahoy", 4, 0) == 4 && recv(c, b, sizeof b, 0) == 4 && !strcmp(b, "ahoy");
        close(c);
        pthread_join(t, NULL);
    }
    close(l);
    check("send and receive", good);

    /* The internet, by address: looking up names comes later. */
    struct sockaddr_in w = { .sin_family = AF_INET, .sin_port = htons(80) };
    inet_pton(AF_INET, "1.1.1.1", &w.sin_addr);
    struct timeval limit = { 8, 0 };
    int s = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
    setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
    const char *ask = "HEAD / HTTP/1.1\r\nHost: 1.1.1.1\r\nConnection: close\r\n\r\n";
    char b[256] = {0};
    if (connect(s, (struct sockaddr *)&w, sizeof w)) {
        printf("  [skipped] reach the internet (%s)\n", strerror(errno));
    } else {
        double t0 = now_ms();
        good = send(s, ask, strlen(ask), 0) == (ssize_t)strlen(ask) && recv(s, b, sizeof b - 1, 0) > 0 && !strncmp(b, "HTTP/1.", 7);
        check("reach the internet", good);
        if (good) printf("  internet_ms=%.0f\n", now_ms() - t0);
    }
    close(s);
    return finish();
}
