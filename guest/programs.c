/* Several programs at once, started by a program: the part iOS does not offer an app. */
#include <errno.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "check.h"

extern char **environ;
#define WORKER "/system/bin/worker"

/* Start the worker with its input and output on pipes. */
static pid_t start(const char *what, int id, int *in, int *out)
{
    int a[2], b[2];
    char num[16];
    pid_t pid;
    snprintf(num, sizeof num, "%d", id);
    char *argv[] = { WORKER, (char *)what, num, NULL };
    if (pipe2(a, 02000000) || pipe2(b, 02000000)) return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, a[0], 0);
    posix_spawn_file_actions_adddup2(&fa, b[1], 1);
    int e = posix_spawn(&pid, WORKER, &fa, NULL, argv, environ);
    posix_spawn_file_actions_destroy(&fa);
    close(a[0]);
    close(b[1]);
    *in = a[1];
    *out = b[0];
    return e ? -1 : pid;
}

int main(void)
{
    int in, out, st;
    char b[64] = {0};
    pid_t p = start("echo", 0, &in, &out);
    check("start another program", p > 0 && p != getpid());
    int good = write(in, "harbor", 6) == 6 && read(out, b, sizeof b) == 6 && !strcmp(b, "HARBOR");
    check("talk to it", good);
    check("collect its result", waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == 0);
    close(in);
    close(out);

    enum { MANY = 8 };
    pid_t pids[MANY];
    int ins[MANY], outs[MANY];
    good = 1;
    for (int i = 0; i < MANY; i++) good &= (pids[i] = start("own", i + 1, &ins[i], &outs[i])) > 0;
    for (int i = 0; i < MANY; i++) good &= read(outs[i], b, 1) == 1;
    check("8 more running at the same time", good);
    for (int i = 0; i < MANY; i++) good &= write(ins[i], "g", 1) == 1;
    for (int i = 0; i < MANY; i++) {
        good &= waitpid(pids[i], &st, 0) == pids[i] && WIFEXITED(st) && WEXITSTATUS(st) == i + 1;
        close(ins[i]);
        close(outs[i]);
    }
    check("each has its own memory", good);

    char *argv[] = { "nothing", NULL };
    check("a program that does not exist", posix_spawn(&p, "/system/bin/nothing", NULL, NULL, argv, environ) == ENOENT);

    p = start("sleep", 0, &in, &out);
    kill(p, SIGKILL);
    check("stop a sleeping program", waitpid(p, &st, 0) == p && WIFSIGNALED(st) && WTERMSIG(st) == SIGKILL);
    close(in); close(out);
    p = start("hang", 0, &in, &out);
    usleep(5000);
    kill(p, SIGTERM);
    check("stop a program that hangs", waitpid(p, &st, 0) == p && WIFSIGNALED(st) && WTERMSIG(st) == SIGTERM);
    close(in); close(out);

    double t0 = now_ms();
    good = 1;
    for (int i = 0; i < 60; i++) {
        p = start("exit", i, &in, &out);
        good &= p > 0 && waitpid(p, &st, 0) == p && WIFEXITED(st) && WEXITSTATUS(st) == i;
        close(in);
        close(out);
    }
    check("60 programs one after another", good);
    printf("  start_ms=%.2f\n", (now_ms() - t0) / 60);
    check("nothing left behind", waitpid(-1, &st, WNOHANG) == -1 && errno == ECHILD);
    return finish();
}
