import subprocess
import time
import re
import sys

sys.stdout.reconfigure(encoding='utf-8')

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
        text=True,
        encoding='utf-8',
        errors='replace'
    )
    time.sleep(1.0)
    proc.terminate()
    out, _ = proc.communicate(timeout=2.0)
    
    clean = clean_ansi(out)
    lines = clean.splitlines()
    
    print(f"\n--- FIRST 100 LINES OF SIMULATOR OUTPUT (Total lines: {len(lines)}) ---")
    for i in range(min(100, len(lines))):
        print(lines[i])
    print("----------------------------------------------------------------------\n")

if __name__ == '__main__':
    main()
