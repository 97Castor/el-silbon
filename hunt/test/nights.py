"""Many nights in the trial world (world.cpp) at once: python nights.py <folder of world.exe and ElSilbon.asi> <seeds> [scene ...]
One line per scene: how often each thing happened in a night. Then everything that was wrong; exit 1 if anything was."""
import collections, concurrent.futures, os, re, shutil, subprocess, sys

here, seeds = os.path.abspath(sys.argv[1]), int(sys.argv[2])
scenes = sys.argv[3:] or "idle careful runner shooter ghost city room roof driver parked dog mission pause key swim lost menu stuck".split()
SAID = {"here": "he is here", "lost": "he lost", "runs": "he runs", "shot": "shot from", "rage": "he comes for", "caught": "caught", "takes": "he takes the car", "flies": "the car flies", "stuck": "the car does not", "ghost": "the game (?:moves|finds) him", "fell": "he fell", "dog": "a dog"}


def night(job):
    scene, seed = job
    d = os.path.join(here, "nights", f"{scene}_{seed}")
    os.makedirs(d + "/ElSilbon", exist_ok=True)
    if os.path.exists(d + "/ElSilbon/log.txt"): os.remove(d + "/ElSilbon/log.txt")
    shutil.copy(here + "/ElSilbon.asi", d)
    shutil.copy(here + "/ElSilbon/face.jpg", d + "/ElSilbon")
    if not os.path.exists(d + "/ElSilbon/sounds"): shutil.copytree(here + "/ElSilbon/sounds", d + "/ElSilbon/sounds", copy_function=os.link)
    try: r = subprocess.run([here + "/world.exe", d + "/ElSilbon.asi", scene, str(seed)], capture_output=True, timeout=100)
    except subprocess.TimeoutExpired: return scene, seed, "  0 0  WRONG   it never ended\n", 1
    text = r.stdout.decode("utf-8", "replace")
    open(d + "/out.txt", "w", encoding="utf-8").write(text)
    return scene, seed, text if r.returncode < 2 else text + f"  0 0  WRONG   it broke off with {r.returncode:#x}\n", r.returncode


with concurrent.futures.ThreadPoolExecutor(9) as pool:
    done = list(pool.map(night, [(s, i) for s in scenes for i in range(1, seeds + 1)]))
wrong = collections.Counter()
print(f"{'a night':9}" + "".join(f"{k:>9}" for k in SAID))
for scene in scenes:
    texts = [t for s, _, t, _ in done if s == scene]
    print(f"{scene:9}" + "".join(f"{sum(len(re.findall('  log     ' + v, t)) for t in texts) / seeds:9.1f}" for v in SAID.values()))
for scene, seed, text, code in done:
    for line in text.splitlines():
        if "WRONG" in line: wrong[(re.sub(r"[-\d.]+", "N", line.split("WRONG")[1].strip()), scene)] += 1
for (what, scene), n in wrong.most_common(): print(f"WRONG {n:4} {scene:8} {what}")
bad = [f"{s}_{i}" for s, i, _, c in done if c]
print(f"{len(done)} nights, {len(bad)} with something wrong:", *bad[:12])
sys.exit(bool(bad))
