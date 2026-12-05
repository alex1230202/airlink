"""Render a self-contained lab report from AirLink CLI data."""
from collections import Counter, defaultdict
import csv
import math
import json
import pathlib
import sys

if len(sys.argv) not in (3, 4, 5, 6, 7, 8, 9):
    raise SystemExit('usage: report.py SWEEP.csv OUTPUT.html [DEMO.jsonl [CFO.csv [CLOCK.csv [DIAGNOSIS.csv [RETRY.csv [SOAK.csv]]]]]]')


def read_csv(path):
    with open(path, newline='', encoding='utf-8') as f:
        return [
            {k: v if k == 'mode' else float(v) if v else None for k,v in row.items()}
            for row in csv.DictReader(f)
        ]


rows = read_csv(sys.argv[1])
demo = None
if len(sys.argv) >= 4:
    demo = next((d for d in (json.loads(l) for l in pathlib.Path(sys.argv[3]).read_text(encoding='utf-8').splitlines())
                 if d['crc_ok']), None)
cfo = read_csv(sys.argv[4]) if len(sys.argv) >= 5 else []
clock = read_csv(sys.argv[5]) if len(sys.argv) >= 6 else []
groups = defaultdict(list)
if len(sys.argv) >= 7:
    with open(sys.argv[6], newline='', encoding='utf-8') as f:
        for row in csv.DictReader(f):
            groups[row['cohort'], float(row['snr_db']), int(row['clock_ppm']), row['mode']].append(row)
diagnosis = []
for (cohort, snr, ppm, mode), group in groups.items():
    counts = Counter(r['outcome'] for r in group)
    times = sorted(float(r['decode_ms']) for r in group)
    diagnosis.append(dict(cohort=cohort, snr=snr, ppm=ppm, mode=mode, count=len(group),
        accepted=counts['accepted'], front=sum(counts[k] for k in ['not_detected','training_failed','header_failed','unmatched_header']),
        truncated=counts['truncated'], crc=counts['payload_crc_failed'], wrong=counts['wrong_payload_crc_pass'],
        rescued=sum(int(r['recovered']) for r in group), p95=times[math.ceil(.95*len(times))-1]))
retry_groups = defaultdict(list)
if len(sys.argv) >= 8:
    with open(sys.argv[7], newline='', encoding='utf-8') as f:
        for r in csv.DictReader(f):
            retry_groups[r['cohort'], int(r['snr_db']), int(r['clock_ppm']), r['mode']].append(r)
retry = []
for (cohort, snr, ppm, mode), group in retry_groups.items():
    times = sorted(float(r['ms']) for r in group)
    retry.append(dict(cohort=cohort, snr=snr, ppm=ppm, mode=mode, count=len(group),
        accepted=sum(int(r['accepted']) for r in group),
        decodes=sum(int(r['payload_decodes']) for r in group)/len(group),
        local=sum(int(r['local_hits']) for r in group),
        full=sum(int(r['full_searches']) for r in group), p95=times[math.ceil(.95*len(times))-1]))
soak = []
if len(sys.argv) >= 9:
    with open(sys.argv[8], newline='', encoding='utf-8') as f:
        soak = [{k: float(v) if k=='ms' else int(v) for k,v in r.items()} for r in csv.DictReader(f)]
data = json.dumps({'rows': rows, 'demo': demo, 'cfo': cfo, 'clock': clock, 'diagnosis': diagnosis, 'retry': retry, 'soak': soak}, allow_nan=False).replace('<', '\\u003c')
template = pathlib.Path(__file__).with_name('template.html').read_text(encoding='utf-8')
pathlib.Path(sys.argv[2]).write_text(template.replace('%%DATA%%', data), encoding='utf-8')
