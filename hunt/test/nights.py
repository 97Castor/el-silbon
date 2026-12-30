"""Many nights in the trial world (world.cpp) at once: python nights.py <folder of world.exe and ElSilbon.asi> <seeds> [scene ...]
One line per scene: how often each thing happened in a night. Then everything that was wrong; exit 1 if anything was.
nights/plan.json and nights/<scene>_<seed>/now.txt tell a program that watches how far it is."""
import collections, concurrent.futures, json, os, re, shutil, subprocess, sys, threading, time

here, seeds = os.path.abspath(sys.argv[1]), int(sys.argv[2])
scenes = sys.argv[3:] or ("calls town walks shots trips swerve mini giant house bumper bike bus heli police five rain fire grenade photo beach escape xmas hat arm "
                          "be bedrive besave beswap bedie bereload benever benosave benight "
                          "idle careful runner shooter ghost city room roof driver parked dog mission pause key swim lost menu stuck").split()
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
    for old in ("ElSilbon/log.txt", "ElSilbon/settings.ini", "now.txt"):
        if os.path.exists(f"{d}/{old}"): os.remove(f"{d}/{old}")
    if scene == "xmas": open(d + "/ElSilbon/settings.ini", "w").write("[ElSilbon]\ncostume=2\n")
    shutil.copy(here + "/ElSilbon.asi", d)
    shutil.copy(here + "/ElSilbon/face.jpg", d + "/ElSilbon")
    if not os.path.exists(d + "/ElSilbon/sounds"): shutil.copytree(here + "/ElSilbon/sounds", d + "/ElSilbon/sounds", copy_function=os.link)
    try: r = subprocess.run([here + "/world.exe", d + "/ElSilbon.asi", scene, str(seed)], capture_output=True, timeout=100)
    except subprocess.TimeoutExpired: return scene, seed, "  0 0  WRONG   it never ended\n", 1
    text = r.stdout.decode("utf-8", "replace")
    open(d + "/out.txt", "w", encoding="utf-8").write(text)
    if left := os.listdir(d + "/ElSilbon/ready"): text += f"  0 0  WRONG   the marks {left} are left\n"
    if r.returncode > 1: text += f"  0 0  WRONG   it broke off with {r.returncode:#x}\n"
    return scene, seed, text, r.returncode


def one(job):
    out = night(job)
    plan["done"][f"{job[0]}_{job[1]}"] = out[2].count("  WRONG  ")
    tell()
    return out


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
