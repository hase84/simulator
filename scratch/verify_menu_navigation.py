import subprocess
import time
import re
import sys

# Configure stdout to use UTF-8 to prevent encoding errors on Windows when printing box-drawing chars
sys.stdout.reconfigure(encoding='utf-8')

def clean_ansi(text):
    ansi_escape = re.compile(r'(?:\x1b\[[0-9;]*[a-zA-Z]|\x1b\(B)')
    return ansi_escape.sub('', text)

def print_last_lines(text, num_lines=16):
    lines = text.splitlines()
    print("\n".join(lines[-num_lines:]))

def send_keys(proc, keys, delay=0.1):
    for k in keys:
        proc.stdin.write(k)
        proc.stdin.flush()
        time.sleep(delay)
    time.sleep(0.5)

def run_menu_test():
    print("Running menu navigation tests...")
    
    # 1. Initial State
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
    print("--- 1. Initial State (Main Menu) ---")
    print_last_lines(clean_ansi(out))
    
    # 2. Simulator Functions Menu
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
    send_keys(proc, '\r')
    proc.terminate()
    out, _ = proc.communicate(timeout=2.0)
    print("--- 2. Simulator Functions Menu ---")
    print_last_lines(clean_ansi(out))
    
    # 3. Debugging Menu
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
    send_keys(proc, '\x1b[B\r') # Down, Enter
    proc.terminate()
    out, _ = proc.communicate(timeout=2.0)
    print("--- 3. Debugging Menu ---")
    print_last_lines(clean_ansi(out))
    
    # 4. Opcode Execution Menu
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
    send_keys(proc, '\x1b[B\x1b[B\r') # Down, Down, Enter
    proc.terminate()
    out, _ = proc.communicate(timeout=2.0)
    print("--- 4. Opcode Execution Menu ---")
    print_last_lines(clean_ansi(out))

if __name__ == '__main__':
    run_menu_test()
