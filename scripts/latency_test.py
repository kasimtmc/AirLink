#!/usr/bin/env python3
"""Latency of a phone as AirLink's gamepad on Linux: from a finger on the phone's screen to the
button on this computer's virtual DualSense.

  python3 scripts/latency_test.py [seconds]    tap one button (cross by default) again and again
  python3 scripts/latency_test.py --reports    how the DualSense's reports arrive (no adb needed)

The phone's side comes from `adb shell getevent` (the kernel's time of each touch), this
computer's from the DualSense's evdev node. The two clocks are tied together over a USB adb
shell: the fastest of many round trips (~1 ms) wins, before and after, so the error is about
half of it. Needs the gamepad open on the phone, adb with the phone on USB (wireless debugging
works too, less precisely), and python-evdev.

--reports times the reports written to the DualSense's hidraw node while the phone sends motion:
reports that come in bunches show input waiting somewhere on this computer.
"""
import argparse, json, os, re, select, shutil, statistics, subprocess, sys, threading, time

ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
ap.add_argument('seconds', nargs='?', type=float, default=60, help='how long to measure (default 60)')
ap.add_argument('--button', default='BTN_SOUTH', help='evdev name of the button tapped (default BTN_SOUTH: cross)')
ap.add_argument('--serial', default=os.environ.get('ANDROID_SERIAL'), help='adb device (default: the one on USB)')
ap.add_argument('--save', metavar='FILE', help='save the raw times as JSON')
ap.add_argument('--reports', action='store_true', help='time the reports reaching the DualSense instead')
args = ap.parse_args()

PAD_NAME = 'DualSense Wireless Controller'


def find_pad():
    import evdev
    for p in evdev.list_devices():
        try:
            d = evdev.InputDevice(p)
        except OSError:
            continue
        if d.name.endswith(PAD_NAME):
            return d
    return None


def wait_for_pad():
    pad = find_pad()
    if not pad:
        print('Waiting for the gamepad to be opened on the phone ...', flush=True)
        for _ in range(600):
            time.sleep(0.2)
            if pad := find_pad():
                break
    if not pad:
        sys.exit('No DualSense on this computer: open the gamepad on the phone.')
    return pad


def summary(name, xs):
    xs = sorted(xs)
    q = lambda p: xs[min(len(xs) - 1, int(p * len(xs)))]
    print(f'{name} (ms): min {xs[0]:.1f}  p10 {q(.1):.1f}  median {statistics.median(xs):.1f}  '
          f'mean {statistics.mean(xs):.1f}  p90 {q(.9):.1f}  max {xs[-1]:.1f}'
          + (f'  stdev {statistics.stdev(xs):.1f}' if len(xs) > 1 else ''))


# ---- --reports: the hidraw node, no phone access needed ----
if args.reports:
    hid = None
    for h in sorted(os.listdir('/sys/class/hidraw')):
        try:
            uevent = open(f'/sys/class/hidraw/{h}/device/uevent').read()
        except OSError:
            continue
        if PAD_NAME in uevent:
            hid = f'/dev/{h}'
    if not hid:
        sys.exit('No DualSense hidraw node: open the gamepad on the phone.')
    fd = os.open(hid, os.O_RDONLY | os.O_NONBLOCK)
    secs = min(args.seconds, 10)
    print(f'{hid}: timing reports for {secs:.0f} s (keep the gamepad open; the phone sends motion) ...')
    ts, end = [], time.monotonic() + secs
    while time.monotonic() < end:
        if select.select([fd], [], [], 0.2)[0]:
            while True:
                try:
                    os.read(fd, 128)
                except BlockingIOError:
                    break
                ts.append(time.monotonic())
    if len(ts) < 3:
        sys.exit(f'{len(ts)} reports: is the gamepad open and the phone connected?')
    gaps = [(b - a) * 1000 for a, b in zip(ts, ts[1:])]
    together = sum(g < 1 for g in gaps)
    print(f'{len(ts)} reports, {len(ts) / secs:.0f} a second; {together} came within 1 ms of the one before')
    summary('gaps', gaps)
    if together > len(gaps) / 3:
        apart = [g for g in gaps if g >= 1]
        print(f'In bunches every ~{statistics.median(apart):.1f} ms: input waits on this computer for that long.')
    sys.exit()


# ---- finger -> button ----
import evdev  # noqa: E402

adb_path = os.environ.get('ADB') or shutil.which('adb')
for sdk in (os.environ.get('ANDROID_HOME'), os.environ.get('ANDROID_SDK_ROOT'), os.path.expanduser('~/Android/Sdk')):
    if not adb_path and sdk and os.path.exists(f'{sdk}/platform-tools/adb'):
        adb_path = f'{sdk}/platform-tools/adb'
if not adb_path:
    sys.exit('No adb: put it on the PATH, or set ADB or ANDROID_HOME.')

serial = args.serial
if not serial:
    lines = subprocess.run([adb_path, 'devices'], capture_output=True, text=True).stdout.splitlines()[1:]
    devices = [l.split()[0] for l in lines if l.endswith('\tdevice')]
    usb = [d for d in devices if ':' not in d and '._adb-tls' not in d]
    serial = (usb or devices or [None])[0]
    if not serial:
        sys.exit('No phone on adb: connect it over USB with USB debugging on.')
ADB = [adb_path, '-s', serial]


def shell(*cmd):
    return subprocess.run([*ADB, 'shell', *cmd], capture_output=True, text=True, check=True).stdout


def clock_offset(n=200):
    """(round trip, phone realtime - this computer's realtime) in ns, from the fastest of n round
    trips over a pty-less adb shell; mksh's $EPOCHREALTIME reads the clock without a new process."""
    sh = subprocess.Popen([*ADB, 'shell', '-T'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True, bufsize=1)
    best = None
    for _ in range(n):
        t0 = time.time_ns()
        sh.stdin.write('echo $EPOCHREALTIME\n')
        sh.stdin.flush()
        line = sh.stdout.readline()
        t1 = time.time_ns()
        try:
            tp = int(round(float(line) * 1e6)) * 1000
        except ValueError:
            continue
        if best is None or t1 - t0 < best[0]:
            best = (t1 - t0, tp - (t0 + t1) // 2)
        time.sleep(0.005)
    sh.stdin.close()
    sh.terminate()
    if best is None:
        sys.exit("Couldn't read the phone's clock.")
    return best


def mono_to_real():
    """Phone realtime - phone monotonic (getevent's clock): one log line read back in both."""
    tag = f'latency{time.time_ns() % 100000}'
    shell('log', '-t', tag, 'sync')

    def stamp(fmt):
        out = shell('logcat', '-d', '-s', f'{tag}:I', '-v', fmt, '-v', 'usec')
        return int(round(float([l for l in out.splitlines() if tag in l][-1].split()[0]) * 1e6)) * 1000

    return stamp('epoch') - stamp('monotonic')


pad = wait_for_pad()
code = evdev.ecodes.ecodes[args.button]
screen = next((b.split()[0] for b in re.split(r'\nadd device \d+: ', '\n' + shell('getevent', '-pl'))
               if 'ABS_MT_POSITION_X' in b), None)
if not screen:
    sys.exit('No touchscreen found on the phone.')
print(f'Computer: {pad.path} {pad.name}\nPhone: {serial}, touchscreen {screen}')

mono_real = mono_to_real()
rtt0, off0 = clock_offset()
print(f'Clocks: phone - computer = {off0 / 1e6:+.2f} ms, to ±{rtt0 / 2e6:.2f} ms')

touches, ups, presses, releases = [], [], [], []
pat = re.compile(r'\[\s*(\d+)\.(\d+)\]\s+\S+\s+(\S+)\s+(\S+)')
getevent = subprocess.Popen([*ADB, 'shell', '-T', 'getevent', '-lt', screen], stdout=subprocess.PIPE, text=True, bufsize=1)


def phone_reader():
    pending = None
    for line in getevent.stdout:
        m = pat.search(line)
        if not m:
            continue
        t = int(m.group(1)) * 1_000_000_000 + int(m.group(2).ljust(6, '0')[:6]) * 1000
        if m.group(3) == 'ABS_MT_TRACKING_ID':
            pending = ups if m.group(4) == 'ffffffff' else touches
        elif m.group(3) == 'SYN_REPORT' and pending is not None:
            pending.append(t)
            pending = None


def computer_reader(stop):
    dev = pad
    while not stop.is_set():
        if dev is None:  # (the gamepad closed and opened again on the phone)
            time.sleep(0.2)
            if dev := find_pad():
                print(f'DualSense back as {dev.path}', flush=True)
            continue
        try:
            if select.select([dev.fd], [], [], 0.2)[0]:
                for e in dev.read():
                    if e.type == evdev.ecodes.EV_KEY and e.code == code and e.value in (0, 1):
                        (presses if e.value else releases).append(e.sec * 1_000_000_000 + e.usec * 1000)
        except OSError:
            print('DualSense gone, waiting for it', flush=True)
            dev = None


stop = threading.Event()
threading.Thread(target=phone_reader, daemon=True).start()
reader = threading.Thread(target=computer_reader, args=(stop,), daemon=True)
reader.start()
print(f'Tap {args.button} on the phone, one finger, for {args.seconds:.0f} s ...', flush=True)
time.sleep(args.seconds)
stop.set()
reader.join()
getevent.terminate()

rtt1, off1 = clock_offset()
print(f'Clocks after: phone - computer = {off1 / 1e6:+.2f} ms (drift {(off1 - off0) / 1e6:+.2f} ms)')
# phone time -> this computer's: getevent prints the phone's monotonic clock on current Android
shift = (off0 + off1) // 2 - (mono_real if touches and min(touches) < 10**17 else 0)

if args.save:
    json.dump({'touches': touches, 'ups': ups, 'presses': presses, 'releases': releases, 'shift': shift,
               'rtt': [rtt0, rtt1], 'offset': [off0, off1], 'mono_real': mono_real}, open(args.save, 'w'))


def pair(phone, computer):
    out, i = [], 0
    computer = sorted(computer)
    for t in sorted(x - shift for x in phone):
        while i < len(computer) and computer[i] < t - 5_000_000:
            i += 1
        if i < len(computer) and computer[i] - t < 300_000_000:
            out.append((computer[i] - t) / 1e6)
            i += 1
    return out


down, up = pair(touches, presses), pair(ups, releases)
print(f'{len(touches)} touches, {len(presses)} presses, {len(down)} paired')
if down:
    summary('finger down -> button pressed', down)
if up:
    summary('finger up -> button released', up)
