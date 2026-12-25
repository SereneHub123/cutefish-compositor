// Fork-only test helper: lets a session start another compositor build.
//
// cutefish-session execs /usr/bin/cutefish-compositor directly. With this
// library in LD_PRELOAD and CUTEFISH_COMPOSITOR_BINARY set, that one exec is
// redirected; everything else passes through.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <stdlib.h>
#include <string.h>

static const char kTarget[] = "/usr/bin/cutefish-compositor";

static const char *redirect(const char *path)
{
    const char *replacement = getenv("CUTEFISH_COMPOSITOR_BINARY");
    if (replacement && *replacement && path && strcmp(path, kTarget) == 0)
        return replacement;
    return path;
}

typedef int (*Execve)(const char *, char *const[], char *const[]);
typedef int (*Execvp)(const char *, char *const[]);

int execve(const char *path, char *const argv[], char *const envp[])
{
    static Execve next;
    if (!next)
        next = (Execve)dlsym(RTLD_NEXT, "execve");
    if (!next) {
        errno = ENOSYS;
        return -1;
    }
    return next(redirect(path), argv, envp);
}

int execvpe(const char *file, char *const argv[], char *const envp[])
{
    static Execve next;
    if (!next)
        next = (Execve)dlsym(RTLD_NEXT, "execvpe");
    if (!next) {
        errno = ENOSYS;
        return -1;
    }
    return next(redirect(file), argv, envp);
}

int execvp(const char *file, char *const argv[])
{
    static Execvp next;
    if (!next)
        next = (Execvp)dlsym(RTLD_NEXT, "execvp");
    if (!next) {
        errno = ENOSYS;
        return -1;
    }
    return next(redirect(file), argv);
}
