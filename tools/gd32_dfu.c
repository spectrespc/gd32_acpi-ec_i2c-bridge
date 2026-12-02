// gd32_dfu — минимальный DFU-клиент для GD32E103 без libusb/dfu-util.
//
// Использует только Linux usbfs (/dev/bus/usb) и i2c-dev:
//   1) находит CP2112-адаптер и пишет виртуальный регистр 0x0D = 1
//      (перезагрузка в DFU);
//   2) ждёт 28e9:0004;
//   3) выполняет plain DFU: DNLOAD блоками с 0, UPLOAD-проверка, манифест.
//
// Сборка (Luckfox):
//   arm-rockchip830-linux-uclibcgnueabihf-gcc -static -O2 tools/gd32_dfu.c -o gd32_dfu
// На хосте:
//   cc -O2 -Wall -Wextra tools/gd32_dfu.c -o build/tools/gd32_dfu
//
// Использование:
//   gd32_dfu flash build/bridge/bridge.bin [--no-verify] [--no-trigger]
//   gd32_dfu info

#define _GNU_SOURCE

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/i2c-dev.h>
#include <linux/usbdevice_fs.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

#define DFU_VID 0x28E9u
#define DFU_PID 0x0004u
#define VIRT_I2C_ADDR 0x30u
#define VIRT_REG_DFU 0x0Du
#define XFER_SIZE 64u

#define DFU_DNLOAD      1u
#define DFU_UPLOAD      2u
#define DFU_GETSTATUS   3u
#define DFU_CLRSTATUS   4u
#define DFU_ABORT       6u

#define DFU_STATE_IDLE             2u
#define DFU_STATE_DNLOAD_SYNC      3u
#define DFU_STATE_DNBUSY           4u
#define DFU_STATE_DNLOAD_IDLE      5u
#define DFU_STATE_MANIFEST_SYNC    6u
#define DFU_STATE_MANIFEST         7u
#define DFU_STATE_MANIFEST_WAIT_RST 8u
#define DFU_STATE_UPLOAD_IDLE      9u

static int read_attr(const char *dir, const char *name, char *out, size_t outlen)
{
    char path[512];
    FILE *f;
    size_t n;

    snprintf(path, sizeof(path), "%s/%s", dir, name);
    f = fopen(path, "r");
    if (f == NULL) {
        return -1;
    }
    if (fgets(out, (int)outlen, f) == NULL) {
        fclose(f);
        return -1;
    }
    fclose(f);
    n = strlen(out);
    while ((n > 0u) && ((out[n - 1u] == '\n') || (out[n - 1u] == '\r'))) {
        out[--n] = '\0';
    }
    return 0;
}

static int find_dfu(char *path, size_t pathlen)
{
    DIR *d;
    struct dirent *ent;

    d = opendir("/sys/bus/usb/devices");
    if (d == NULL) {
        return -1;
    }
    while ((ent = readdir(d)) != NULL) {
        char dir[512];
        char vid[16];
        char pid[16];
        char bus[16];
        char dev[16];
        unsigned long v;
        unsigned long p;

        if (ent->d_name[0] == '.') {
            continue;
        }
        snprintf(dir, sizeof(dir), "/sys/bus/usb/devices/%s", ent->d_name);
        if (read_attr(dir, "idVendor", vid, sizeof(vid)) != 0) {
            continue;
        }
        if (read_attr(dir, "idProduct", pid, sizeof(pid)) != 0) {
            continue;
        }
        v = strtoul(vid, NULL, 16);
        p = strtoul(pid, NULL, 16);
        if ((v != DFU_VID) || (p != DFU_PID)) {
            continue;
        }
        if ((read_attr(dir, "busnum", bus, sizeof(bus)) != 0) ||
            (read_attr(dir, "devnum", dev, sizeof(dev)) != 0)) {
            continue;
        }
        snprintf(path, pathlen, "/dev/bus/usb/%03lu/%03lu",
                 strtoul(bus, NULL, 10), strtoul(dev, NULL, 10));
        closedir(d);
        return 0;
    }
    closedir(d);
    return -1;
}

static int usb_ctrl(int fd, uint8_t type, uint8_t req, uint16_t value,
                    uint16_t index, void *data, uint16_t len)
{
    struct usbdevfs_ctrltransfer ctrl;
    int r;

    memset(&ctrl, 0, sizeof(ctrl));
    ctrl.bRequestType = type;
    ctrl.bRequest = req;
    ctrl.wValue = value;
    ctrl.wIndex = index;
    ctrl.wLength = len;
    ctrl.timeout = 5000;
    ctrl.data = data;
    r = ioctl(fd, USBDEVFS_CONTROL, &ctrl);
    if (r < 0) {
        return -errno;
    }
    return r;
}

static int claim_interface(int fd, unsigned int iface)
{
    int i;

    /* Интерфейс может быть временно занят при перечислении/старом
     * устройстве; libusb делает detach, нам достаточно retry. */
    (void)ioctl(fd, USBDEVFS_DISCONNECT, &iface);
    for (i = 0; i < 30; i++) {
        if (ioctl(fd, USBDEVFS_CLAIMINTERFACE, &iface) == 0) {
            return 0;
        }
        if (errno != EBUSY) {
            return -errno;
        }
        usleep(100000);
    }
    return -EBUSY;
}

static int dfu_status(int fd, uint8_t *state, uint8_t *status)
{
    uint8_t st[6];
    int r = usb_ctrl(fd, 0xA1u, DFU_GETSTATUS, 0u, 0u, st, sizeof(st));
    uint32_t poll;

    if (r < 0) {
        return r;
    }
    if (r != (int)sizeof(st)) {
        return -EIO;
    }
    *status = st[0];
    *state = st[4];
    poll = (uint32_t)st[1] | ((uint32_t)st[2] << 8) | ((uint32_t)st[3] << 16);
    if (poll > 100000u) {
        poll = 100000u;
    }
    if (poll > 0u) {
        usleep(poll);
    }
    return 0;
}

static int dfu_wait_idle(int fd)
{
    int i;

    for (i = 0; i < 200; i++) {
        uint8_t state = 0u;
        uint8_t status = 0u;
        int r = dfu_status(fd, &state, &status);

        if (r < 0) {
            return r;
        }
        if ((state == DFU_STATE_IDLE) || (state == DFU_STATE_DNLOAD_IDLE) ||
            (state == DFU_STATE_UPLOAD_IDLE)) {
            return (status == 0u) ? 0 : -EIO;
        }
        if ((state == DFU_STATE_DNLOAD_SYNC) || (state == DFU_STATE_DNBUSY)) {
            usleep(1000);
            continue;
        }
        return -EIO;
    }
    return -ETIMEDOUT;
}

static int dfu_download(int fd, uint32_t block, const uint8_t *data, uint16_t len)
{
    int r = usb_ctrl(fd, 0x21u, DFU_DNLOAD, (uint16_t)block, 0u,
                     (void *)data, len);

    if (r < 0) {
        return r;
    }
    return dfu_wait_idle(fd);
}

static int dfu_verify(int fd, const uint8_t *data, size_t size)
{
    uint8_t buf[XFER_SIZE];
    uint32_t block;
    uint32_t blocks = (uint32_t)((size + XFER_SIZE - 1u) / XFER_SIZE);

    for (block = 0u; block < blocks; block++) {
        size_t off = (size_t)block * XFER_SIZE;
        uint16_t len = (uint16_t)((size - off) > XFER_SIZE ? XFER_SIZE : (size - off));
        int r = usb_ctrl(fd, 0xA1u, DFU_UPLOAD, (uint16_t)block, 0u, buf, len);

        if (r < 0) {
            return r;
        }
        if ((r != (int)len) || (memcmp(buf, data + off, len) != 0)) {
            fprintf(stderr, "verify failed at block %u\n", block);
            return -EIO;
        }
        if ((block & 31u) == 31u) {
            fprintf(stderr, "\rverify %u/%u", block + 1u, blocks);
        }
    }
    fprintf(stderr, "\rverify %u/%u\n", blocks, blocks);
    return 0;
}

static int dfu_manifest(int fd, uint32_t blocks)
{
    int i;
    int r = usb_ctrl(fd, 0x21u, DFU_DNLOAD, (uint16_t)blocks, 0u, NULL, 0u);

    if (r < 0) {
        return r;
    }

    for (i = 0; i < 100; i++) {
        uint8_t state = 0u;
        uint8_t status = 0u;
        r = dfu_status(fd, &state, &status);
        if (r < 0) {
            /* Устройство уже перезагрузилось — это успех. */
            return 0;
        }
        if ((state == DFU_STATE_MANIFEST_SYNC) ||
            (state == DFU_STATE_MANIFEST) ||
            (state == DFU_STATE_MANIFEST_WAIT_RST)) {
            usleep(100000);
            continue;
        }
        if (state == DFU_STATE_IDLE) {
            return (status == 0u) ? 0 : -EIO;
        }
        usleep(10000);
    }
    return 0; /* сброс мог уже произойти */
}

static int trigger_dfu(void)
{
    char namepath[256];
    char name[128];
    int i;

    for (i = 0; i < 64; i++) {
        int fd;
        unsigned char cmd[2] = {VIRT_REG_DFU, 0x01u};
        char dir[256];

        snprintf(dir, sizeof(dir), "/sys/class/i2c-dev/i2c-%d", i);
        if (read_attr(dir, "name", name, sizeof(name)) != 0) {
            continue;
        }
        if (strstr(name, "CP2112") == NULL) {
            continue;
        }
        snprintf(namepath, sizeof(namepath), "/dev/i2c-%d", i);
        fd = open(namepath, O_RDWR);
        if (fd < 0) {
            continue;
        }
        if (ioctl(fd, I2C_SLAVE, VIRT_I2C_ADDR) < 0) {
            close(fd);
            continue;
        }
        /* Проверяем, что на 0x30 действительно наш контроллер (ID 0x57),
         * а не другой CP2112-адаптер на хосте. */
        {
            unsigned char reg = 0x00u;
            unsigned char id = 0x00u;
            if ((write(fd, &reg, 1) != 1) || (read(fd, &id, 1) != 1) ||
                (id != 0x57u)) {
                close(fd);
                continue;
            }
        }
        if (write(fd, cmd, sizeof(cmd)) == (ssize_t)sizeof(cmd)) {
            close(fd);
            return 0;
        }
        close(fd);
    }
    return -1;
}

static int wait_dfu(char *path, size_t pathlen, int seconds)
{
    int i;

    for (i = 0; i < seconds * 10; i++) {
        if (find_dfu(path, pathlen) == 0) {
            return 0;
        }
        usleep(100000);
    }
    return -1;
}

static uint8_t *read_file(const char *name, size_t *size)
{
    FILE *f = fopen(name, "rb");
    long len;
    uint8_t *buf;

    if (f == NULL) {
        fprintf(stderr, "open %s: %s\n", name, strerror(errno));
        return NULL;
    }
    if ((fseek(f, 0, SEEK_END) != 0) || ((len = ftell(f)) <= 0)) {
        fprintf(stderr, "size %s failed\n", name);
        fclose(f);
        return NULL;
    }
    rewind(f);
    buf = malloc((size_t)len);
    if (buf == NULL) {
        fclose(f);
        return NULL;
    }
    if (fread(buf, 1u, (size_t)len, f) != (size_t)len) {
        fprintf(stderr, "read %s failed\n", name);
        free(buf);
        fclose(f);
        return NULL;
    }
    fclose(f);
    *size = (size_t)len;
    return buf;
}

static int cmd_flash(const char *file, int verify, int do_trigger)
{
    uint8_t *data;
    size_t size = 0u;
    char path[256];
    int fd;
    unsigned int iface = 0u;
    uint32_t blocks;
    uint32_t block;

    data = read_file(file, &size);
    if (data == NULL) {
        return 1;
    }
    printf("image: %s, %zu bytes, %u blocks\n", file, size,
           (unsigned)((size + XFER_SIZE - 1u) / XFER_SIZE));

    if (find_dfu(path, sizeof(path)) != 0) {
        if (!do_trigger) {
            fprintf(stderr, "DFU device not found (trigger disabled)\n");
            free(data);
            return 1;
        }
        printf("requesting DFU via CP2112 register 0x0D...\n");
        if (trigger_dfu() != 0) {
            fprintf(stderr, "no CP2112 adapter / trigger failed\n");
            free(data);
            return 1;
        }
        if (wait_dfu(path, sizeof(path), 10) != 0) {
            fprintf(stderr, "DFU device did not appear\n");
            free(data);
            return 1;
        }
    }
    printf("DFU device: %s\n", path);

    fd = open(path, O_RDWR);
    if (fd < 0) {
        fprintf(stderr, "open %s: %s (run as root?)\n", path, strerror(errno));
        free(data);
        return 1;
    }
    if (claim_interface(fd, iface) != 0) {
        fprintf(stderr, "claim interface: %s\n", strerror(errno));
        close(fd);
        free(data);
        return 1;
    }

    if (dfu_wait_idle(fd) != 0) {
        fprintf(stderr, "DFU not idle\n");
        goto fail;
    }

    blocks = (uint32_t)((size + XFER_SIZE - 1u) / XFER_SIZE);
    for (block = 0u; block < blocks; block++) {
        size_t off = (size_t)block * XFER_SIZE;
        uint16_t len = (uint16_t)((size - off) > XFER_SIZE ? XFER_SIZE : (size - off));
        int r = dfu_download(fd, block, data + off, len);

        if (r != 0) {
            fprintf(stderr, "\ndownload block %u: %d\n", block, r);
            goto fail;
        }
        if ((block & 31u) == 31u) {
            fprintf(stderr, "\rdownload %u/%u", block + 1u, blocks);
        }
    }
    fprintf(stderr, "\rdownload %u/%u\n", blocks, blocks);

    if (verify) {
        /* После DNLOAD состояние DNLOAD_IDLE; ABORT возвращает IDLE,
         * после чего UPLOAD разрешён (и в нашем BL, и по спецификации). */
        (void)usb_ctrl(fd, 0x21u, DFU_ABORT, 0u, 0u, NULL, 0u);
        if (dfu_wait_idle(fd) != 0) {
            fprintf(stderr, "abort before verify failed\n");
            goto fail;
        }
        if (dfu_verify(fd, data, size) != 0) {
            goto fail;
        }
        (void)usb_ctrl(fd, 0x21u, DFU_ABORT, 0u, 0u, NULL, 0u);
        (void)dfu_wait_idle(fd);
    }

    if (dfu_manifest(fd, blocks) != 0) {
        fprintf(stderr, "manifest failed\n");
        goto fail;
    }
    printf("Done! device will reboot into the application\n");
    ioctl(fd, USBDEVFS_RELEASEINTERFACE, &iface);
    close(fd);
    free(data);
    return 0;

fail:
    ioctl(fd, USBDEVFS_RELEASEINTERFACE, &iface);
    close(fd);
    free(data);
    return 1;
}

static int cmd_info(void)
{
    char path[256];

    if (find_dfu(path, sizeof(path)) != 0) {
        printf("DFU device %04x:%04x not found\n", DFU_VID, DFU_PID);
        return 1;
    }
    printf("DFU device: %s\n", path);
    return 0;
}

int main(int argc, char **argv)
{
    int verify = 1;
    int do_trigger = 1;
    int i;

    if (argc < 2) {
        fprintf(stderr, "usage: %s flash <file> [--no-verify] [--no-trigger]\n"
                        "       %s info\n", argv[0], argv[0]);
        return 1;
    }
    if (strcmp(argv[1], "info") == 0) {
        return cmd_info();
    }
    if (strcmp(argv[1], "flash") != 0) {
        fprintf(stderr, "unknown command: %s\n", argv[1]);
        return 1;
    }
    if (argc < 3) {
        fprintf(stderr, "flash: missing file\n");
        return 1;
    }
    for (i = 3; i < argc; i++) {
        if (strcmp(argv[i], "--no-verify") == 0) {
            verify = 0;
        } else if (strcmp(argv[i], "--no-trigger") == 0) {
            do_trigger = 0;
        } else {
            fprintf(stderr, "unknown option: %s\n", argv[i]);
            return 1;
        }
    }
    return cmd_flash(argv[2], verify, do_trigger);
}