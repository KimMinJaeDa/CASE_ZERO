#define _GNU_SOURCE

#include "monitor.h"

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <poll.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/eventfd.h>
#include <sys/inotify.h>
#include <unistd.h>

struct GuardianMonitor {
    int inotify_fd;
    int watch_id;
    int event_pipe[2];
    int wake_fd;
    pthread_t thread;
    atomic_int stop_requested;
    atomic_int thread_finished;
    size_t received_bytes;
    GuardianMonitorEvent pending_event;
};

_Static_assert(sizeof(GuardianMonitorEvent) <= PIPE_BUF,
               "GuardianMonitorEvent must fit in an atomic pipe write");

/* Linux에서 닫은 FD는 재시도하지 않으며 중복 정리를 방지한다. */
static int close_fd(int *fd)
{
    if (*fd < 0) {
        return 0;
    }

    int result = close(*fd);
    *fd = -1;
    return result;
}

static int release_resources(GuardianMonitor *monitor)
{
    int first_error = 0;

    if (monitor->watch_id >= 0) {
        if (inotify_rm_watch(monitor->inotify_fd,
                             monitor->watch_id) < 0 && errno != EINVAL) {
            first_error = errno;
        }
        monitor->watch_id = -1;
    }

    int *fds[] = {
        &monitor->event_pipe[0],
        &monitor->event_pipe[1],
        &monitor->inotify_fd,
        &monitor->wake_fd
    };

    for (size_t i = 0; i < sizeof fds / sizeof fds[0]; ++i) {
        if (close_fd(fds[i]) < 0 && first_error == 0) {
            first_error = errno;
        }
    }

    if (first_error != 0) {
        errno = first_error;
        return -1;
    }
    return 0;
}

/* 결과 파이프가 가득 차도 종료용 FD로 대기를 깨울 수 있다. */
static int emit_event(GuardianMonitor *monitor, const GuardianMonitorEvent *event)
{
    while (!atomic_load(&monitor->stop_requested)) {
        ssize_t count = write(monitor->event_pipe[1], event, sizeof *event);

        if (count == (ssize_t)sizeof *event) {
            return 0;
        }
        if (count >= 0) {
            errno = EIO;
            return -1;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno != EAGAIN && errno != EWOULDBLOCK) {
            return -1;
        }

        struct pollfd fds[2] = {
            { .fd = monitor->event_pipe[1], .events = POLLOUT },
            { .fd = monitor->wake_fd, .events = POLLIN }
        };
        int result = poll(fds, 2, -1);

        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            return -1;
        }
        if (fds[1].revents != 0 ||
            atomic_load(&monitor->stop_requested)) {
            errno = ECANCELED;
            return -1;
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            errno = EIO;
            return -1;
        }
    }
    errno = ECANCELED;
    return -1;
}

static void report_error(GuardianMonitor *monitor, int error_code)
{
    GuardianMonitorEvent event = {
        .type = GUARDIAN_MONITOR_ERROR,
        .error_code = error_code
    };

    if (emit_event(monitor, &event) < 0) {
        return;
    }
}

/* 이름 변경은 이전 이름 삭제와 새 이름 생성으로 분류한다. */
static int forward_change(GuardianMonitor *monitor,
                          const struct inotify_event *change)
{
    if (change->mask & IN_Q_OVERFLOW) {
        errno = EOVERFLOW;
        return -1;
    }
    if (change->mask &
        (IN_DELETE_SELF | IN_MOVE_SELF | IN_UNMOUNT | IN_IGNORED)) {
        errno = ESTALE;
        return -1;
    }
    if (change->len == 0) {
        return 0;
    }

    const char *end = memchr(change->name, '\0', change->len);
    if (end == NULL) {
        errno = EIO;
        return -1;
    }

    size_t length = (size_t)(end - change->name);
    if (length >= GUARDIAN_MONITOR_PATH_MAX) {
        errno = ENAMETOOLONG;
        return -1;
    }

    GuardianMonitorEvent event = {0};
    if (change->mask & (IN_CREATE | IN_MOVED_TO)) {
        event.type = GUARDIAN_MONITOR_CREATED;
    } else if (change->mask & (IN_DELETE | IN_MOVED_FROM)) {
        event.type = GUARDIAN_MONITOR_DELETED;
    } else if (change->mask & IN_MODIFY) {
        event.type = GUARDIAN_MONITOR_MODIFIED;
    } else {
        return 0;
    }

    memcpy(event.path, change->name, length + 1);
    return emit_event(monitor, &event);
}

static void *monitor_thread(void *argument)
{
    GuardianMonitor *monitor = argument;
    _Alignas(struct inotify_event) unsigned char buffer[4096];

    while (!atomic_load(&monitor->stop_requested)) {
        struct pollfd fds[2] = {
            { .fd = monitor->inotify_fd, .events = POLLIN },
            { .fd = monitor->wake_fd, .events = POLLIN }
        };
        int result = poll(fds, 2, -1);

        if (result < 0) {
            if (errno == EINTR) {
                continue;
            }
            report_error(monitor, errno);
            break;
        }
        if (fds[1].revents != 0 ||
            atomic_load(&monitor->stop_requested)) {
            break;
        }
        if (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            report_error(monitor, EIO);
            break;
        }
        if (!(fds[0].revents & POLLIN)) {
            continue;
        }

        ssize_t count = read(monitor->inotify_fd, buffer, sizeof buffer);
        if (count < 0) {
            if (errno == EINTR || errno == EAGAIN) {
                continue;
            }
            report_error(monitor, errno);
            break;
        }
        if (count == 0) {
            report_error(monitor, EIO);
            break;
        }

        size_t offset = 0;
        while (offset < (size_t)count) {
            if ((size_t)count - offset < sizeof(struct inotify_event)) {
                report_error(monitor, EIO);
                goto finished;
            }
            const struct inotify_event *change =
                (const struct inotify_event *)(buffer + offset);
            size_t remaining = (size_t)count - offset;
            if (change->len > remaining - sizeof(struct inotify_event)) {
                report_error(monitor, EIO);
                goto finished;
            }
            if (forward_change(monitor, change) < 0) {
                if (!atomic_load(&monitor->stop_requested)) {
                    report_error(monitor, errno);
                }
                goto finished;
            }
            offset += sizeof(struct inotify_event) + change->len;
        }
    }

finished:
    /* FD는 닫지 않고 종료 상태만 전달한다. 정리는 join 이후 수행한다. */
    atomic_store(&monitor->thread_finished, 1);
    return NULL;
}

GuardianMonitor *guardian_monitor_start(const char *path)
{
    if (path == NULL || path[0] == '\0') {
        errno = EINVAL;
        return NULL;
    }

    GuardianMonitor *monitor = calloc(1, sizeof *monitor);
    if (monitor == NULL) {
        return NULL;
    }

    monitor->inotify_fd = -1;
    monitor->watch_id = -1;
    monitor->event_pipe[0] = -1;
    monitor->event_pipe[1] = -1;
    monitor->wake_fd = -1;
    atomic_init(&monitor->stop_requested, 0);
    atomic_init(&monitor->thread_finished, 0);

    monitor->inotify_fd = inotify_init1(IN_NONBLOCK | IN_CLOEXEC);
    if (monitor->inotify_fd < 0) {
        goto failed;
    }

    uint32_t mask = IN_CREATE | IN_MODIFY | IN_DELETE |
        IN_MOVED_FROM | IN_MOVED_TO | IN_DELETE_SELF |
        IN_MOVE_SELF | IN_ONLYDIR;
    monitor->watch_id =
        inotify_add_watch(monitor->inotify_fd, path, mask);
    if (monitor->watch_id < 0) {
        goto failed;
    }
    if (pipe2(monitor->event_pipe, O_NONBLOCK | O_CLOEXEC) < 0) {
        goto failed;
    }
    monitor->wake_fd = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
    if (monitor->wake_fd < 0) {
        goto failed;
    }

    int result = pthread_create(&monitor->thread, NULL,
                                monitor_thread, monitor);
    if (result != 0) {
        errno = result;
        goto failed;
    }
    return monitor;

failed:
    {
        int saved_error = errno;
        if (release_resources(monitor) < 0) {
            /* 시작 실패 원인을 우선해 반환한다. */
        }
        free(monitor);
        errno = saved_error;
        return NULL;
    }
}

int guardian_monitor_event_fd(const GuardianMonitor *monitor)
{
    if (monitor == NULL) {
        errno = EINVAL;
        return -1;
    }
    return monitor->event_pipe[0];
}

int guardian_monitor_next_event(GuardianMonitor *monitor, GuardianMonitorEvent *event)
{
    if (monitor == NULL || event == NULL) {
        errno = EINVAL;
        return -1;
    }

    unsigned char *buffer = (unsigned char *)&monitor->pending_event;
    bool finished = false;
    while (monitor->received_bytes < sizeof(GuardianMonitorEvent)) {
        ssize_t count = read(monitor->event_pipe[0],
                            buffer + monitor->received_bytes,
                            sizeof(GuardianMonitorEvent) - monitor->received_bytes);
        if (count > 0) {
            monitor->received_bytes += (size_t)count;
            continue;
        }
        if (count == 0) {
            errno = EPIPE;
            return -1;
        }
        if (errno == EINTR) {
            continue;
        }
        if (errno == EAGAIN || errno == EWOULDBLOCK) {
            if (finished) {
                errno = EPIPE;
                return -1;
            }
            finished = atomic_load(&monitor->thread_finished);
            if (!finished) {
                return 0;
            }
            /* 종료 직전에 기록된 마지막 이벤트가 있는지 다시 읽는다. */
            continue;
        }
        return -1;
    }

    *event = monitor->pending_event;
    monitor->received_bytes = 0;
    return 1;
}

int guardian_monitor_stop(GuardianMonitor **handle)
{
    if (handle == NULL) {
        errno = EINVAL;
        return -1;
    }
    if (*handle == NULL) {
        return 0;
    }

    GuardianMonitor *monitor = *handle;
    atomic_store(&monitor->stop_requested, 1);
    uint64_t wake_value = 1;
    ssize_t count;
    do {
        count = write(monitor->wake_fd, &wake_value, sizeof wake_value);
    } while (count < 0 && errno == EINTR);
    if (count < 0 && errno != EAGAIN) {
        return -1;
    }

    int result = pthread_join(monitor->thread, NULL);
    if (result != 0) {
        errno = result;
        return -1;
    }

    int cleanup_result = release_resources(monitor);
    int saved_error = errno;
    free(monitor);
    *handle = NULL;
    if (cleanup_result < 0) {
        errno = saved_error;
        return -1;
    }
    return 0;
}
