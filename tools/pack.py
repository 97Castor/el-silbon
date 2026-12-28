"""Puts the mod into a zip: python pack.py <ElSilbon.asi> <ElSilbon.dll>
Next to it in package/ElSilbon/licences.txt go the licences of the libraries inside ElSilbon.dll (asks cargo)."""
import glob, json, os, re, subprocess, sys, zipfile

root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
target = "x86_64-pc-windows-msvc"


def cargo(*words):
    return subprocess.run(["cargo", *words], cwd=root + "/figure", capture_output=True, check=True, encoding="utf-8").stdout


def licences():
    inside = {tuple(l.split()[:2]) for l in cargo("tree", "--target", target, "-e", "normal,no-proc-macro", "--prefix", "none").splitlines() if l.strip()}
    out, texts = ["The libraries inside ElSilbon.dll, and the Rust standard library (MIT or Apache-2.0, https://github.com/rust-lang/rust).\n"], {}
    for p in sorted(json.loads(cargo("metadata", "--format-version", "1", "--filter-platform", target))["packages"], key=lambda p: p["name"]):
        if (p["name"], "v" + p["version"]) not in inside or p["name"] == "elsilbon": continue
        found = [f for f in glob.glob(os.path.dirname(p["manifest_path"]) + "/**/*", recursive=True)
                 if os.path.isfile(f) and re.match(r"(licen[sc]e|copying)", os.path.basename(f), re.I)]
        mit = [f for f in found if "mit" in os.path.basename(f).lower()] or found
        if not mit: sys.exit(f"{p['name']} has no licence file")
        # the C part of minhook has one of its own, and so has what tracing-core took over
        for f in mit + [f for f in found if os.path.dirname(f) != os.path.dirname(mit[0]) and f not in mit]:
            texts.setdefault(open(f, encoding="utf-8").read().strip(), []).append(f"{p['name']} {p['version']} ({p['license']})")
    for text, names in texts.items(): out.append("=" * 100 + "\n" + "\n".join(dict.fromkeys(names)) + "\n\n" + text + "\n")
    with open(root + "/package/ElSilbon/licences.txt", "w", encoding="utf-8", newline="\r\n") as f: f.write("\n".join(out))


licences()
version = re.search(r'^version = "(.+)"', open(root + "/figure/Cargo.toml").read(), re.M)[1]
name = f"{root}/ElSilbon-{version}.zip"
files = [(sys.argv[1], "ElSilbon.asi"), (sys.argv[2], "ElSilbon.dll"), (root + "/LICENSE", "ElSilbon/LICENSE.txt"), (root + "/NOTICE.md", "ElSilbon/NOTICE.md")]
files += [(f, os.path.relpath(f, root + "/package").replace("\\", "/")) for f in sorted(glob.glob(root + "/package/**/*", recursive=True)) if os.path.isfile(f)]
with zipfile.ZipFile(name, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
    for path, inside in files: z.write(path, inside)
print(name, os.path.getsize(name), len(files), "files")
