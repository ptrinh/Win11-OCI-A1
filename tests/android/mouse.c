// A temporary USB mouse for real-device pointer-capture tests. Run as root with commands on stdin.
// Commands: move DX DY, button LINUX_CODE VALUE (BTN_LEFT=272, BTN_RIGHT=273), wheel TICKS, wait MILLISECONDS.
#include <fcntl.h>
#include <linux/uinput.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <unistd.h>

static int send_event(int fd, unsigned short type, unsigned short code, int value) {
    struct input_event event;
    memset(&event, 0, sizeof event);
    gettimeofday(&event.time, NULL);
    event.type = type, event.code = code, event.value = value;
    return write(fd, &event, sizeof event) == sizeof event;
}

int main(void) {
    int fd = open("/dev/uinput", O_WRONLY | O_CLOEXEC);
    if (fd < 0) return perror("/dev/uinput"), 1;
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 || ioctl(fd, UI_SET_EVBIT, EV_REL) < 0
            || ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0) return perror("event bits"), 1;
    for (int key = BTN_LEFT; key <= BTN_MIDDLE; ++key)
        if (ioctl(fd, UI_SET_KEYBIT, key) < 0) return perror("button bit"), 1;
    for (int axis = REL_X; axis <= REL_WHEEL; ++axis)
        if (axis == REL_X || axis == REL_Y || axis == REL_WHEEL)
            if (ioctl(fd, UI_SET_RELBIT, axis) < 0) return perror("axis bit"), 1;
    struct uinput_setup setup;
    memset(&setup, 0, sizeof setup);
    strcpy(setup.name, "PocketNT test mouse");
    setup.id.bustype = BUS_USB;
    setup.id.vendor = 0x1209;
    setup.id.product = 0x0002;
    if (ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) return perror("create"), 1;
    usleep(1500000);
    char line[128];
    while (fgets(line, sizeof line, stdin)) {
        int x, y, ok = 1;
        if (sscanf(line, "wait %d", &x) == 1 && x >= 0) { usleep((unsigned int) x * 1000); continue; }
        if (sscanf(line, "move %d %d", &x, &y) == 2)
            ok = send_event(fd, EV_REL, REL_X, x) && send_event(fd, EV_REL, REL_Y, y);
        else if (sscanf(line, "wheel %d", &x) == 1) ok = send_event(fd, EV_REL, REL_WHEEL, x);
        else if (sscanf(line, "button %d %d", &x, &y) == 2 && x >= BTN_LEFT && x <= BTN_MIDDLE && y >= 0 && y <= 1)
            ok = send_event(fd, EV_KEY, (unsigned short) x, y);
        if (!ok || !send_event(fd, EV_SYN, SYN_REPORT, 0)) return perror("input"), 1;
    }
    ioctl(fd, UI_DEV_DESTROY);
    close(fd);
    return 0;
}
