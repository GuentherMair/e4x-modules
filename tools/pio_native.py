"""PlatformIO pre-script of the host tests: every component sees the headers of
all others.

The contract headers make the components depend on each other in a circle, and
PlatformIO gives up on include paths there. It still decides by the includes
which components a suite needs.
"""
import glob
import os

Import("env")  # noqa: F821  (SCons)

root = env.subst("$PROJECT_DIR")  # noqa: F821
for pattern in ("components", os.path.join("test", "demo"),
                os.path.join("e4x-modules", "components")):
    env.Append(CPPPATH=sorted(glob.glob(  # noqa: F821
        os.path.join(root, pattern, "*", "include"))))
