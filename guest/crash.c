/* A program that crashes must not take the others, or the app, with it. The crash messages this prints are meant to happen. */
#include <signal.h>
#include <spawn.h>
#include <sys/wait.h>
#include "check.h"

extern char **environ;

static int run(const char *what)
{
    pid_t p;
    int st;
    char *argv[] = { "/system/bin/worker", (char *)what, "0", NULL };
    if (posix_spawn(&p, argv[0], NULL, NULL, argv, environ) || waitpid(p, &st, 0) != p) return -1;
    return WIFSIGNALED(st) ? WTERMSIG(st) : -2;
}

int main(void)
{
    int s = run("bad-memory");
    check("writing to bad memory", s == SIGSEGV || s == SIGBUS);
    check("giving up with abort()", run("abort") == SIGABRT);
    static const char *const jumps[] = { "jump", "far-jump", "last-jump" }, *const names[] = {
        "calling a function that is not there", "calling a random address", "ending with a bad call" };
    for (int i = 0; i < 3; i++) {
        s = run(jumps[i]);
        check(names[i], s == SIGSEGV || s == SIGBUS);
    }
    check("this program is still running", 1);
    return finish();
}
