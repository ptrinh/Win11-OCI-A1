// An external USB keyboard for tests on a real phone. Root is needed for /dev/uinput on most phones.
// Each input line is "key LINUX_CODE VALUE" (0 up, 1 down, 2 repeat) or "wait MILLISECONDS".
// Unlike adb input keyevent, this goes through Android's physical-keyboard policy.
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
    if (ioctl(fd, UI_SET_EVBIT, EV_KEY) < 0 || ioctl(fd, UI_SET_EVBIT, EV_SYN) < 0) return perror("event bits"), 1;
    for (int key = KEY_ESC; key <= KEY_COMPOSE; ++key)
        if (ioctl(fd, UI_SET_KEYBIT, key) < 0) return perror("key bit"), 1;
    struct uinput_setup setup;
    memset(&setup, 0, sizeof setup);
    strcpy(setup.name, "PocketNT test keyboard");
    setup.id.bustype = BUS_USB;
    setup.id.vendor = 0x1209;
    setup.id.product = 0x0001;
    if (ioctl(fd, UI_DEV_SETUP, &setup) < 0 || ioctl(fd, UI_DEV_CREATE) < 0) return perror("create"), 1;
    usleep(1500000);  // Android has to discover it before its first key.
    char line[128];
    while (fgets(line, sizeof line, stdin)) {
        int code, value;
        if (sscanf(line, "wait %d", &value) == 1 && value >= 0) usleep((unsigned int) value * 1000);
        else if (sscanf(line, "key %d %d", &code, &value) == 2 && code >= KEY_ESC && code <= KEY_COMPOSE && value >= 0 && value <= 2) {
            if (!send_event(fd, EV_KEY, (unsigned short) code, value) || !send_event(fd, EV_SYN, SYN_REPORT, 0))
                return perror("key"), 1;
        }
    }
    ioctl(fd, UI_DEV_DESTROY);
    close(fd);
    return 0;
}
