"""PlatformIO extra script: embed the git commit SHA into the firmware.

Defines FW_GIT_SHA="<short-sha>[+]" (+ = dirty worktree at build time), so a
flashed binary can be traced to the exact source commit it was compiled from,
and strips machine-specific paths so the same commit builds byte-identical
firmware anywhere.
"""
import subprocess
Import("env")


def _git(*args):
    try:
        out = subprocess.check_output(
            ["git"] + list(args), stderr=subprocess.DEVNULL, cwd=os.path.abspath("."))
        return out.decode().strip()
    except Exception:
        return ""


import os  # noqa: E402  (kept near Import for readability)

sha = _git("rev-parse", "--short=12", "HEAD")
if not sha and os.environ.get("GITHUB_SHA"):
    sha = os.environ["GITHUB_SHA"][:12]
if not sha:
    raise RuntimeError("Cannot determine firmware source commit; refusing untraceable build")
dirty = "+" if _git("status", "--porcelain") else ""

# Path-independent builds: strip the checkout path and the PlatformIO home
# (packages/framework sources) from __FILE__ strings and debug info, so the
# same commit produces the same firmware.bin on any machine / directory.
project_dir = env.subst("$PROJECT_DIR")
core_dir = env.subst("$PROJECT_CORE_DIR")
prefix_maps = [
    "-ffile-prefix-map=%s=." % project_dir,
    "-ffile-prefix-map=%s=PIO_CORE" % core_dir,
]
# Package dirs may carry an "@version" suffix when several versions are
# installed side by side (e.g. framework-arduinoespressif32@3.20011.230801):
# map each used package to a fixed name. Later maps take precedence in GCC.
platform = env.PioPlatform()
for pkg in platform.dump_used_packages():
    pkg_dir = platform.get_package_dir(pkg["name"])
    if pkg_dir:
        prefix_maps.append("-ffile-prefix-map=%s=PIO_PKG/%s" % (pkg_dir, pkg["name"]))
env.Append(CCFLAGS=prefix_maps)

env.Append(CPPDEFINES=[
    "FW_GIT_SHA=\\\"%s%s\\\"" % (sha, dirty),
])
print("git build id: %s%s" % (sha, dirty))
