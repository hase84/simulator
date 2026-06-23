import subprocess
import time
import re
import sys

def clean_ansi(text):
    ansi_escape = re.compile(r'(?:\x1b\[[0-9;]*[a-zA-Z]|\x1b\(B)')
    return ansi_escape.sub('', text)

def main():
    print("Launching simulator...")
    proc = subprocess.Popen(
        ['./build/simulator.exe'],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True
    )
    time.sleep(1.5)
    proc.terminate()
    out, err = proc.communicate(timeout=2.0)
    print("STDOUT LENGTH:", len(out))
    print("STDERR LENGTH:", len(err))
    print("CLEANED STDOUT FIRST 500 CHARS:")
    print(clean_ansi(out)[:500])
    print("CLEANED STDOUT LAST 500 CHARS:")
    print(clean_ansi(out)[-500:])

if __name__ == '__main__':
    main()
