/* SPDX-License-Identifier: GPL-2.0-only
 * High-speed USB panel model for QEMU 11.2. POSIX hosts, local transport.
 * Host -> device: 64-byte padded HID packets.
 * Device -> host: endpoint, 24-bit big-endian size, unmodified OUT data.
 */
#include "qemu/osdep.h"
#include "hw/usb/usb.h"
#include "desc.h"
#include "qapi/error.h"
#include "qemu/module.h"
#include "migration/vmstate.h"
#include "qemu/main-loop.h"
#include "qom/object.h"
#include <sys/un.h>
#include <sys/mman.h>
#include "mpe-audio.h"

#define TYPE_MPE_PANEL "usb-maschine-plus"
OBJECT_DECLARE_SIMPLE_TYPE(MPEPanel, MPE_PANEL)

struct MPEPanel {
    USBDevice parent_obj;
    int fd;
    MPEAudioBus *audio;
    uint8_t controls[42];
    uint8_t input[64];
    uint32_t count;
    uint8_t midi[256][4];
    uint32_t midi_read, midi_write;
    uint8_t hid[256][64];
    uint32_t hid_read, hid_write;
};

static const uint8_t mpe_hid[] = {
    0x06, 0x00, 0xff, 0x09, 1, 0xa1, 1,
    0x15, 0, 0x26, 0xff, 0, 0x75, 8,
    0x85, 1, 0x09, 1, 0x95, 41, 0x81, 2,
    0x85, 2, 0x09, 2, 0x95, 63, 0x81, 2,
    0x85, 0x80, 0x09, 3, 0x95, 62, 0x91, 2,
    0x85, 0x81, 0x09, 4, 0x95, 41, 0x91, 2,
    0x85, 0xf4, 0x09, 5, 0x95, 32, 0x91, 2, 0xc0
};

static const USBDescStrings mpe_strings = {
    [1] = "Maschine+ emulator", [2] = "Maschine Plus", [3] = "MPE-0001",
    [4] = "Maschine Plus HID", [5] = "Maschine Plus BD"
};

static const USBDescIface mpe_interfaces[] = {
    {
        .bInterfaceNumber = 0, .bNumEndpoints = 2,
        .bInterfaceClass = 3, .iInterface = 4,
        .ndesc = 1, .descs = (USBDescOther[]) {
            { .data = (uint8_t[]){9, 0x21, 0x11, 1, 0, 1, 0x22, sizeof(mpe_hid), 0} },
        },
        .eps = (USBDescEndpoint[]) {
            { .bEndpointAddress = 0x81, .bmAttributes = 3, .wMaxPacketSize = 64, .bInterval = 4 },
            { .bEndpointAddress = 0x01, .bmAttributes = 3, .wMaxPacketSize = 64, .bInterval = 4 }
        },
    }, {
        .bInterfaceNumber = 1, .bNumEndpoints = 1,
        .bInterfaceClass = 0xff, .bInterfaceSubClass = 0xbd, .iInterface = 5,
        .eps = (USBDescEndpoint[]) {
            { .bEndpointAddress = 2, .bmAttributes = 2, .wMaxPacketSize = 512 }
        },
    }, {
        /* UAC1 output, USB streaming terminal 1 -> speaker terminal 2. */
        .bInterfaceNumber = 2, .bInterfaceClass = 1, .bInterfaceSubClass = 1,
        .ndesc = 3, .descs = (USBDescOther[]) {
            { .data = (uint8_t[]){10, 0x24, 1, 0, 1, 31, 0, 2, 3, 4} },
            { .data = (uint8_t[]){12, 0x24, 2, 1, 1, 1, 0, 4, 0x33, 0, 0, 0} },
            { .data = (uint8_t[]){9, 0x24, 3, 2, 1, 3, 0, 1, 0} },
        },
    }, {
        .bInterfaceNumber = 3, .bInterfaceClass = 1, .bInterfaceSubClass = 2,
    }, {
        .bInterfaceNumber = 3, .bAlternateSetting = 1, .bNumEndpoints = 1,
        .bInterfaceClass = 1, .bInterfaceSubClass = 2,
        .ndesc = 2, .descs = (USBDescOther[]) {
            { .data = (uint8_t[]){7, 0x24, 1, 1, 1, 1, 0} },
            { .data = (uint8_t[]){11, 0x24, 2, 1, 4, 4, 32, 1, 0x80, 0xbb, 0} },
        },
        .eps = (USBDescEndpoint[]) {
            { .bEndpointAddress = 3, .bmAttributes = 0x0d, .wMaxPacketSize = 768,
              .bInterval = 4, .is_audio = 1,
              .extra = (uint8_t[]){7, 0x25, 1, 0, 0, 0, 0} }
        },
    }, {
        /* One USB MIDI 1.0 cable. Jack 1 and 3 are embedded, 2 and 4 external. */
        .bInterfaceNumber = 4, .bNumEndpoints = 2,
        .bInterfaceClass = 1, .bInterfaceSubClass = 3,
        .ndesc = 5, .descs = (USBDescOther[]) {
            { .data = (uint8_t[]){7, 0x24, 1, 0, 1, 65, 0} },
            { .data = (uint8_t[]){6, 0x24, 2, 1, 1, 0} },
            { .data = (uint8_t[]){6, 0x24, 2, 2, 2, 0} },
            { .data = (uint8_t[]){9, 0x24, 3, 1, 3, 1, 2, 1, 0} },
            { .data = (uint8_t[]){9, 0x24, 3, 2, 4, 1, 1, 1, 0} },
        },
        .eps = (USBDescEndpoint[]) {
            { .bEndpointAddress = 4, .bmAttributes = 2, .wMaxPacketSize = 512,
              .is_audio = 1, .extra = (uint8_t[]){5, 0x25, 1, 1, 1} },
            { .bEndpointAddress = 0x84, .bmAttributes = 2, .wMaxPacketSize = 512,
              .is_audio = 1, .extra = (uint8_t[]){5, 0x25, 1, 1, 3} },
        },
    }
};

static const USBDescDevice mpe_device = {
    .bcdUSB = 0x0200, .bMaxPacketSize0 = 64, .bNumConfigurations = 1,
    .confs = (USBDescConfig[]) {
        { .bNumInterfaces = 5, .bConfigurationValue = 1, .bmAttributes = 0x80,
          .bMaxPower = 50, .nif = ARRAY_SIZE(mpe_interfaces), .ifs = mpe_interfaces },
    }
};

static const USBDesc mpe_desc = {
    .id = { .idVendor = 0x17cc, .idProduct = 0x1820, .bcdDevice = 0x0100,
            .iManufacturer = 1, .iProduct = 2, .iSerialNumber = 3 },
    .high = &mpe_device, .str = mpe_strings
};

static bool mpe_send(MPEPanel *s, unsigned ep, const uint8_t *bytes, size_t len)
{
    uint8_t hdr[] = {ep, len >> 16, len >> 8, len};
    for (int i = 0; i < 2; i++) {
        const uint8_t *p = i ? bytes : hdr;
        size_t remain = i ? len : sizeof(hdr);
        while (remain) {
            ssize_t n = send(s->fd, p, remain, 0);
            if (n < 0 && errno == EINTR) {
                continue;
            }
            if (n <= 0) {
                shutdown(s->fd, SHUT_RDWR);
                return false;
            }
            p += n;
            remain -= n;
        }
    }
    return true;
}

static void mpe_control(USBDevice *dev, USBPacket *p, int request, int value,
                       int index, int length, uint8_t *data)
{
    MPEPanel *s = MPE_PANEL(dev);
    if (usb_desc_handle_control(dev, p, request, value, index, length, data) >= 0) {
        return;
    }
    if (request == 0x8106 && (value >> 8) == 0x22 && !index) {
        p->actual_length = MIN(length, sizeof(mpe_hid));
        memcpy(data, mpe_hid, p->actual_length);
    } else if (request == 0xa101 && value == 0x101 && !index) {
        p->actual_length = MIN(length, sizeof(s->controls));
        memcpy(data, s->controls, p->actual_length);
    } else if (request == 0x2109 && !index && length <= 64 &&
               mpe_send(s, 1, data, length)) {
        return;
    } else if (request != 0x210a && request != 0x210b) {
        p->status = USB_RET_STALL;
    }
}

static void mpe_pump(void *opaque)
{
    MPEPanel *s = opaque;
    USBDevice *dev = USB_DEVICE(s);
    for (int i = 0; i < 32; ++i) {
        ssize_t n = recv(s->fd, s->input + s->count, 64 - s->count, MSG_DONTWAIT);
        if (n == 0 || (n < 0 && errno != EAGAIN && errno != EINTR && errno != EWOULDBLOCK)) {
            qemu_set_fd_handler(s->fd, NULL, NULL, NULL);
        }
        if (n <= 0) {
            break;
        }
        s->count += n;
        if (s->count < 64) {
            break;
        }
        s->count = 0;
        if (s->input[0] == 0x7f) {
            if (s->midi_write - s->midi_read < 256) {
                memcpy(s->midi[s->midi_write++ & 255], s->input + 1, 4);
            }
        } else if (s->hid_write - s->hid_read < 256) {
            memcpy(s->hid[s->hid_write++ & 255], s->input, 64);
        }
    }
    if (s->midi_read != s->midi_write) {
        usb_wakeup(usb_ep_get(dev, USB_TOKEN_IN, 4), 0);
    }
    if (s->hid_read != s->hid_write) {
        usb_wakeup(usb_ep_get(dev, USB_TOKEN_IN, 1), 0);
    }
}

static uint64_t mpe_now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

static void mpe_data(USBDevice *dev, USBPacket *p)
{
    MPEPanel *s = MPE_PANEL(dev);
    int ep = p->ep->nr;
    size_t len = p->iov.size;
    if (p->pid == USB_TOKEN_IN && (ep == 1 || ep == 4)) {
        if (ep == 1 && s->hid_read != s->hid_write) {
            uint8_t *in = s->hid[s->hid_read++ & 255];
            if (s->audio && in[0] == 2 && (in[2] >> 4) == 1) {
                uint64_t armed = MPE_GET(s->audio->armed_us);
                if (armed && !MPE_GET(s->audio->first_hid)) {
                    MPE_SET(s->audio->first_hid, mpe_now() - armed);
                }
            }
            if (in[0] == 1) {
                memcpy(s->controls, in, sizeof(s->controls));
            }
            usb_packet_copy(p, in, MIN(len, in[0] == 1 ? 42u : 64u));
        } else if (ep == 4 && s->midi_read != s->midi_write && len >= 4) {
            usb_packet_copy(p, s->midi[s->midi_read++ & 255], 4);
        } else {
            p->status = USB_RET_NAK;
        }
    } else if (p->pid == USB_TOKEN_OUT && ep == 3 && s->audio) {
        int32_t pcm[48][4];
        if (len > sizeof(pcm) || len % 16) {
            p->status = USB_RET_STALL;
            return;
        }
        usb_packet_copy(p, pcm, len);
        if (len) {
            mpe_publish(s->audio, pcm, len / 16, mpe_now());
        }
    } else if (p->pid == USB_TOKEN_OUT && ep >= 1 && ep <= 4 &&
               len <= (ep == 1 ? 64 : ep == 3 ? 768 : ep == 4 ? 512 : 1024 * 1024)) {
        g_autofree uint8_t *buf = g_malloc(MAX(len, 1));
        usb_packet_copy(p, buf, len);
        if (!mpe_send(s, ep, buf, len)) {
            p->status = USB_RET_IOERROR;
        }
    } else {
        p->status = USB_RET_STALL;
    }
}

static void mpe_realize(USBDevice *dev, Error **errp)
{
    MPEPanel *s = MPE_PANEL(dev);
    const char *path = getenv("MPE_BUS");
    struct sockaddr_un addr = { .sun_family = AF_UNIX };
    struct timeval limit = { .tv_sec = 1 };
    s->fd = -1;
    if (!path || strlen(path) >= sizeof(addr.sun_path)) {
        error_setg(errp, "Invalid MPE_BUS path");
        return;
    }
    const char *audio = getenv("MPE_PCM");
    if (audio) {
        int fd = open(audio, O_CREAT | O_EXCL | O_RDWR | O_CLOEXEC, 0600);
        if (fd < 0 || ftruncate(fd, sizeof(MPEAudioBus)) ||
            (s->audio = mmap(NULL, sizeof(MPEAudioBus), PROT_READ | PROT_WRITE,
                             MAP_SHARED, fd, 0)) == MAP_FAILED) {
            error_setg_errno(errp, errno, "Maschine+ emulator PCM");
            if (fd >= 0) close(fd);
            s->audio = NULL;
            return;
        }
        close(fd);
        MPE_SET(s->audio->magic, MPE_MAGIC);
    }
    g_strlcpy(addr.sun_path, path, sizeof(addr.sun_path));
    s->fd = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s->fd < 0 || connect(s->fd, (struct sockaddr *)&addr, sizeof(addr)) < 0 ||
        setsockopt(s->fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof(limit)) < 0) {
        error_setg_errno(errp, errno, "Maschine+ emulator panel connection");
        if (s->audio) {
            munmap(s->audio, sizeof(MPEAudioBus));
            s->audio = NULL;
        }
        if (s->fd >= 0) {
            close(s->fd);
            s->fd = -1;
        }
        return;
    }
    s->controls[0] = 1;
    s->controls[8] = 0x80;
    dev->usb_desc = &mpe_desc;
    usb_desc_init(dev);
    qemu_set_fd_handler(s->fd, mpe_pump, NULL, s);
}

static void mpe_unrealize(USBDevice *dev)
{
    MPEPanel *s = MPE_PANEL(dev);
    if (s->audio) {
        munmap(s->audio, sizeof(MPEAudioBus));
        s->audio = NULL;
    }
    if (s->fd >= 0) {
        qemu_set_fd_handler(s->fd, NULL, NULL, NULL);
        close(s->fd);
        s->fd = -1;
    }
}

/* Session-local snapshots keep the original socket. The host quiesces
 * input before saving. A partial socket message cannot be rewound. */
static int mpe_quiescent(void *opaque)
{
    MPEPanel *s = opaque;
    return s->count ? -EBUSY : 0;
}

static int mpe_loaded(void *opaque, int version_id)
{
    MPEPanel *s = opaque;
    if (s->midi_write - s->midi_read > 256 ||
        s->hid_write - s->hid_read > 256) {
        return -EINVAL;
    }
    s->count = 0;
    return 0;
}

static const VMStateDescription mpe_state = {
    .name = "usb-maschine-plus",
    .version_id = 1,
    .minimum_version_id = 1,
    .pre_save = mpe_quiescent,
    .post_load = mpe_loaded,
    .fields = (const VMStateField[]) {
        VMSTATE_USB_DEVICE(parent_obj, MPEPanel),
        VMSTATE_UINT8_ARRAY(controls, MPEPanel, 42),
        VMSTATE_UINT32(midi_read, MPEPanel),
        VMSTATE_UINT32(midi_write, MPEPanel),
        VMSTATE_UINT8_2DARRAY(midi, MPEPanel, 256, 4),
        VMSTATE_UINT32(hid_read, MPEPanel),
        VMSTATE_UINT32(hid_write, MPEPanel),
        VMSTATE_UINT8_2DARRAY(hid, MPEPanel, 256, 64),
        VMSTATE_END_OF_LIST()
    }
};

static void mpe_class(ObjectClass *klass, const void *data)
{
    USBDeviceClass *uc = USB_DEVICE_CLASS(klass);
    DEVICE_CLASS(klass)->vmsd = &mpe_state;
    uc->realize = mpe_realize;
    uc->unrealize = mpe_unrealize;
    uc->product_desc = "Maschine+ emulator panel";
    uc->handle_attach = usb_desc_attach;
    uc->handle_control = mpe_control;
    uc->handle_data = mpe_data;
}

static const TypeInfo mpe_info = {
    .name = TYPE_MPE_PANEL, .parent = TYPE_USB_DEVICE,
    .instance_size = sizeof(MPEPanel), .class_init = mpe_class
};

static void mpe_register(void)
{
    type_register_static(&mpe_info);
}
type_init(mpe_register)
