"""Outbound Linux telemetry. No third-party dependencies or Docker access."""
import http.client
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import sys
import threading
import time


def read(path):
    try:
        return Path(path).read_text().strip()
    except OSError:
        return ''


def temperature():
    for hw in Path('/sys/class/hwmon').glob('hwmon*'):
        if read(hw/'name') in ('k10temp', 'coretemp', 'cpu_thermal'):
            value = read(hw/'temp1_input')
            if value.isdigit():
                return round(int(value)/1000)
    for zone in Path('/sys/class/thermal').glob('thermal_zone*'):
        value = read(zone/'temp')
        if 'cpu' in read(zone/'type') and value.isdigit():
            return round(int(value)/1000)
    return -1


def counters():
    ticks = list(map(int, read('/proc/stat').splitlines()[0].split()[1:9]))
    links = {}
    for dev in Path('/sys/class/net').iterdir():
        if (dev/'device').exists():
            values = [read(dev/'statistics'/name) for name in ('rx_bytes', 'tx_bytes')]
            if all(v.isdigit() for v in values):
                links[dev.name] = tuple(map(int, values))
    return time.monotonic(), sum(ticks), sum(ticks[3:5]), links


def rates(before, after):
    start, total, idle, links = before
    end, new_total, new_idle, current = after
    delta = new_total-total
    cpu = round(100*(1-(new_idle-idle)/delta)) if delta > 0 else -1
    common = current.keys() & links.keys()
    def rate(i):
        if not common or end <= start:
            return -1
        return round(sum(max(0, current[k][i]-links[k][i]) for k in common)/(end-start)/1024)
    return cpu, rate(0), rate(1)


def command(*args):
    try:
        return subprocess.run(args, timeout=2, capture_output=True, text=True).stdout.strip()
    except (OSError, subprocess.TimeoutExpired):
        return ''


def metrics(machine, before, after):
    cpu, rx, tx = rates(before, after)
    mem = {line.split(':')[0]: int(line.split()[1]) for line in read('/proc/meminfo').splitlines()}
    disk = os.statvfs('/')
    data = dict(cpu=cpu, ram=round(100*(1-mem['MemAvailable']/mem['MemTotal'])),
                temp=temperature(), freeMiB=disk.f_bavail*disk.f_frsize//1048576,
                up=int(float(read('/proc/uptime').split()[0])), rxKiB=rx, txKiB=tx, shutdown=0)
    if machine == 'pc':
        bat = next(Path('/sys/class/power_supply').glob('BAT*'), None)
        level = read(bat/'capacity') if bat else ''
        status = read(bat/'status') if bat else ''
        data.update(battery=int(level) if level.isdigit() else -1,
                    charging={'Charging':1, 'Discharging':0, 'Full':0, 'Not charging':0}.get(status,-1))
    else:
        power = command('vcgencmd', 'get_throttled')
        bot = Path('/run/t-embed-bot.status')
        try:
            state = read(bot) if 0 <= time.time()-bot.stat().st_mtime < 65 else ''
        except OSError:
            state = ''
        data.update(power=int(power.split('=')[1],16) if re.fullmatch(r'throttled=0x[0-9a-fA-F]+',power) else -1,
                    bot={'false':0,'true healthy':1,'true unhealthy':2,'true starting':3}.get(state,-1))
    return data


def publish(config, data):
    conn = http.client.HTTPSConnection(config['host'], timeout=5)
    try:
        body = json.dumps(dict(sent=time.time_ns()//1000000, metrics=data))
        conn.request('PUT', '/v1/systems/'+config['machine'], body,
                     {'Authorization':'Bearer '+config['key'], 'Content-Type':'application/json'})
        status = conn.getresponse().status
        if status != 204:
            print('Upload rejected', status, flush=True)
    except (OSError, http.client.HTTPException):
        print('Relay unavailable', flush=True)
    finally:
        conn.close()


def main(path):
    config = json.loads(Path(path).read_text())
    if config['machine'] not in ('pc','pi') or not re.fullmatch(
            r'[a-z0-9-]+\.[a-z0-9-]+\.workers\.dev', config['host']):
        raise ValueError('Invalid relay configuration')
    stop = threading.Event()
    signal.signal(signal.SIGTERM, lambda *_: stop.set())
    before = counters()
    if stop.wait(1):
        return
    while True:
        after = counters()
        data = metrics(config['machine'], before, after)
        publish(config, data)
        before = after
        if stop.wait(max(0, after[0]+30-time.monotonic())):
            if command('systemctl','is-system-running') == 'stopping':
                data['shutdown'] = 1
                publish(config, data)
            return


if __name__ == '__main__':
    main(sys.argv[1])
