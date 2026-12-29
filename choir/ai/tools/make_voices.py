"""Builds voices/ (short reference clips) from two public CC BY 4.0 datasets. Only needed to change the set of singers.

    python make_voices.py <folder with the parquet files of Rosie-Lab/BERSt and Bill13579/vocalset-mirror> <output folder>
"""
import glob, io, json, os, sys
from math import gcd
import numpy as np, pyarrow.parquet as pq, soundfile as sf
from scipy.signal import resample_poly

SR, SECONDS = 44100, 6.5
SHOUT_MEN, SHOUT_WOMEN = 22, 8


def load(data):
    x, fs = sf.read(io.BytesIO(data))
    x = x if x.ndim == 1 else x.mean(1)
    g = gcd(SR, fs)
    return resample_poly(x, SR // g, fs // g).astype(np.float32)


def envelope(x):
    return np.sqrt(np.convolve(x ** 2, np.ones(2205) / 2205, "same"))


def trim(x):
    e = envelope(x)
    i = np.where(e > e.max() * 0.05)[0]
    return x[max(0, i[0] - 1500):i[-1] + 3000]


def main(src, out):
    os.makedirs(out, exist_ok=True)
    shouts, sung = {}, {}
    for path in sorted(glob.glob(os.path.join(src, "*.parquet"))):
        f = pq.ParquetFile(path)
        shout_set = "shout_level" in f.schema_arrow.names
        for batch in f.iter_batches(100):
            for r in batch.to_pylist():
                if not shout_set:
                    name = os.path.basename(r["audio"]["path"] or "")
                    if name.endswith("_row_straight.wav"):
                        sung[name.split("_")[0]] = trim(load(r["audio"]["bytes"]))
                    continue
                gender = {"Man": "m", "Woman": "f"}.get(r["gender"].strip())
                where = r["phone_position"].strip().rsplit("/", 1)[0].split()[-1]
                if not gender or r["shout_level"].strip() != "shout" or where not in ("1", "2", "4", "8", "9"):
                    continue
                x = load(r["audio"]["bytes"])
                e = envelope(x)
                spec, fr = np.abs(np.fft.rfft(x)) ** 2, np.fft.rfftfreq(len(x), 1 / SR)
                bright = 10 * np.log10(spec[(fr > 4000) & (fr < 12000)].sum() / spec.sum() + 1e-12)
                snr = 20 * np.log10(np.quantile(e, 0.9) / (np.quantile(e, 0.05) + 1e-5))
                if snr < 30 or (np.abs(x) > 0.985).mean() > 0.002 or bright < -24 or bright > -5:
                    continue
                shouts.setdefault((gender, r["user_id"][5:13]), []).append((bright, trim(x)))
    voices = []

    def add(name, gender, style, x):
        x = x[:int(SECONDS * SR)]
        x = x / np.abs(x).max() * 0.6
        fade = np.linspace(0, 1, 400)
        x[:400] *= fade
        x[-400:] *= fade[::-1]
        sf.write(os.path.join(out, name + ".flac"), x, SR, subtype="PCM_16")
        voices.append({"id": name, "gender": gender, "style": style})

    for gender, count in (("m", SHOUT_MEN), ("f", SHOUT_WOMEN)):
        ranked = []
        for (g, user), clips in shouts.items():
            clips.sort(key=lambda c: -c[0])
            total = sum(len(c[1]) for c in clips) / SR
            if g == gender and total >= 4:
                ranked.append((np.mean([c[0] for c in clips[:3]]), user, clips))
        for _, user, clips in sorted(ranked, key=lambda r: -r[0])[:count]:
            add("shout_" + gender + "_" + user, gender, "shout", np.concatenate([c[1] / np.abs(c[1]).max() for c in clips]))
    for name, x in sorted(sung.items()):
        add("sing_" + name, name[0], "sing", x)
    with open(os.path.join(out, "voices.json"), "w") as f:
        json.dump(voices, f, indent=1)
    print(len(voices), "voices", {k: sum(v["gender"] + v["style"] == k for v in voices) for k in ("mshout", "fshout", "msing", "fsing")})


main(sys.argv[1], sys.argv[2])
