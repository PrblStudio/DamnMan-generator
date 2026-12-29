"""Sardine Choir: turns one vocal recording into a group of different singers, offline.

SPDX-License-Identifier: AGPL-3.0-only
Voice conversion by Seed-VC (https://github.com/Plachtaa/seed-vc, GPL-3.0), downloaded by the installer.

    python sardine_ai.py job.json        one job, started by the plug-in
    python sardine_ai.py --check         loads everything and measures the speed of this computer

job.json: input (wav), out (folder), mode (choir | shout | harmony), singers, parts [5 counts, octave up .. octave down],
          key (0 = C), minor, pitch, timing (0 .. 1), voices (men | mixed | women), steps, seed, rate (of the result)
Writes singer_NN.flac at half level, as long as the input, then result.json. progress.json is updated on the way.
"""
import json
import os
import sys
import time
import traceback

HOME = os.environ.get("SARDINE_HOME") or os.path.join(os.environ.get("LOCALAPPDATA") or os.path.expanduser("~"), "SardineChoir")
SEED = os.path.join(HOME, "seed-vc")
MODELS = os.path.join(HOME, "models")
HERE = os.path.dirname(os.path.abspath(__file__))
SR, HOP, BINS = 44100, 512, 128
PARTS = ("octave up", "fifth up", "third up", "third down", "octave down")

os.environ.setdefault("PYTORCH_CUDA_ALLOC_CONF", "expandable_segments:False")
os.environ["TRANSFORMERS_OFFLINE"] = os.environ["HF_HUB_OFFLINE"] = "1"

import numpy as np  # noqa: E402


class Stop(Exception):
    """A reason the person can act on, or a cancelled job."""


class Progress:
    def __init__(self, folder):
        self.path, self.cancel = os.path.join(folder, "progress.json"), os.path.join(folder, "cancel")
        self.start, self.last = time.time(), {}

    def __call__(self, stage, done=0, total=0, **more):
        if os.path.exists(self.cancel):
            raise Stop("已取消")
        self.write(dict(stage=stage, done=done, total=total, seconds=round(time.time() - self.start, 1), **more))

    def write(self, data):
        self.last = data
        tmp = self.path + ".tmp"
        with open(tmp, "w", encoding="utf-8") as f:
            json.dump(data, f, ensure_ascii=False)
        for _ in range(20):      # the plug-in may be reading the old one
            try:
                return os.replace(tmp, self.path)
            except PermissionError:
                time.sleep(0.05)


# ---------------------------------------------------------------- audio helpers (numpy only)
def load(path):
    from math import gcd

    import soundfile as sf
    from scipy.signal import resample_poly
    x, fs = sf.read(path, dtype="float32", always_2d=True)
    x = x.mean(1)
    if fs != SR:
        g = gcd(SR, fs)
        x = resample_poly(x, SR // g, fs // g).astype(np.float32)
    return np.nan_to_num(x)


def loudness(x, win=0.02):
    n = int(win * SR)
    pad = np.concatenate([[0.0], np.cumsum(x.astype(np.float64) ** 2)])
    a = np.arange(0, len(x), n)
    b = np.minimum(a + n, len(x))
    return np.sqrt((pad[b] - pad[a]) / np.maximum(1, b - a)), n


def phrases(x, longest=14.0):
    """Start and end samples of the sung parts. Long ones are cut at their quietest moment."""
    e, n = loudness(x)
    if not len(e) or e.max() < 1e-3:
        return []
    on = e > max(e.max() * 10 ** (-42 / 20), 10 ** (-62 / 20))
    idx = np.where(on)[0]
    out, start, prev = [], idx[0], idx[0]
    for i in idx[1:]:
        if (i - prev) * n > 0.6 * SR:
            out.append((start, prev))
            start = i
        prev = i
    out.append((start, prev))
    cut, limit = [], int(longest * SR / n)
    for a, b in out:
        while b - a > limit:
            lo, hi = a + limit // 2, a + limit
            m = lo + int(np.argmin(np.convolve(e[lo:hi], np.ones(5) / 5, "same")))
            cut.append((a, m))
            a = m
        cut.append((a, b))
    pad = int(0.15 * SR)
    whole = [(max(0, a * n - pad), min(len(x), (b + 1) * n + pad)) for a, b in cut if (b - a) * n > 0.06 * SR]
    return whole


def harmony_ratio(f0, part, key, minor):
    """The frequency ratio from the sung note to the part's note, frame by frame, staying inside the key."""
    if part in (0, 4):
        return np.full(len(f0), 2.0 if part == 0 else 0.5)
    degrees = (0, 2, 3, 5, 7, 8, 10) if minor else (0, 2, 4, 5, 7, 9, 11)
    scale = np.array([key + 12 * o + d for o in range(-1, 11) for d in degrees], dtype=float)
    step = {1: 4, 2: 2, 3: -2}[part]
    midi = np.where(f0 > 1, 69 + 12 * np.log2(np.maximum(f0, 1) / 440), np.nan)
    ratio, last, r = np.ones(len(f0)), None, 1.0
    for i, m in enumerate(midi):
        if not np.isnan(m):
            e = np.abs(scale - m)
            if last is not None:
                e[last] -= 0.35      # vibrato must not make the harmony flip
            last = int(np.clip(np.argmin(e), 4, len(scale) - 5))
            r = 2 ** ((scale[last + step] - scale[last]) / 12)
        ratio[i] = r
    first = np.where(~np.isnan(midi))[0]
    if len(first):
        ratio[:first[0]] = ratio[first[0]]
    k = np.hanning(7)
    return np.convolve(np.pad(ratio, 3, "edge"), k / k.sum(), "valid")


def median_f0(f0):
    v = f0[f0 > 1]
    return float(np.median(v)) if len(v) > 10 else 0.0


def cast(job, rng):
    """Who sings: a list of (voice, part). Neighbours alternate between left and right in the plug-in."""
    with open(os.path.join(HERE, "voices", "voices.json"), encoding="utf-8") as f:
        bank = json.load(f)
    mode, want = job.get("mode", "choir"), job.get("voices", "men")

    def queue(gender):
        shout = [v for v in bank if v["gender"] == gender and v["style"] == "shout"]
        sung = [v for v in bank if v["gender"] == gender and v["style"] == "sing"]
        rng.shuffle(shout)
        rng.shuffle(sung)
        if mode == "shout":
            return shout
        both = [v for pair in zip(shout, sung) for v in pair]
        return both + [v for v in shout + sung if v not in both]

    men, women = queue("m"), queue("f")
    line = men if want == "men" else women if want == "women" else [v for t in zip(men, men[len(women):] or men, women) for v in t]
    parts = [None] * int(np.clip(job.get("singers", 10), 1, 32))
    if mode == "harmony":
        counts = job.get("parts", [0, 0, 2, 2, 0])
        parts = [p for i in range(6) for p in range(5) if i < counts[p]]
        if not parts:
            raise Stop("每個聲部的人數都是 0，請至少開一個聲部")
    return [(line[i % len(line)], p) for i, p in enumerate(parts)]


# ---------------------------------------------------------------- the model
class Singers:
    def __init__(self):
        for need in (os.path.join(SEED, "modules", "flow_matching.py"), os.path.join(MODELS, "dit44.pth"), os.path.join(MODELS, "bigvgan", "bigvgan_generator.pt")):
            if not os.path.exists(need):
                raise Stop("AI 模型還沒裝好，請重新執行 Install-AI.bat")
        import types

        import torch
        self.t = torch
        torch.set_grad_enabled(False)
        sys.path.insert(0, SEED)
        # Seed-VC imports this package for an option that is switched off here
        dac, nn, q = types.ModuleType("dac"), types.ModuleType("dac.nn"), types.ModuleType("dac.nn.quantize")
        q.VectorQuantize = None
        sys.modules.update({"dac": dac, "dac.nn": nn, "dac.nn.quantize": q})
        self.device = "cuda" if torch.cuda.is_available() and not os.environ.get("SARDINE_CPU") else "cpu"

    def listen(self):
        """What is sung: loaded only while the recording is analysed. Runs on the processor, it is quick enough there."""
        t = self.t
        from modules.campplus.DTDNN import CAMPPlus
        from modules.rmvpe import RMVPE
        from transformers import AutoFeatureExtractor, WhisperModel
        self.speaker = CAMPPlus(feat_dim=80, embedding_size=192).eval()
        self.speaker.load_state_dict(t.load(os.path.join(MODELS, "campplus.bin"), map_location="cpu", weights_only=True))
        w = os.path.join(MODELS, "whisper")
        self.words = WhisperModel.from_pretrained(w, torch_dtype=t.float32, use_safetensors=True).eval()
        del self.words.decoder
        self.words_in = AutoFeatureExtractor.from_pretrained(w)
        self.pitch = RMVPE(os.path.join(MODELS, "rmvpe.pt"), is_half=False, device=t.device("cpu"))

    def forget_listening(self):
        import gc
        self.speaker = self.words = self.pitch = None
        gc.collect()

    def analyse(self, x):
        import torchaudio
        from modules.audio import mel_spectrogram
        t = self.t
        x = t.tensor(np.asarray(x, dtype=np.float32))[None]
        y = torchaudio.functional.resample(x, SR, 16000)
        i = self.words_in([y[0].numpy()], return_tensors="pt", return_attention_mask=True, sampling_rate=16000)
        words = self.words.encoder(self.words._mask_input_features(i.input_features, attention_mask=i.attention_mask)).last_hidden_state
        bank = torchaudio.compliance.kaldi.fbank(y, num_mel_bins=80, dither=0, sample_frequency=16000)
        return dict(words=words[:, :y.size(-1) // 320 + 1].numpy(), f0=np.asarray(self.pitch.infer_from_audio(y[0], thred=0.03), dtype=np.float32),
                    mel=mel_spectrogram(x, n_fft=2048, win_size=2048, hop_size=HOP, num_mels=BINS, sampling_rate=SR, fmin=0, fmax=None, center=False).numpy(),
                    style=self.speaker((bank - bank.mean(0, keepdim=True))[None]).numpy())

    def reference(self, name):
        """A singer from voices/, analysed once and kept."""
        cache = os.path.join(HOME, "cache", name + ".npz")
        if os.path.exists(cache):
            try:
                with np.load(cache) as z:
                    return {k: z[k] for k in z.files}
            except (OSError, ValueError, KeyError):
                pass
        r = self.analyse(load(os.path.join(HERE, "voices", name + ".flac")))
        os.makedirs(os.path.dirname(cache), exist_ok=True)
        np.savez(cache + ".tmp.npz", **r)
        os.replace(cache + ".tmp.npz", cache)
        return r

    def warm_up(self):
        import yaml
        from modules.commons import build_model, recursive_munch
        t = self.t
        with open(os.path.join(MODELS, "dit44.yml"), encoding="utf-8") as f:
            cfg = recursive_munch(yaml.safe_load(f)["model_params"])
        cfg.dit_type = "DiT"
        self.model = build_model(cfg)
        net = t.load(os.path.join(MODELS, "dit44.pth"), map_location="cpu", weights_only=True)["net"]
        for k in self.model:
            missing = self.model[k].load_state_dict({n.removeprefix("module."): v for n, v in net[k].items() if "input_pos" not in n}, strict=False).missing_keys
            if [m for m in missing if not m.endswith(("input_pos", "t_embedder.freqs"))]:      # these two are computed, not learned
                raise RuntimeError(f"{k}: missing weights {missing[:3]}")
            self.model[k].eval().to(self.device)
        self.model.cfm.estimator.setup_caches(max_batch_size=2, max_seq_length=2600)
        import modules.flow_matching as fm
        fm.tqdm = lambda it: it

    def sing(self, src, ref, factor, warp, steps, seed):
        """One phrase by one singer, as a mel spectrogram. factor: pitch ratio per frame; warp: this singer's own timing."""
        t, d = self.t, self.device
        words, f0 = src["words"][0], src["f0"].copy()
        n = len(words)
        p = np.clip(warp(np.arange(n) / n) * n, 0, n - 1.001)
        i, f = p.astype(int), (p % 1)[:, None].astype(np.float32)
        words = words[i] * (1 - f) + words[np.minimum(i + 1, n - 1)] * f
        n = len(f0)
        f0 = np.where(f0 > 1, f0 * factor, 0)[np.round(np.clip(warp(np.arange(n) / n) * n, 0, n - 1)).astype(int)].astype(np.float32)
        ten = lambda a: t.from_numpy(np.ascontiguousarray(a)).to(d)  # noqa: E731
        size = lambda k: t.LongTensor([k]).to(d)  # noqa: E731
        mel = ten(ref["mel"])
        cond = self.model.length_regulator(ten(words)[None], ylens=size(src["mel"].shape[2]), n_quantizers=3, f0=ten(f0)[None])[0]
        prompt = self.model.length_regulator(ten(ref["words"]), ylens=size(mel.size(2)), n_quantizers=3, f0=ten(ref["f0"])[None])[0]
        both = t.cat([prompt, cond], 1)
        t.manual_seed(seed)
        with t.autocast(device_type=d, dtype=t.float16, enabled=d == "cuda"):
            out = self.model.cfm.inference(both, size(both.size(1)), mel, ten(ref["style"]), None, steps, inference_cfg_rate=0.7)
        return out[:, :, mel.size(2):].float().cpu()

    def rest(self):
        self.model = None
        import gc
        gc.collect()
        if self.device == "cuda":
            self.t.cuda.empty_cache()

    def voice_box(self):
        from modules.bigvgan import bigvgan
        t = self.t
        folder = os.path.join(MODELS, "bigvgan")
        self.box = bigvgan.BigVGAN(bigvgan.load_hparams_from_json(os.path.join(folder, "config.json")), use_cuda_kernel=False)
        self.box.load_state_dict(t.load(os.path.join(folder, "bigvgan_generator.pt"), map_location="cpu", weights_only=True)["generator"])
        self.box.remove_weight_norm()
        self.box.eval().to(self.device)

    def sound(self, mel, block=240, edge=40):
        """Mel to audio in short blocks, so 4 GB of video memory is plenty. The model clips at 1.0: it is asked for half level."""
        out, n = [], mel.size(2)
        for a in range(0, n, block):
            lo, hi = max(0, a - edge), min(n, a + block + edge)
            y = self.box((mel[:, :, lo:hi] - 0.6931).to(self.device)).float().cpu().numpy().reshape(-1)
            out.append(y[(a - lo) * HOP:(min(n, a + block) - lo) * HOP])
        return np.concatenate(out) * 2


# ---------------------------------------------------------------- one job
def run(job, progress):
    from math import gcd

    import soundfile as sf
    from scipy.signal import resample_poly
    x = load(job["input"])
    shout, harmony = job.get("mode") == "shout", job.get("mode") == "harmony"
    parts = phrases(x)
    if not parts:
        raise Stop("收到的聲音太小或是空的，請確認有播到人聲再收一次")
    rng = np.random.default_rng(int(job.get("seed", 1)))
    crew = cast(job, rng)
    steps, total = int(np.clip(job.get("steps", 25), 4, 60)), len(crew) * len(parts)
    pitch, timing = float(job.get("pitch", 0.45)), float(job.get("timing", 0.45))

    progress("準備模型")
    s = Singers()
    s.listen()
    source = []
    for i, (a, b) in enumerate(parts):
        progress("聽你的聲音", i, len(parts))
        source.append(s.analyse(x[a:b]))
    refs = {}
    for i, v in enumerate(dict.fromkeys(v["id"] for v, _ in crew)):
        progress("找歌手", i, len(crew))
        refs[v] = s.reference(v)
    s.forget_listening()
    progress("準備模型")
    s.warm_up()
    everything = np.concatenate([q["f0"] for q in source])
    home = median_f0(everything)

    mels, count = {}, 0
    for k, (v, part) in enumerate(crew):
        g = np.random.default_rng(1000 * int(job.get("seed", 1)) + k)
        tune = g.normal() * (60 if shout else 24 * pitch)
        wobble = 18 if shout else 20 * pitch
        there = median_f0(refs[v["id"]]["f0"])
        jump = 0.0
        if shout and home and there:      # bigger and smaller people: half way to that person's own shouting pitch
            jump = float(np.clip(6 * np.log2(there / home), -5, 9)) + g.uniform(-1, 1)
        elif not harmony and v["gender"] == "f" and home and home < 190:
            jump = 12.0
        spread = (0.0875 if shout else 0.04) * timing
        late = g.normal() * 0.8
        for j, src in enumerate(source):
            progress("唱歌", count, total)
            sec = src["mel"].shape[2] * HOP / SR
            n = len(src["f0"])
            t = np.arange(n) / 100.0
            c = tune + wobble * (np.sin(2 * np.pi * 0.4 * t + g.uniform(0, 6.28)) + np.sin(2 * np.pi * 1.1 * t + g.uniform(0, 6.28)))
            factor = 2 ** ((c + 100 * jump) / 1200)
            if part is not None:
                factor = factor * harmony_ratio(src["f0"], part, int(job.get("key", 0)), bool(job.get("minor")))
            amp, ph = g.normal(size=3) * spread / 1.6 / sec, g.uniform(0, 6.28, 3)
            off, rate = (0.6 * late + 0.4 * g.normal()) * spread / sec, np.array([0.35, 0.8, 1.5]) * sec
            warp = lambda u: u + off + sum(amp[q] * np.sin(2 * np.pi * rate[q] * u + ph[q]) for q in range(3))  # noqa: E731,B023
            mels[k, j] = s.sing(src, refs[v["id"]], factor, warp, steps, 7919 * k + j)
            count += 1
    s.rest()
    s.voice_box()

    singers, rate = [], int(job.get("rate", SR))
    for k, (v, part) in enumerate(crew):
        progress("錄音", k, len(crew))
        out = np.zeros(len(x), dtype=np.float32)
        for j, (a, b) in enumerate(parts):
            y = s.sound(mels.pop((k, j)))[:b - a]
            want, got = np.sqrt(np.mean(x[a:b] ** 2)), np.sqrt(np.mean(y ** 2)) + 1e-9
            y = y * min(8.0, want / got)      # every singer as loud as the recording in this phrase
            m = min(int(0.02 * SR), len(y) // 2)
            y[:m] *= np.linspace(0, 1, m)
            y[len(y) - m:] *= np.linspace(1, 0, m)
            out[a:a + len(y)] += y.astype(np.float32)
        name = f"singer_{k:02d}.flac"
        if rate != SR:
            out = resample_poly(out, rate // gcd(SR, rate), SR // gcd(SR, rate))
        sf.write(os.path.join(job["out"], name), np.clip(out * 0.5, -1, 1), rate, subtype="PCM_24")
        singers.append(dict(file=name, voice=v["id"], part=-1 if part is None else part))
    result = dict(singers=singers, rate=rate, mode=job.get("mode", "choir"), device=s.device, seconds=round(time.time() - progress.start, 1))
    if s.device == "cuda":
        result["vram_mb"] = round(s.t.cuda.max_memory_allocated() / 2 ** 20)
    with open(os.path.join(job["out"], "result.json"), "w", encoding="utf-8") as f:
        json.dump(result, f, ensure_ascii=False)
    progress.write(dict(stage="完成", done=1, total=1, finished=True, seconds=result["seconds"]))
    return result


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    if sys.argv[1] == "--check":
        folder = os.path.join(HOME, "check")
        os.makedirs(folder, exist_ok=True)
        job = dict(input=os.path.join(HERE, "voices", "sing_m2.flac"), out=folder, mode="choir", singers=2)
    else:
        with open(sys.argv[1], encoding="utf-8-sig") as f:
            job = json.load(f)
    try:      # nothing can be reported through files if they cannot be written: the exit code tells the plug-in
        os.makedirs(job["out"], exist_ok=True)
        with open(os.path.join(job["out"], "log.txt"), "w", encoding="utf-8"):
            pass
    except OSError as e:
        if sys.stderr is not None:
            print(e, file=sys.stderr)
        sys.exit(3)
    if sys.stdout is None or sys.stderr is None:      # started without a console by the plug-in
        sys.stdout = sys.stderr = open(os.path.join(job["out"], "log.txt"), "w", encoding="utf-8", buffering=1)
    progress = Progress(job["out"])
    try:
        print(json.dumps(run(job, progress), ensure_ascii=False))
    except Stop as e:
        progress.write(dict(stage="停止", error=str(e)))
        sys.exit(2)
    except Exception as e:  # noqa: BLE001 - the person sees a sentence, the details go to error.txt
        with open(os.path.join(job["out"], "error.txt"), "w", encoding="utf-8") as f:
            f.write(traceback.format_exc())
        low = "out of memory" in str(e).lower() or isinstance(e, MemoryError)
        progress.write(dict(stage="停止", error="記憶體不夠。請關掉其他程式，或減少人數再試一次" if low else "生成失敗：" + str(e)[:160]))
        traceback.print_exc()
        sys.exit(1)


if __name__ == "__main__":
    main()
