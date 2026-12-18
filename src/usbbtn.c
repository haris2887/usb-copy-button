#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/file.h>
#include <sys/io.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <syslog.h>
#include <unistd.h>

#ifndef USBBTN_VERSION
#define USBBTN_VERSION "dev"
#endif

#define POLL_US 200000
#define LOCK_PATH "/var/run/usbbtn.lock"
#define LIB_PATH "/usr/lib/libuLinux_hal.so"
#define DEFAULT_HANDLER "/usr/local/emhttp/plugins/usb-copy-button/scripts/on-press.sh"

/* Exit codes of --probe */
#define EXIT_NO_LIB 2
#define EXIT_NO_SYMBOL 3
#define EXIT_NO_IOPL 4
#define EXIT_READ_FAILED 5

/* The QNAP library expects its host program to provide these config
   functions. We never call them on this code path, so stubs that fail
   safely are enough. */
#define STUB(name) int name(void) { return -1; }
STUB(Ini_Conf_Bitmap_Enumerate)
STUB(Ini_Conf_Bitmap_Get_Next_Free_Bit)
STUB(Ini_Conf_Bitmap_Get_Set_Count)
STUB(Ini_Conf_Bitmap_Is_Bit_Set)
STUB(Ini_Conf_Bitmap_Reset_Bit)
STUB(Ini_Conf_Bitmap_Set_Bit)
STUB(Ini_Conf_Get_Field)
STUB(Ini_Conf_Get_Field_Int)
STUB(Ini_Conf_Get_Field_uint64)
STUB(Ini_Conf_Read_Lock_File)
STUB(Ini_Conf_Remove_Field)
STUB(Ini_Conf_Remove_LCK_File)
STUB(Ini_Conf_Remove_Section)
STUB(Ini_Conf_Set_Field)
STUB(Ini_Conf_Set_Field_Int)
STUB(Ini_Conf_Set_Field_uint64)
STUB(Ini_Conf_Unlock_File)
STUB(Ini_Conf_Write_Lock_File)

typedef int (*get_button_fn)(int *);

static volatile sig_atomic_t stop_requested = 0;

static void on_signal(int sig)
{
    (void)sig;
    stop_requested = 1;
}

static int load_button_reader(get_button_fn *reader, const char **why)
{
    void *lib = dlopen(LIB_PATH, RTLD_LAZY);
    if (!lib) {
        *why = dlerror();
        return EXIT_NO_LIB;
    }

    *reader = (get_button_fn)dlsym(lib, "ec_sys_get_usb_button");
    if (!*reader) {
        *why = dlerror();
        return EXIT_NO_SYMBOL;
    }

    if (iopl(3) != 0) {
        *why = strerror(errno);
        return EXIT_NO_IOPL;
    }

    return 0;
}

static int run_probe(void)
{
    get_button_fn reader = NULL;
    const char *why = NULL;
    int pressed = -1;
    int code = load_button_reader(&reader, &why);

    if (code != 0) {
        fprintf(stderr, "probe failed: %s\n", why ? why : "unknown error");
        return code;
    }

    if (reader(&pressed) != 0) {
        fprintf(stderr, "probe failed: the controller read returned an error\n");
        return EXIT_READ_FAILED;
    }

    printf("probe ok, button state %d\n", pressed);
    return 0;
}

int main(int argc, char **argv)
{
    const char *handler = DEFAULT_HANDLER;
    const char *why = NULL;
    pid_t child = 0;
    int last = -1;
    int code;
    int lock_fd;
    unsigned long failures = 0;
    struct sigaction sa;
    get_button_fn get_usb_button = NULL;

    if (argc > 1 && strcmp(argv[1], "--version") == 0) {
        printf("usbbtn %s\n", USBBTN_VERSION);
        return 0;
    }

    if (argc > 1 && strcmp(argv[1], "--probe") == 0)
        return run_probe();

    if (argc > 1)
        handler = argv[1];

    openlog("usbbtn", LOG_PID, LOG_DAEMON);

    lock_fd = open(LOCK_PATH, O_CREAT | O_RDWR | O_CLOEXEC, 0644);
    if (lock_fd < 0 || flock(lock_fd, LOCK_EX | LOCK_NB) != 0) {
        syslog(LOG_ERR, "another instance is already running (or lock file unusable), exiting");
        return 1;
    }

    memset(&sa, 0, sizeof(sa));
    sa.sa_handler = on_signal;
    sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, NULL);
    sigaction(SIGINT, &sa, NULL);

    code = load_button_reader(&get_usb_button, &why);
    if (code != 0) {
        syslog(LOG_ERR, "cannot initialise the button reader: %s", why ? why : "unknown error");
        return code;
    }

    syslog(LOG_INFO, "started (version %s), handler: %s", USBBTN_VERSION, handler);

    while (!stop_requested) {
        int pressed = -1;
        int rc;

        if (child > 0) {
            int status;
            pid_t r = waitpid(child, &status, WNOHANG);
            if (r == child) {
                if (WIFEXITED(status))
                    syslog(LOG_INFO, "handler finished, exit status %d", WEXITSTATUS(status));
                else
                    syslog(LOG_WARNING, "handler ended abnormally");
                child = 0;
            }
        }

        rc = get_usb_button(&pressed);
        if (rc != 0) {
            if (failures % 300 == 0)
                syslog(LOG_WARNING, "button read failed (rc=%d), %lu failures so far", rc, failures + 1);
            failures++;
        } else {
            if (last == 0 && pressed == 1) {
                if (child > 0) {
                    syslog(LOG_INFO, "button pressed, ignored because a copy is still running");
                } else {
                    pid_t pid = fork();
                    if (pid == 0) {
                        iopl(0);
                        execl("/bin/bash", "bash", handler, (char *)NULL);
                        _exit(127);
                    } else if (pid > 0) {
                        child = pid;
                        syslog(LOG_INFO, "button pressed, started handler (pid %d)", (int)pid);
                    } else {
                        syslog(LOG_ERR, "fork failed: %s", strerror(errno));
                    }
                }
            }
            last = pressed;
        }

        usleep(POLL_US);
    }

    syslog(LOG_INFO, "stopping");
    return 0;
}
