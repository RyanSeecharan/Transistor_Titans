"""Build/run platform-independent C tests using GCC, Clang or a custom CC."""
from pathlib import Path
import os, subprocess, tempfile, shutil
root=Path(__file__).resolve().parents[1]
cc=os.environ.get("CC") or shutil.which("gcc") or shutil.which("clang")
if not cc:
    raise SystemExit("Install GCC or Clang, or run the PlatformIO native environment.")
modules=["metrics","signal_processing","crc16","settings","records","alarm","auth","session_policy"]
with tempfile.TemporaryDirectory() as d:
    target=Path(d)/("tests.exe" if os.name=="nt" else "tests")
    args=[cc,"-std=c11","-DAPP_TEST_DEMO_CREDENTIALS","-Wall","-Wextra","-Werror","-pedantic","-I"+str(root/"include"),
          str(root/"test/test_native/test_main.c")]+[str(root/f"src/app/{m}.c") for m in modules]+["-lm","-o",str(target)]
    subprocess.run(args,check=True)
    subprocess.run([str(target)],check=True)
