# PlatformIO "pre:" script: makes the firmware the same no matter which folder or computer builds it.
#
# Everyday comparison: a compiler writes the address of the kitchen it cooked in on the
# label of every dish ("/Users/anna/project/..." or "/home/runner/..."). Same recipe, same
# food, different labels, so the fingerprints differ. We tell the compiler to print a neutral
# label ("/build/...") instead. This changes only labels, never what the firmware does.
#
# Used by platformio.ini (extra_scripts = pre:scripts/reproducible.py).
Import("env")  # noqa: F821  (provided by PlatformIO)
import os

project = env["PROJECT_DIR"]
packages = env.subst("$PROJECT_PACKAGES_DIR")
maps = [(project, "/build/project")]
if packages and os.path.isdir(packages):
    maps.append((packages, "/build/packages"))
# The Arduino framework folder can carry a version suffix on one computer and not on another.
try:
    fw = env.PioPlatform().get_package_dir("framework-arduinoespressif32")
    if fw:
        maps.append((os.path.realpath(fw), "/build/framework"))
        maps.append((fw, "/build/framework"))
except Exception:
    pass

flags = []
for src, dst in maps:
    flags.append("-ffile-prefix-map=%s=%s" % (src, dst))
# GCC uses the LAST matching map, so the most specific (framework) comes last.
env.Append(CCFLAGS=flags, ASFLAGS=flags)
