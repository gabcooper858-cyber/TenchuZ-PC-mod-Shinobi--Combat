#!/usr/bin/env python3
"""Writes the plugin's grappling-hook animation over one motion of DATA/MOTION/player.m.

Usage: make_hook_motion.py <player.m> <motion index> <out player.m> [--span A,B]

--span A,B plays only the A..B seconds slice of the pose timeline over the motion's length (default: from 0 s, real time).
Run it once per motion, feeding each output to the next (e.g. 95 --span 0,0.17 then 94 --span 0.30,0.80).

The pose timeline below is original work (ready -> throw -> fly -> arrive, a lean-forward pull with the throwing arm
extended and the legs trailing). The file layout stays byte-identical: only the values of the rotation and position keys
of the chosen motion change, resampled at that motion's own key times. Use it only on your own copy of the game's files;
the output is a private mod file (mods/files/<name>/DATA/MOTION/player.m), never something to publish.
"""
import struct, sys
import numpy as np
from scipy.spatial.transform import Rotation as Rot, Slerp

BONES = ['ROOT','KOSHI','HARA','MUNE','KUBI','ATAMA','KATA_L','UDE_U_L','UDE_D_L','TE_L','N_BUKI_L','SODE_D_L','SODE_U_L',
         'KATA_R','UDE_U_R','UDE_D_R','TE_R','N_BUKI_R','SODE_D_R','SODE_U_R','ASHI_U_L','ASHI_D_L','KAKATO_L','ASHI_U_R',
         'ASHI_D_R','KAKATO_R','N_SUB_1','N_SUB_2']
PARENT = {'ROOT':None,'KOSHI':'ROOT','HARA':'KOSHI','MUNE':'HARA','KUBI':'MUNE','ATAMA':'KUBI','KATA_L':'MUNE','UDE_U_L':'KATA_L',
          'UDE_D_L':'UDE_U_L','TE_L':'UDE_D_L','N_BUKI_L':'TE_L','SODE_D_L':'UDE_D_L','SODE_U_L':'UDE_U_L','KATA_R':'MUNE',
          'UDE_U_R':'KATA_R','UDE_D_R':'UDE_U_R','TE_R':'UDE_D_R','N_BUKI_R':'TE_R','SODE_D_R':'UDE_D_R','SODE_U_R':'UDE_U_R',
          'ASHI_U_L':'KOSHI','ASHI_D_L':'ASHI_U_L','KAKATO_L':'ASHI_D_L','ASHI_U_R':'KOSHI','ASHI_D_R':'ASHI_U_R',
          'KAKATO_R':'ASHI_D_R','N_SUB_1':'ROOT','N_SUB_2':'ROOT'}
# Local offsets of each bone from its parent in the bind pose (the skeleton every human model shares).
BIND = {'ROOT':(0,0,0),'KOSHI':(0,107.3,-3.39),'HARA':(0,0,0),'MUNE':(0,14.71,0.05),'KUBI':(0,24.62,4.48),'ATAMA':(0,7.06,-1.12),
        'KATA_L':(8.33,18.4,3.28),'UDE_U_L':(10.39,-1.85,0),'UDE_D_L':(26.28,-0.93,0.9),'TE_L':(23.15,0,-1.94),
        'N_BUKI_L':(9.79,-1.05,-0.63),'SODE_D_L':(23.19,-10.52,1.49),'SODE_U_L':(26.3,-11.46,2.46),
        'KATA_R':(-8.35,18.42,3.28),'UDE_U_R':(-10.37,-1.89,0),'UDE_D_R':(-26.31,-0.92,1.02),'TE_R':(-23.11,0,-1.91),
        'N_BUKI_R':(-9.82,-1.05,-0.62),'SODE_D_R':(-23.14,-10.52,1.54),'SODE_U_R':(-26.3,-11.47,2.46),
        'ASHI_U_L':(9.31,-16.71,-0.03),'ASHI_D_L':(3.3,-38.74,-1.72),'KAKATO_L':(1.65,-44.0,4.83),
        'ASHI_U_R':(-9.32,-16.71,-0.03),'ASHI_D_R':(-3.26,-38.75,-1.7),'KAKATO_R':(-1.71,-43.99,4.81),
        'N_SUB_1':(0,0,0),'N_SUB_2':(0,0,0)}
TICKS_PER_SECOND = 160 * 30  # 160 ticks per frame, 30 frames per second

# Local Euler angles in degrees ('XYZ' intrinsic: Z first, then Y, then X) from the T-pose the skeleton is bound in.
# The character faces +Z; positive X on the hip pitches the body forward; arms are bound along -X (right) and +X (left).
READY = {'UDE_U_R':(0,0,75),'UDE_U_L':(0,0,-75),'ASHI_U_R':(-4,0,0),'ASHI_D_R':(8,0,0),'ASHI_U_L':(3,0,0),'ASHI_D_L':(6,0,0),'KOSHI':(4,0,0)}
THROW = {'KOSHI':(4,0,0),'HARA':(0,-10,0),'MUNE':(-6,-18,0),'KUBI':(-10,10,0),'ATAMA':(-12,6,0),
         'UDE_U_R':(-50,90,0),'UDE_D_R':(-5,0,0),'UDE_U_L':(0,25,-62),'UDE_D_L':(0,0,-18),
         'ASHI_U_R':(-24,0,0),'ASHI_D_R':(40,0,0),'ASHI_U_L':(18,0,0),'ASHI_D_L':(18,0,0)}
FLY = {'KOSHI':(32,0,0),'HARA':(4,0,0),'MUNE':(4,4,0),'KUBI':(-22,0,0),'ATAMA':(-14,0,0),
       'UDE_U_R':(-64,92,0),'UDE_D_R':(0,0,0),'UDE_U_L':(0,70,-20),'UDE_D_L':(0,0,-26),
       'ASHI_U_R':(16,0,3),'ASHI_D_R':(40,0,0),'ASHI_U_L':(8,0,-3),'ASHI_D_L':(58,0,0)}
ARRIVE = {'KOSHI':(14,0,0),'HARA':(4,0,0),'MUNE':(-4,-8,0),'KUBI':(-14,0,0),'ATAMA':(-8,0,0),
          'UDE_U_R':(-72,90,0),'UDE_D_R':(-10,0,0),'UDE_U_L':(0,10,-48),'UDE_D_L':(0,0,-24),
          'ASHI_U_R':(4,0,0),'ASHI_D_R':(16,0,0),'ASHI_U_L':(-40,0,0),'ASHI_D_L':(70,0,0)}
TIMELINE = [(0.00, READY), (0.12, THROW), (0.30, FLY), (0.62, FLY), (0.80, ARRIVE), (3.0, ARRIVE)]  # seconds

def rot_of(pose, bone):
    return Rot.from_euler('XYZ', pose.get(bone, (0, 0, 0)), degrees=True)

def curve(bone):
    times = [t for t, _ in TIMELINE]
    return Slerp(times, Rot.concatenate([rot_of(p, bone) for _, p in TIMELINE]))

def file_quat(rot):  # the file stores the conjugate of the usual column-vector rotation
    x, y, z, w = rot.as_quat()
    return -x, -y, -z, w

def main():
    span = None
    for a in sys.argv[1:]:
        if a.startswith('--span'):
            span = tuple(float(v) for v in a.split('=',1)[1].split(','))
    args = [a for a in sys.argv[1:] if not a.startswith('--')]
    if len(args) != 3:
        print(__doc__); return 2
    src, motion, out = args[0], int(args[1]), args[2]
    data = bytearray(open(src, 'rb').read())
    nm, nb = struct.unpack('>HH', data[4:8])
    assert data[:4] == b'mOT\0' and nb == 28 and 0 <= motion < nm
    # walk to the motions; remember the rest offsets (bones with a single position key in motion 0)
    off = 8; starts = []
    for m in range(nm):
        length, frames = struct.unpack('>fI', data[off:off+8]); off += 8
        starts.append((off, length)); tracks = []
        for b in range(nb):
            rk, pk = struct.unpack('>HH', data[off:off+4]); tracks.append((off + 4, rk, off + 4 + rk * 20, pk)); off += 4 + rk * 20 + pk * 16
        starts[-1] = (off, length, tracks)
    rest = [np.array(BIND[n]) for n in BONES]
    _, length, tracks = starts[motion]
    print(f'motion {motion}: {length/160:.0f} frames, {length/TICKS_PER_SECOND:.2f} s')
    for b, name in enumerate(BONES):
        ro, rk, po, pk = tracks[b]
        c = curve(name)
        for i in range(rk):
            t, = struct.unpack('>f', data[ro + i*20:ro + i*20 + 4])
            ts = t / TICKS_PER_SECOND if span is None else span[0] + (t / length) * (span[1] - span[0])
            q = file_quat(c(min(max(ts, 0.0), TIMELINE[-1][0])))
            data[ro + i*20 + 4:ro + i*20 + 20] = struct.pack('>4f', *q)
        for i in range(pk):  # in place: no root motion (the plugin moves the player); bones keep their rest offsets
            t, = struct.unpack('>f', data[po + i*16:po + i*16 + 4])
            p = rest[b]
            data[po + i*16 + 4:po + i*16 + 16] = struct.pack('>3f', *p)
    open(out, 'wb').write(data)
    print('written', out)
    return 0

if __name__ == '__main__':
    sys.exit(main())
