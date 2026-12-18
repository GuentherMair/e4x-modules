"""Shared helpers for the web tests (not a test module itself).

The suites here run on the project in the current directory:
    python3 -m unittest discover -s e4x-modules/test/web
"""
import json
import pathlib
import shutil
import sys
import tempfile

E4X = pathlib.Path(__file__).resolve().parents[2]
REPO = pathlib.Path.cwd()  # the firmware project whose UI is checked
TOOLS = E4X / "tools"
CORE = E4X / "web"
if str(TOOLS) not in sys.path:
    sys.path.insert(0, str(TOOLS))

import build_web  # noqa: E402


def tmp_dir(testcase):
    d = pathlib.Path(tempfile.mkdtemp(prefix="e4m-web-"))
    testcase.addCleanup(shutil.rmtree, d, True)
    return d


def en_table():
    """The product's own strings, as in its en.json."""
    return json.loads((REPO / "web/i18n/en.json").read_text(encoding="utf-8"))


def core_table():
    return json.loads((CORE / "i18n/en.json").read_text(encoding="utf-8"))


def all_strings():
    both = {**core_table(), **en_table()}
    return {k: v for k, v in both.items() if not k.startswith("_")}


class Sources:
    """What ends up in the page: the core's files plus the product's."""

    def __init__(self):
        core, own = CORE / "src", REPO / "web/src"
        read = lambda p: p.read_text(encoding="utf-8") if p.is_file() else ""  # noqa: E731
        self.files = sorted(core.glob("*")) + sorted(own.glob("*"))
        self.core = read(core / "core.js")
        self.product = read(own / "product.js")
        self.app = self.core + self.product
        self.css = read(core / "core.css") + read(own / "product.css")
        self.icons = read(core / "icons.svg") + read(own / "icons.svg")
        self.html = read(core / "index.html")


def make_web_copy(testcase, extra_lang=None, translations=True):
    """Copy web/ to a temp dir; optionally add an override language file."""
    root = tmp_dir(testcase)
    shutil.copytree(REPO / "web", root / "web")
    if not translations:
        for path in (root / "web/i18n").glob("*.json"):
            if path.stem != "en":
                path.unlink()
    if extra_lang:
        code, table = extra_lang
        (root / "web/i18n" / f"{code}.json").write_text(
            json.dumps(table, ensure_ascii=False, indent=1), encoding="utf-8")
    return root / "web"


def override_of(en, name="Deutsch", direction="ltr", **changes):
    """Full-coverage override of en: every value gets a suffix-free copy."""
    t = {k: v for k, v in en.items()}
    t["_meta"] = {"name": name, "dir": direction}
    for k, v in changes.items():
        t[k.replace("__", ".")] = v
    return t
