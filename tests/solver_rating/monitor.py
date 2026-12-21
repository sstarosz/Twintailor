"""Windows CPU utilization during a fixture, excluding the probe's own process."""
import ctypes
import os
import subprocess
import time


def utilization(start, end):
    idle, kernel, user, process = (b-a for a,b in zip(start,end))
    capacity = kernel+user  # Windows includes idle time in the kernel counter.
    if min(idle,kernel,user,process)<0 or capacity<=0 or idle>capacity:
        return None
    busy = capacity-idle
    return dict(background=100*max(0,busy-process)/capacity,
                probe=100*process/capacity, total=100*busy/capacity)


class WindowsCPU:
    def __init__(self):
        if os.name!="nt" or (os.cpu_count() or 0)>64:
            raise OSError("CPU accounting requires Windows with one processor group")
        self.api = ctypes.WinDLL("kernel32", use_last_error=True)
        self.api.OpenProcess.restype = ctypes.c_void_p

    def snapshot(self, handle=None):
        tick = ctypes.c_ulonglong
        idle, kernel, user = tick(),tick(),tick()
        if not self.api.GetSystemTimes(ctypes.byref(idle),ctypes.byref(kernel),ctypes.byref(user)):
            raise ctypes.WinError(ctypes.get_last_error())
        cpu = 0
        if handle:
            created, exited, k, u = tick(),tick(),tick(),tick()
            if not self.api.GetProcessTimes(handle,ctypes.byref(created),ctypes.byref(exited),
                                            ctypes.byref(k),ctypes.byref(u)):
                raise ctypes.WinError(ctypes.get_last_error())
            cpu = k.value+u.value
        return idle.value,kernel.value,user.value,cpu


def monitored(cmd, env, cwd, stream):
    cpu = WindowsCPU()
    before = cpu.snapshot()
    time.sleep(.5)
    previous = cpu.snapshot()
    idle = utilization(before,previous)
    samples = []
    start = time.perf_counter()
    with subprocess.Popen(cmd, env=env, cwd=cwd, stdout=stream, stderr=subprocess.STDOUT) as proc:
        handle = ctypes.c_void_p(cpu.api.OpenProcess(0x1000, False, proc.pid))
        try:
            if not handle:
                raise ctypes.WinError(ctypes.get_last_error())
            last = start
            while True:
                try:
                    code = proc.wait(timeout=.5)
                except subprocess.TimeoutExpired:
                    code = None
                now = time.perf_counter()
                if now-start>1000:
                    raise subprocess.TimeoutExpired(cmd,1000)
                current = cpu.snapshot(handle)
                reading = utilization(previous,current)
                samples.append(dict(seconds=now-last, cpu=reading))
                previous, last = current, now
                if code is not None:
                    if code:
                        raise subprocess.CalledProcessError(code,cmd)
                    break
        except BaseException:
            if proc.poll() is None:
                proc.kill()
            raise
        finally:
            if handle:
                cpu.api.CloseHandle(handle)
    return dict(before=idle, samples=samples)
