"""Summarize serial counters per BW16 port for one uninterrupted trial."""
import argparse
import re
import sys
from pathlib import Path

ROW = re.compile(r'\[TXQ\]\s+retry=([01])\s+port=([01])\s+frames=(\d+)\s+busy=(\d+)\s+queued=(\d+)\s+drained=(\d+)\s+dropped=(\d+)')
def summarize(lines):
    ports = {}
    mode = None
    for line in lines:
        if '[TXQ]' not in line:
            continue
        match = ROW.search(line)
        if not match:
            raise ValueError('Truncated counter record. Use a complete log.')
        retry, port, *values = map(int, match.groups())
        if mode is not None and retry != mode:
            raise ValueError('Separate the baseline and retry logs.')
        mode = retry
        series = ports.setdefault(port, [])
        if series and any(b<a for a,b in zip(series[-1],values)):
            raise ValueError('Counters reset or wrapped. Split the log at the restart.')
        series.append(values)
    if not ports or any(len(v)<2 for v in ports.values()):
        raise ValueError('Need at least two reports per observed port.')
    return mode, {p:tuple(b-a for a,b in zip(rows[0],rows[-1])) for p,rows in ports.items()}

def report(path):
    with path.open(errors='replace') as source:
        mode, stats = summarize(source)
    print(f'{path.name}  retry={mode}')
    for port,(frames,busy,queued,drained,dropped) in sorted(stats.items()):
        loss = f'{100*dropped/frames:.3f}%' if frames else 'n/a'
        print(f'  port {port}  frames {frames}  ERR_BUF events {busy}  queued {queued}  '
              f'recovered {drained}  dropped {dropped}  drops/frames {loss}')
    print('These counters describe the forwarding queue only. Measure Mbps separately.')

if __name__ == '__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('logs',type=Path,nargs='+')
    for log in parser.parse_args().logs:
        try:
            report(log)
        except (OSError,ValueError) as err:
            sys.exit(f'{log.name}: {err}')
