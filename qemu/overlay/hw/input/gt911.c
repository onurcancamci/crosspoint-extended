/*
 * Goodix GT911 touch controller I2C model (Xteink X4 Pro).
 */
#include "qemu/osdep.h"
#include "qemu/module.h"
#include "hw/input/gt911.h"

static uint8_t gt911_status(X4ProGt911State *s)
{
    uint8_t status = 0;
    if (s->touching || s->release_pending || s->home_down || s->home_release_pending) {
        status |= 0x80;
    }
    if (s->touching) {
        status |= 0x01;
    }
    if (s->home_down) {
        status |= 0x10;
    }
    return status;
}

static uint8_t gt911_read_reg(X4ProGt911State *s, uint16_t reg)
{
    if (reg == 0x814e) {
        return gt911_status(s);
    }
    if (reg >= 0x8150 && reg < 0x8158) {
        uint8_t rec[8] = {0};
        if (s->touching) {
            rec[0] = s->raw_x & 0xff;
            rec[1] = (s->raw_x >> 8) & 0xff;
            rec[2] = s->raw_y & 0xff;
            rec[3] = (s->raw_y >> 8) & 0xff;
            rec[4] = 0x0a;
        }
        return rec[reg - 0x8150];
    }
    if (reg >= 0x8047 && reg <= 0x80ff) {
        /* self-loaded config table: report idle low-level mode at 0x804d */
        if (reg == 0x804d) return 0x02;
        return 0x00;
    }
    return 0;
}

static int gt911_event(I2CSlave *dev, enum i2c_event event)
{
    X4ProGt911State *s = X4PRO_GT911(dev);
    switch (event) {
    case I2C_START_SEND:
        s->reg_bytes = 0;
        break;
    case I2C_START_RECV:
        break;
    case I2C_FINISH:
    case I2C_NACK:
        break;
    default:
        return -1;
    }
    return 0;
}

static int gt911_send(I2CSlave *dev, uint8_t data)
{
    X4ProGt911State *s = X4PRO_GT911(dev);
    if (s->reg_bytes == 0) {
        s->reg = (uint16_t)data << 8;
        s->reg_bytes = 1;
    } else if (s->reg_bytes == 1) {
        s->reg |= data;
        s->reg_bytes = 2;
    } else {
        if (s->reg == 0x814e && data == 0) {
            if (!s->touching) {
                s->release_pending = false;
            }
            if (!s->home_down) {
                s->home_release_pending = false;
            }
        }
        s->reg++;
    }
    return 0;
}

static uint8_t gt911_recv(I2CSlave *dev)
{
    X4ProGt911State *s = X4PRO_GT911(dev);
    uint8_t b = gt911_read_reg(s, s->reg);
    s->reg++;
    return b;
}

static void gt911_reset(DeviceState *dev)
{
    X4ProGt911State *s = X4PRO_GT911(dev);
    s->reg = 0;
    s->reg_bytes = 0;
    s->touching = false;
    s->release_pending = false;
    s->home_down = false;
    s->home_release_pending = false;
}

void x4pro_gt911_set_touch(X4ProGt911State *s, bool down, uint16_t raw_x, uint16_t raw_y)
{
    if (down) {
        s->touching = true;
        s->release_pending = false;
        s->raw_x = raw_x;
        s->raw_y = raw_y;
    } else {
        if (s->touching) {
            s->release_pending = true;
        }
        s->touching = false;
    }
}

void x4pro_gt911_set_home(X4ProGt911State *s, bool down)
{
    if (down) {
        s->home_down = true;
        s->home_release_pending = false;
    } else {
        if (s->home_down) {
            s->home_release_pending = true;
        }
        s->home_down = false;
    }
}

static void gt911_class_init(ObjectClass *klass, void *data)
{
    DeviceClass *dc = DEVICE_CLASS(klass);
    I2CSlaveClass *k = I2C_SLAVE_CLASS(klass);
    k->event = gt911_event;
    k->send = gt911_send;
    k->recv = gt911_recv;
    dc->legacy_reset = gt911_reset;
    dc->desc = "X4 Pro GT911 touch controller";
}

static const TypeInfo gt911_info = {
    .name = TYPE_X4PRO_GT911,
    .parent = TYPE_I2C_SLAVE,
    .instance_size = sizeof(X4ProGt911State),
    .class_init = gt911_class_init,
};

static void gt911_register_types(void)
{
    type_register_static(&gt911_info);
}

type_init(gt911_register_types)
