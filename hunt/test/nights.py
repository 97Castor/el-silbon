"""Many nights in the trial world (world.cpp) at once: python nights.py <folder of world.exe and ElSilbon.asi> <seeds> [scene ...]
One line per scene: how often each thing happened in a night. Then everything that was wrong; exit 1 if anything was.
nights/plan.json and nights/<scene>_<seed>/now.txt tell a program that watches how far it is."""
import collections, concurrent.futures, json, os, re, shutil, subprocess, sys, threading, time

here, seeds = os.path.abspath(sys.argv[1]), int(sys.argv[2])
scenes = sys.argv[3:] or ("calls town walks shots trips swerve mini giant house bumper bike bus heli police five rain fire grenade photo beach escape xmas hat arm "
                          "be bedrive besave beswap bedie bereload benever benosave benight "
                          "share idle careful runner shooter ghost city room roof driver parked dog mission pause key swim lost menu stuck").split()
SAID = {"here": "he is here", "lost": "he lost", "shot": "shot from", "rage": "he comes for", "caught": "caught", "ghost": "the game (?:moves|finds) him", "fell": "he fell", "burns": "he is on fire", "rain": "it rains", "nothing": "that cannot be done here|there is no"}
plan = {"start": time.time(), "nights": [[s, i] for s in scenes for i in range(1, seeds + 1)], "done": {}}
lock = threading.Lock()


def tell():
    p = os.path.join(here, "nights", "plan.json")
    os.makedirs(os.path.dirname(p), exist_ok=True)
    with lock:
        try:
            with open(p + ".new", "w") as f: json.dump(plan, f)
            os.replace(p + ".new", p)
        except OSError: pass  # it is being read


def night(job):
    scene, seed = job
    d = os.path.join(here, "nights", f"{scene}_{seed}")
    os.makedirs(d + "/ElSilbon/ready", exist_ok=True)
    for old in ("ElSilbon/log.txt", "ElSilbon/settings.ini", "now.txt", "reports.txt"):
        if os.path.exists(f"{d}/{old}"): os.remove(f"{d}/{old}")
    if scene == "xmas": open(d + "/ElSilbon/settings.ini", "w").write("[ElSilbon]\ncostume=2\n")
    crashed = seed % 2
    if scene == "share":  # the run before, and the start of this one, which ElSilbon.dll writes
        open(d + "/ElSilbon/log.txt", "w", newline="").write("".join(f"2026-12-{t}\r\n" for t in (
            "01 09:00:00  ---- El Silbon 0.14.0 ----", "01 09:01:00  trick: bus", ("02 10:00:00" if crashed else "02 11:30:00") + "  ---- El Silbon 0.14.0 ----",
            "02 11:31:00  trick: leap", "02 11:31:01  trick: ride", *(["02 11:31:02  trick over: ride", "02 11:31:03  trick over: leap"] * (not crashed)), "02 12:00:00  ---- El Silbon 0.14.0 ----")))
    shutil.copy(here + "/ElSilbon.asi", d)
    shutil.copy(here + "/ElSilbon/face.jpg", d + "/ElSilbon")
    if not os.path.exists(d + "/ElSilbon/sounds"): shutil.copytree(here + "/ElSilbon/sounds", d + "/ElSilbon/sounds", copy_function=os.link)
    try: r = subprocess.run([here + "/world.exe", d + "/ElSilbon.asi", scene, str(seed)], capture_output=True, timeout=100)
    except subprocess.TimeoutExpired: return scene, seed, "  0 0  WRONG   it never ended\n", 1
    text = r.stdout.decode("utf-8", "replace")
    open(d + "/out.txt", "w", encoding="utf-8").write(text)
    if left := os.listdir(d + "/ElSilbon/ready"): text += f"  0 0  WRONG   the marks {left} are left\n"
    text += "".join(f"  0 0  WRONG   {w}\n" for w in reports(d, scene, crashed))
    if r.returncode > 1: text += f"  0 0  WRONG   it broke off with {r.returncode:#x}\n"
    return scene, seed, text, r.returncode


def reports(d, scene, crashed):
    """What is not as it should be with the performance data that was sent, by Discord's rules and our own."""
    if not os.path.exists(d + "/reports.txt"): return
    for line in open(d + "/reports.txt", encoding="utf-8"):
        m = json.loads(line)
        e = m["embeds"][0]
        texts = [e["title"]] + [f[k] for f in e["fields"] for k in ("name", "value")]
        if m["allowed_mentions"] != {"parse": []} or len(m["embeds"]) != 1 or not all(texts) or max(map(len, texts)) > 1024 or sum(map(len, texts)) > 6000: yield "Discord does not take the report"
        if any(w in line for w in (":\\\\", ":/", "image", os.environ.get("USERNAME", ":/"))): yield "the report says too much"
        if not re.search(r"\*\*58 FPS\*\*, 1% low 20, \D+ 50 ms", line) or "0.25 ms" not in line: yield "the report has other numbers"
        if ("ÖSSZEOMLÁS: ElSilbon.asi+0x1030, közben: leap / ride" if crashed else '"rendben"') not in line: yield "the run before ended otherwise"


def one(job):
    out = night(job)
    plan["done"][f"{job[0]}_{job[1]}"] = out[2].count("  WRONG  ")
    tell()
    return out


with open(here + "/ViceHook-crash.txt", "w") as f: f.write("ViceHook 0.32.0\nException: 0xC0000005\nIn module: C:\\Games\\mods\\ElSilbon.asi+0x1030\nPlugins: 3\n")
os.utime(f.name, (time.mktime((2026, 12, 2, 11, 0, 0, 0, 0, -1)),) * 2)
tell()
with concurrent.futures.ThreadPoolExecutor(max(2, os.cpu_count() - 3)) as pool:
    done = list(pool.map(one, plan["nights"]))
plan["end"] = time.time()
tell()
wrong = collections.Counter()
print(f"{'a night':9}" + "".join(f"{k:>9}" for k in SAID))
for scene in scenes:
    texts = [t for s, _, t, _ in done if s == scene]
    did = collections.Counter(m for t in texts for m in re.findall(r"  log     trick: (.+?)\s*$", t, re.M))
    print(f"{scene:9}" + "".join(f"{sum(len(re.findall('  log     (?:' + v + ')', t)) for t in texts) / seeds:9.1f}" for v in SAID.values()) + "   " + ", ".join(f"{k} {c}" for k, c in did.most_common()))
for scene, seed, text, code in done:
    for line in text.splitlines():
        if "  WRONG  " in line: wrong[(re.sub(r"[-\d.]+", "N", line.split("WRONG")[1].strip()), scene)] += 1
for (what, scene), n in wrong.most_common(): print(f"WRONG {n:4} {scene:8} {what}")
bad = [f"{s}_{i}" for s, i, _, c in done if c]
print(f"{len(done)} nights, {len(bad)} with something wrong:", *bad[:12])
sys.exit(bool(bad))
