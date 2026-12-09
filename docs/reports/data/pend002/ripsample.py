"""Sample the instruction pointer of a process's busiest threads and attribute samples to modules (+ top offsets)."""
import collections
import ctypes
import ctypes.wintypes as wt
import json
import sys
import time

k32 = ctypes.WinDLL("kernel32", use_last_error=True)
psapi = ctypes.WinDLL("psapi", use_last_error=True)
ntdll = ctypes.WinDLL("ntdll")

PROCESS_QUERY_INFORMATION, PROCESS_VM_READ = 0x400, 0x10
THREAD_ALL = 0x001F03FF
TH32CS_SNAPTHREAD = 0x4
CONTEXT_CONTROL = 0x00100001


class THREADENTRY32(ctypes.Structure):
    _fields_ = [("dwSize", wt.DWORD), ("cntUsage", wt.DWORD), ("th32ThreadID", wt.DWORD),
                ("th32OwnerProcessID", wt.DWORD), ("tpBasePri", ctypes.c_long),
                ("tpDeltaPri", ctypes.c_long), ("dwFlags", wt.DWORD)]


class MODULEINFO(ctypes.Structure):
    _fields_ = [("lpBaseOfDll", ctypes.c_void_p), ("SizeOfImage", wt.DWORD), ("EntryPoint", ctypes.c_void_p)]


class FILETIME(ctypes.Structure):
    _fields_ = [("lo", wt.DWORD), ("hi", wt.DWORD)]


def threads(pid):
    snap = k32.CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0)
    te = THREADENTRY32()
    te.dwSize = ctypes.sizeof(te)
    out = []
    ok = k32.Thread32First(snap, ctypes.byref(te))
    while ok:
        if te.th32OwnerProcessID == pid:
            out.append(te.th32ThreadID)
        ok = k32.Thread32Next(snap, ctypes.byref(te))
    k32.CloseHandle(snap)
    return out


def cpu_ms(h):
    c, e, kt, ut = FILETIME(), FILETIME(), FILETIME(), FILETIME()
    k32.GetThreadTimes(h, ctypes.byref(c), ctypes.byref(e), ctypes.byref(kt), ctypes.byref(ut))
    return (((kt.hi << 32) | kt.lo) + ((ut.hi << 32) | ut.lo)) / 1e4


def modules(pid):
    hp = k32.OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, False, pid)
    arr = (ctypes.c_void_p * 1024)()
    need = wt.DWORD()
    psapi.EnumProcessModulesEx(hp, arr, ctypes.sizeof(arr), ctypes.byref(need), 3)
    mods = []
    for i in range(need.value // ctypes.sizeof(ctypes.c_void_p)):
        name = ctypes.create_unicode_buffer(260)
        psapi.GetModuleBaseNameW(hp, ctypes.c_void_p(arr[i]), name, 260)
        mi = MODULEINFO()
        psapi.GetModuleInformation(hp, ctypes.c_void_p(arr[i]), ctypes.byref(mi), ctypes.sizeof(mi))
        mods.append((mi.lpBaseOfDll, mi.lpBaseOfDll + mi.SizeOfImage, name.value))
    k32.CloseHandle(hp)
    return mods


def main():
    pid, seconds, out = int(sys.argv[1]), float(sys.argv[2]), sys.argv[3]
    tids = threads(pid)
    hs = {t: k32.OpenThread(THREAD_ALL, False, t) for t in tids}
    t0 = {t: cpu_ms(h) for t, h in hs.items()}
    time.sleep(2)
    busy = sorted(((cpu_ms(h) - t0[t]) / 2000, t) for t, h in hs.items())[::-1][:3]
    mods = modules(pid)
    ctx = ctypes.create_string_buffer(1232 + 16)
    addr = (ctypes.addressof(ctx) + 15) & ~15
    pctx = ctypes.c_void_p(addr)
    counts = {t: collections.Counter() for _, t in busy}
    offs = {t: collections.Counter() for _, t in busy}
    end = time.time() + seconds
    n = 0
    while time.time() < end:
        for _, t in busy:
            h = hs[t]
            if k32.SuspendThread(h) == 0xFFFFFFFF:
                continue
            ctypes.c_uint32.from_address(addr + 0x30).value = CONTEXT_CONTROL
            if k32.GetThreadContext(h, pctx):
                rip = ctypes.c_uint64.from_address(addr + 0xF8).value
                m = next((nm for lo, hi, nm in mods if lo <= rip < hi), "?")
                counts[t][m] += 1
                base = next((lo for lo, hi, nm in mods if lo <= rip < hi), 0)
                offs[t][f"{m}+{(rip - base) >> 8 << 8:#x}"] += 1
            k32.ResumeThread(h)
        n += 1
        time.sleep(0.002)
    res = {"samples_per_thread": n, "threads": []}
    for share, t in busy:
        tot = sum(counts[t].values()) or 1
        res["threads"].append({
            "tid": t, "cpu_share": round(share, 2),
            "modules": {m: round(c / tot, 3) for m, c in counts[t].most_common(8)},
            "hot_256B_blocks": {k: round(c / tot, 3) for k, c in offs[t].most_common(8)},
        })
    print(json.dumps(res, indent=1))
    open(out, "w").write(json.dumps(res, indent=1))


main()
