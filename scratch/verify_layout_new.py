import subprocess
import time
import re
import sys
import os
import threading

# Force stdout to UTF-8 to prevent charmap encoding errors with box-drawing characters
try:
    sys.stdout.reconfigure(encoding='utf-8')
except AttributeError:
    pass

def clean_ansi(text):
    ansi_escape = re.compile(r'(?:\x1b\[[0-9;]*[a-zA-Z]|\x1b\(B|\x1bOP|\x1bOQ|\x1bOR|\x1bOS)')
    return ansi_escape.sub('', text)

# Global buffer to store stdout data
stdout_buffer = bytearray()
buffer_lock = threading.Lock()

def read_stdout_thread(proc):
    global stdout_buffer
    while True:
        try:
            data = proc.stdout.read(4096)
            if not data:
                break
            with buffer_lock:
                stdout_buffer.extend(data)
        except Exception:
            break

def get_last_screen():
    global stdout_buffer
    with buffer_lock:
        data_copy = bytes(stdout_buffer)
        
    text = data_copy.decode("utf-8", errors="ignore")
    screens = text.split("SIMULATOR DASHBOARD")
    if not screens or len(screens) < 2:
        return text
    # Get last screen
    last_screen = "SIMULATOR DASHBOARD" + screens[-1]
    return clean_ansi(last_screen)

def main():
    print("Launching simulator...")
    env = os.environ.copy()
    env["COLUMNS"] = "130"
    env["LINES"] = "65"
    
    proc = subprocess.Popen(
        ['./build/simulator.exe'],
        stdin=subprocess.PIPE,
        stdout=subprocess.PIPE,
        stderr=subprocess.DEVNULL,
        env=env,
        text=False
    )
    
    t = threading.Thread(target=read_stdout_thread, args=(proc,), daemon=True)
    t.start()
    
    # Wait for the simulator to render a few frames
    time.sleep(2.0)
    
    # Send 'q' to exit
    proc.stdin.write(b'q')
    proc.stdin.flush()
    
    try:
        proc.wait(timeout=3.0)
        print("Simulator exited cleanly.")
    except subprocess.TimeoutExpired:
        print("Simulator timed out, terminating...")
        proc.terminate()
        proc.wait()
        
    screen = get_last_screen()
    print("\n--- CAPTURED SCREEN SNAPSHOT ---")
    print(screen)
    print("--------------------------------\n")
    
    # Assertions
    passed = True
    features = [
        ("FIRMWARE DEBUGGER", "FIRMWARE DEBUGGER"),
        ("OPCODE INJECTOR", "OPCODE INJECTOR"),
        ("REQUEST PROCESS VIEW", "REQUEST PROCESS VIEW"),
        ("SLAVE VRAM & DISPLAY", "SLAVE VRAM & DISPLAY"),
        ("LOG HISTORY & RAM OBSERVER", "LOG HISTORY & RAM OBSERVER"),
        ("SIMULATOR DASHBOARD", "SIMULATOR DASHBOARD"),
        ("MENU:", "MENU:")
    ]
    
    print("Verification checklist:")
    for feature_name, marker in features:
        if marker in screen:
            print(f"  [ OK ] Found '{feature_name}'")
        else:
            print(f"  [FAIL] Missing '{feature_name}'")
            passed = False
            
    if passed:
        print("\nAll new dashboard features successfully verified!")
        sys.exit(0)
    else:
        print("\nSome dashboard layout components were missing.")
        sys.exit(1)

if __name__ == '__main__':
    main()
