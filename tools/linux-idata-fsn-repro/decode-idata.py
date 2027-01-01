#!/usr/bin/env python3
"""Emit one CSV row per I-DATA chunk in an Ethernet/raw-IP classic pcap."""
import csv
import socket
import struct
import sys

def u16(b, n): return struct.unpack_from("!H", b, n)[0]
def u32(b, n): return struct.unpack_from("!I", b, n)[0]

def get_udp(frame, linktype):
    if linktype == 1:
        if len(frame) < 14: return None
        et, off = u16(frame, 12), 14
        while et in (0x8100, 0x88a8, 0x9100):
            if len(frame) < off + 4: return None
            et, off = u16(frame, off + 2), off + 4
        version = 4 if et == 0x0800 else 6 if et == 0x86dd else 0
    elif linktype == 101:
        version = frame[0] >> 4 if frame else 0
        off = 0
    else:
        return None
    if version == 4:
        if len(frame) < off + 20: return None
        hlen = (frame[off] & 15) * 4
        if frame[off + 9] != 17 or hlen < 20: return None
        src = socket.inet_ntop(socket.AF_INET, frame[off+12:off+16])
        dst = socket.inet_ntop(socket.AF_INET, frame[off+16:off+20])
        off += hlen
    elif version == 6:
        if len(frame) < off + 40 or frame[off+6] != 17: return None
        src = socket.inet_ntop(socket.AF_INET6, frame[off+8:off+24])
        dst = socket.inet_ntop(socket.AF_INET6, frame[off+24:off+40])
        off += 40
    else:
        return None
    if len(frame) < off + 8: return None
    sport, dport, length = struct.unpack_from("!HHH", frame, off)
    if length < 8 or len(frame) < off + length: return None
    return src, sport, dst, dport, frame[off+8:off+length]

def packets(path):
    with open(path, "rb") as f:
        h = f.read(24)
        if len(h) != 24: raise ValueError("not classic pcap")
        endian = {b"\xd4\xc3\xb2\xa1":"<", b"\xa1\xb2\xc3\xd4":">",
                  b"\x4d\x3c\xb2\xa1":"<", b"\xa1\xb2\x3c\x4d":">"}.get(h[:4])
        if not endian: raise ValueError("pcapng/unknown pcap format")
        resolution = 1_000_000_000 if h[:4] in (b"\x4d\x3c\xb2\xa1", b"\xa1\xb2\x3c\x4d") else 1_000_000
        linktype = struct.unpack_from(endian+"I", h, 20)[0]
        while True:
            r = f.read(16)
            if not r: break
            if len(r) != 16: raise ValueError("truncated pcap record")
            seconds, fraction, size, _ = struct.unpack(endian+"IIII", r)
            frame = f.read(size)
            if len(frame) != size: raise ValueError("truncated pcap frame")
            yield linktype, frame, seconds + fraction / resolution

def main():
    if len(sys.argv) != 2:
        print("usage: decode-idata.py capture.pcap", file=sys.stderr); return 2
    w = csv.writer(sys.stdout)
    w.writerow(["timestamp_s","src_ip","src_udp","dst_ip","dst_udp","tsn","sid","flags","B","M","E","U","mid","ppid","fsn","chunk_length"])
    count = 0
    for link, frame, timestamp in packets(sys.argv[1]):
        udp = get_udp(frame, link)
        if udp is None: continue
        src, sp, dst, dp, sctp = udp
        if len(sctp) < 12: continue
        off = 12
        while off + 4 <= len(sctp):
            typ, flags, length = sctp[off], sctp[off+1], u16(sctp, off+2)
            if length < 4 or off + length > len(sctp): break
            if typ == 64 and length >= 20:
                tsn, sid, mid, field = u32(sctp,off+4),u16(sctp,off+8),u32(sctp,off+12),u32(sctp,off+16)
                b, e, unordered = bool(flags&2), bool(flags&1), bool(flags&4)
                middle = not b and not e
                w.writerow([f"{timestamp:.9f}",src,sp,dst,dp,tsn,sid,f"0x{flags:02x}",int(b),int(middle),int(e),int(unordered),mid,field if b else "",field if not b else "",length])
                count += 1
            off += (length + 3) & ~3
    print(f"decoded {count} I-DATA chunks", file=sys.stderr)
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
