"""Link the hidden Main probe to the built production host, QML and renderer.

Run after `cmake --build build --target cavo-studio`; no user app is launched.
Uses only the project's existing Ninja / C++ / Qt development tools.
"""
from pathlib import Path
import os
import argparse
import shlex
import subprocess
import tempfile

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--home-only", action="store_true", help="Only local homepage interactions; no model requests")
parser.add_argument("--settings-only", action="store_true", help="Production model settings with a localhost catalog; no model requests")
parser.add_argument("--surface-only", action="store_true", help="Production surface CAM controls with the real SDK; no network requests")
parser.add_argument("--surface-role", choices=("both", "front", "lid"), default="both", help="Select a surface row; default checks front and lid")
options = parser.parse_args()

root = Path(__file__).resolve().parent.parent
build = root / "build"
commands = subprocess.check_output(
    ["ninja", "-C", str(build), "-t", "commands", "cavo-studio"], text=True
).splitlines()
link = shlex.split(next(line for line in reversed(commands) if " -o cavo-studio.app/" in line))
objects = [str(build / flag) for flag in link if flag.endswith(".o") and not flag.endswith("/main.cpp.o")]
libraries = []
for flag in link[link.index("-o") + 2:]:
    if flag == "&&":
        break
    libraries.append(str(build / flag) if flag.endswith(".a") and not Path(flag).is_absolute() else flag)
qt = shlex.split(subprocess.check_output(
    ["pkg-config", "--cflags", "--libs", "Qt6QuickControls2", "Qt6Quick", "Qt6Network", "Qt6Test", "Qt6Sql"], text=True
))
with tempfile.TemporaryDirectory(prefix="cavo-home-proposal-test-") as scratch:
    binary = Path(scratch) / "home-proposal-ui-test"
    subprocess.run(["c++", "-std=c++20", "-I", str(root), "-I", str(root.parent.parent / "maker-sdk/include"),
                    str(root / "tests/unit" / ("surface_job_ui_test.cpp" if options.surface_only else
                                              "agent_settings_ui_test.cpp" if options.settings_only else
                                              "home_interaction_ui_test.cpp" if options.home_only else "home_proposal_ui_test.cpp")),
                    *objects, *qt, *libraries, "-o", str(binary)], check=True)
    env = os.environ.copy()
    for key in ("CAVO_IOT_APP_CONFIG", "CAVO_IOT_MAIN_TARGET", "CAVO_IOT_CAMERA_TARGET"):
        env.pop(key, None)
    env.update(QT_QPA_PLATFORM="offscreen", QSG_RHI_BACKEND="software", QT_QUICK_BACKEND="software",
               CAVO_RUNTIME_CONFIG=str(Path(scratch) / "no-runtime.json"),
               CAVO_MAKO_CORE_LIBRARY=str(build / "cavo-studio.app/Contents/Frameworks/libmako_core.dylib"),
               CAVO_MAKER_SDK_LIBRARY=str(build / "cavo-studio.app/Contents/Frameworks/libmaker_sdk.dylib"),
               CAVO_SURFACE_TEST_ROLE=options.surface_role,
               CAVO_HOME_TEST_DESIGN=str(root.parent.parent / "maker-sdk/contracts/fixtures/control-v1/generate-finger-joint-box.json"))
    subprocess.run([str(binary)], cwd=root, env=env, check=True)
