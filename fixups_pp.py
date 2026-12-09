#
# SPDX-FileCopyrightText: The LineageOS Project
# SPDX-License-Identifier: Apache-2.0
#

# Patches the sensor modes of CamX sensor module binaries (ParameterParser
# V1.1). Use it as blob_fixup().call(pp_patch, ops, need_tmp_dir=False), where
# ops is a list of (op, mode, *args) tuples, see pp_apply().

import struct

PP_RECORD = {
    'streams': (4, '<I'), 'line_length': (12, '<I'), 'frame_length': (16, '<I'),
    'min_hblank': (20, '<I'), 'min_vblank': (24, '<I'), 'pixel_clock': (28, '<I'),
    'hbin': (32, '<I'), 'vbin': (36, '<I'), 'fps': (40, '<d'),
}
PP_STREAM = {'x': 8, 'y': 12, 'width': 16, 'height': 20}


def pp_parse(data):
    # 64-byte descriptors {id, name[48], ?, offset, size}
    for h in range(0x20, 0x100, 4):
        table, size, one, base = struct.unpack_from('<4I', data, h)
        if one == 1 and size and size % 64 == 0 and 0x30 <= table and table + size == base <= len(data):
            break
    else:
        raise ValueError('no ParameterParser V1.1 descriptor table')
    desc = {}
    for o in range(table, table + size, 64):
        (i,) = struct.unpack_from('<I', data, o)
        name = data[o + 4 : o + 52].split(b'\0')[0].decode()
        off, length = struct.unpack_from('<2I', data, o + 56)
        desc[i] = (name, base + off, length)
    return desc


def pp_nodes(desc, name):
    return [i for i in sorted(desc) if desc[i][0] == name]


def pp_modes(desc):
    # Sensor mode N: N-th streamConfiguration and the regSetting following it
    settings = pp_nodes(desc, 'regSetting')
    return [(c, min(s for s in settings if s > c)) for c in pp_nodes(desc, 'streamConfiguration')]


def pp_regs(data, desc, setting):
    # {register address: offset of its value}
    _, off, length = desc[setting]
    result = {}
    for k in range(length // 40):
        entry = struct.unpack_from('<10I', data, off + 4 + k * 40)
        if entry[3] not in desc or desc[entry[3]][0] != 'registerData':
            break
        result[entry[1]] = desc[entry[3]][1]
    return result


def pp_record(data, desc, config):
    # resolutionData record of the mode with this streamConfiguration
    (rid,) = pp_nodes(desc, 'resolutionData')
    _, off, length = desc[rid]
    pos = data.find(struct.pack('<I', config), off, off + length)
    while pos >= 0:
        if (pos - off) % 4 == 0 and 1 <= struct.unpack_from('<d', data, pos + 32)[0] <= 1000:
            return pos - 8
        pos = data.find(struct.pack('<I', config), pos + 1, off + length)
    raise ValueError('no resolutionData record for %d' % config)


def pp_capability(desc, config):
    # the capability node between this streamConfiguration and the next one
    nxt = min([c for c in pp_nodes(desc, 'streamConfiguration') if c > config], default=1 << 32)
    (cap,) = [i for i in pp_nodes(desc, 'capability') if config < i < nxt]
    return desc[cap][1]


def pp_apply(data, ops):
    desc = pp_parse(data)
    modes = pp_modes(desc)

    def regs(mode):
        return pp_regs(data, desc, modes[mode][1])

    def record(mode):
        return pp_record(data, desc, modes[mode][0])

    def copy(dst, src, size):
        data[dst : dst + size] = data[src : src + size]

    for op, dst, *args in ops:
        if op == 'expect':
            (values,) = args
            for field, value in values.items():
                if field in PP_RECORD:
                    pos, fmt = PP_RECORD[field]
                    assert struct.unpack_from(fmt, data, record(dst) + pos)[0] == value, (dst, field)
                else:
                    off = desc[modes[dst][0]][1] + PP_STREAM[field]
                    assert struct.unpack_from('<I', data, off)[0] == value, (dst, field)
        elif op == 'copy_mode':
            # registers, timing and stream configuration of another mode
            (src,) = args
            d_regs, s_regs = regs(dst), regs(src)
            assert set(d_regs) == set(s_regs)
            for addr, off in s_regs.items():
                copy(d_regs[addr], off, 4)
            copy(record(dst) + 12, record(src) + 12, 36)
            (_, d_off, d_len), (_, s_off, s_len) = desc[modes[dst][0]], desc[modes[src][0]]
            assert d_len == s_len
            copy(d_off, s_off, d_len)
        elif op == 'regs_from':
            # register values of another mode, all registers or only these
            src, addrs = args
            d_regs, s_regs = regs(dst), regs(src)
            for addr in d_regs if addrs is None else addrs:
                if addr in d_regs and addr in s_regs:
                    copy(d_regs[addr], s_regs[addr], 4)
                else:
                    assert addrs is not None, addr
        elif op in ('regs', 'regs16'):
            (values,) = args
            d_regs = regs(dst)
            for addr, value in values.items():
                if op == 'regs':
                    struct.pack_into('<I', data, d_regs[addr], value)
                else:
                    struct.pack_into('<I', data, d_regs[addr], value >> 8)
                    struct.pack_into('<I', data, d_regs[addr + 1], value & 0xFF)
        elif op == 'stream':
            # entry of the stream configuration: 0 image, 1 PDAF
            index, values = args
            off = desc[modes[dst][0]][1] + 32 * index
            for field, value in values.items():
                struct.pack_into('<I', data, off + PP_STREAM[field], value)
        elif op == 'record':
            (values,) = args
            for field, value in values.items():
                pos, fmt = PP_RECORD[field]
                struct.pack_into(fmt, data, record(dst) + pos, value)
        elif op == 'capability':
            # 0 normal, 1 high speed (kept out of normal sensor mode selection)
            (value,) = args
            struct.pack_into('<I', data, pp_capability(desc, modes[dst][0]), value)
        else:
            raise ValueError(op)


def pp_patch(ctx, file, file_path, ops, *args, **kwargs):
    with open(file_path, 'rb') as f:
        data = bytearray(f.read())
    pp_apply(data, ops)
    with open(file_path, 'wb') as f:
        f.write(data)
