"""Black-box waveform/CLI checks. Direct DFT and Python stdlib, no C++ code reuse."""
import cmath
import json
import math
import pathlib
import struct
import subprocess
import sys
import tempfile
import zlib

ACTIVE = [k for k in range(-26, 27) if k]
PILOTS = {-21, -7, 7, 21}
FFT = 64
PHASES = [[cmath.exp(2j * math.pi * k * t / FFT) / 8 for k in ACTIVE]
          for t in range(FFT)]


def symbol(tones):
    td = [sum(tones.get(k, 0) * phase for k, phase in zip(ACTIVE, row))
          for row in PHASES]
    return td[-16:] + td


def preamble(short):
    register = 0x1DB7E5A3
    tones = {}
    for k in ACTIVE:
        register ^= (register << 13) & 0xFFFFFFFF
        register ^= register >> 17
        register ^= (register << 5) & 0xFFFFFFFF
        if not short or k % 2 == 0:
            tones[k] = 1 if register % 2 else -1
    return symbol(tones)


def bits(data):
    return [int(b) for x in data for b in format(x, '08b')]


def fec(data):
    history = [0] * 6
    out = []
    for bit in data + [0] * 6:
        r = [bit] + history
        out += [sum(r[j] for j in (0, 3, 4, 5, 6)) % 2,
                sum(r[j] for j in (0, 1, 3, 4, 6)) % 2]
        history = r[:6]
    return out


def qpsk(data):
    q = math.sqrt(0.5)
    samples = []
    for n, start in enumerate(range(0, len(data), 96)):
        pad = iter((data[start:start+96] + [0] * 96)[:96])
        tones = {}
        for k in ACTIVE:
            if k in PILOTS:
                seed = ((k + 32) * 0x9E3779B9 + n * 0x85EBCA6B) & 0xFFFFFFFF
                tones[k] = 1 if seed < 2**31 else -1
            else:
                tones[k] = q * complex(1 - 2 * next(pad), 1 - 2 * next(pad))
        samples += symbol(tones)
    return samples


def synth(payload, seq, coded):
    header = struct.pack('<HH', len(payload) + 32768 * coded, seq)
    header += struct.pack('<H', zlib.crc32(header) % 65536)
    body = bits(payload + struct.pack('<I', zlib.crc32(payload)))
    return preamble(True) + preamble(False) * 2 + qpsk(fec(bits(header))) + qpsk(fec(body) if coded else body)


def clock_capture(path):
    # Independent TX: direct DFT, then 16-tap Lanczos clock interpolation.
    # C++ receiver instead uses a separate eight-tap fractional-delay kernel.
    ppm = 1100
    payload = bytes((i * 29 + i // 3) % 256 for i in range(1024))
    z = [0j] * 219 + synth(payload, 701, True) + [0j] * 45
    echo = [x + ((0.22 - 0.17j) * z[i-6] if i >= 6 else 0j) for i, x in enumerate(z)]

    def sinc(x):
        return math.sin(math.pi * x) / (math.pi * x) if abs(x) > 1e-12 else 1.0

    data = bytearray()
    ratio = 1 + ppm / 1000000
    for n in range(math.ceil(len(echo) / ratio)):
        t = n * ratio
        j = int(t)
        v = sum(echo[k] * sinc(t-k) * sinc((t-k)/8)
                for k in range(max(0,j-7), min(len(echo),j+9)))
        v *= cmath.exp(.3j - 2j * math.pi * 2.37 * n / 64)
        data.extend(struct.pack('<ff', v.real, v.imag))
    path.write_bytes(data)
    return payload, ppm


def run():
    exe = str(pathlib.Path(sys.argv[1]).resolve())
    with tempfile.TemporaryDirectory() as tmp:
        path = pathlib.Path(tmp) / 'capture.cf32'
        payload = bytes(range(73))
        subprocess.run([exe, 'encode', payload.hex(), str(path)], check=True)
        actual = [complex(r, i) for r, i in struct.iter_unpack('<ff', path.read_bytes())]
        expected = synth(payload, 1, True)
        assert len(actual) == len(expected)
        assert max(abs(a-b) for a,b in zip(actual, expected)) < 2e-7
        print('PASS C++ CF32 matches independent Python direct-DFT synthesis')

        stream = [0j]*271 + synth(payload, 513, True) + synth(b'', 514, False) + [0j]*17
        transformed = []
        for i, sample in enumerate(stream):
            delayed = stream[i-7] if i >= 7 else 0j
            transformed.append((sample+delayed*(0.21+0.32j))*cmath.exp(0.7j-2j*math.pi*3.73*i/64))
        path.write_bytes(b''.join(struct.pack('<ff', z.real, z.imag) for z in transformed))
        a, b = [subprocess.run([exe, 'decode', str(path), str(n), '--detail'],
                               capture_output=True, check=True).stdout for n in [11, 8192]]
        frames = [json.loads(line) for line in a.splitlines()]
        assert a == b and [f['seq'] for f in frames] == [513, 514]
        assert [f['payload_hex'] for f in frames] == [payload.hex(), '']
        assert abs(frames[0]['cfo_bins']+3.73)<0.007
        assert abs(frames[0]['start']-271)<=2 and len(frames[0]['channel_abs'])==64
        assert frames[0]['cfo_alias'] == -2
        legacy = subprocess.run([exe, 'decode', str(path), '11', '--narrow'], capture_output=True, check=True)
        assert not any(json.loads(line)['crc_ok'] for line in legacy.stdout.splitlines())
        print('PASS independent CF32 with -3.73-bin CFO and echo; narrow reference fails')
        for malformed in [b'a', struct.pack('<ff', float('nan'), 0)]:
            path.write_bytes(malformed)
            run = subprocess.run([exe, 'decode', str(path)], capture_output=True)
            assert run.returncode == 1 and not run.stdout
        print('PASS CLI rejects incomplete IQ and non-finite samples')

        payload, ppm = clock_capture(path)
        fixed = subprocess.run([exe,'decode',str(path),'829'],capture_output=True,check=True).stdout
        tracked = subprocess.run([exe,'decode',str(path),'43','--track-clock'],capture_output=True,check=True).stdout
        assert not any(json.loads(line)['crc_ok'] for line in fixed.splitlines())
        decoded = [json.loads(line) for line in tracked.splitlines()]
        assert len(decoded) == 1 and decoded[0]['crc_ok']
        assert decoded[0]['seq'] == 701 and decoded[0]['payload_hex'] == payload.hex()
        assert abs(decoded[0]['clock_ppm']-ppm) < 125 and abs(decoded[0]['cfo_bins']+2.37)<0.025
        print('PASS independent Lanczos clock-mismatch capture; tracking restores all 1024 bytes')


if __name__ == '__main__':
    if len(sys.argv) == 3 and sys.argv[1] == '--clock-fixture':
        payload, ppm = clock_capture(pathlib.Path(sys.argv[2]))
        import hashlib
        print(json.dumps({'seq': 701, 'cfo_bins': -2.37, 'clock_ppm': ppm,
                          'payload_bytes': len(payload), 'payload_sha256': hashlib.sha256(payload).hexdigest()}, indent=2))
    else:
        run()
