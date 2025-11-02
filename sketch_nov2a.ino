# main.py
import threading
import serial
import serial.tools.list_ports
import time
from ursina import *
from collections import deque
# ---------------- Serial reading ----------------
COM_PORT = None   # set to e.g. 'COM5' if you know it, else leave None to pick interactively
BAUD = 9600
# shared state
joy_state = {
    'x': 512,
    'y': 512,
    'btn': 0,
    'connected': False,
    'last_update': time.time()
}
def list_com_ports():
    ports = list(serial.tools.list_ports.comports())
    return [p.device for p in ports]
def serial_reader_thread(port, baud):
    try:
        ser = serial.Serial(port, baud, timeout=1)
        print(f"[serial] Opened {port} @ {baud}")
        joy_state['connected'] = True
        # flush buffer
        ser.reset_input_buffer()
        while True:
            line = ser.readline().decode(errors='ignore').strip()
            if not line:
                continue
            # expect: x,y,btn
            parts = line.split(',')
            if len(parts) >= 3:
                try:
                    x = int(parts[0])
                    y = int(parts[1])
                    btn = int(parts[2])
                    # clamp typical 0..1023
                    x = max(0, min(1023, x))
                    y = max(0, min(1023, y))
                    btn = 1 if btn else 0
                    joy_state.update({'x': x, 'y': y, 'btn': btn, 'last_update': time.time()})
                except ValueError:
                    # skip bad lines
                    pass
            # small sleep not really necessary because readline blocks
    except Exception as e:
        print(f"[serial] Could not open serial port {port}: {e}")
        joy_state['connected'] = False
def start_serial_reader(auto_pick=True):
    global COM_PORT
    if COM_PORT is None and auto_pick:
        ports = list_com_ports()
        if not ports:
            print("[serial] No COM ports found. Plug in/pair HC-05 and try again.")
            return False
        # if multiple ports, print and pick the first which is likely the outgoing one
        print("[serial] Available COM ports:", ports)
        # try to auto-select a likely HC-05 (contains 'COM' on Windows)
        COM_PORT = ports[0]
        print(f"[serial] Auto-selected port {COM_PORT}. If wrong, set COM_PORT variable manually in script.")
    if COM_PORT:
        t = threading.Thread(target=serial_reader_thread, args=(COM_PORT, BAUD), daemon=True)
        t.start()
        return True
    return False
# ---------------- Ursina app ----------------
def clamp01(v): return max(0.0, min(1.0, v))
def normalized(val):
    # map 0..1023 -> -1..1 with center ~512
    return (val - 512) / 512.0
# smoothing parameters
SPEED = 4.0      # movement speed multiplier
ROT_SPEED = 180  # degrees per second for facing rotation
deadzone = 0.12  # joystick deadzone in normalized units
# start serial reader
start_serial_reader(auto_pick=True)
app = Ursina()
# ground and sky
ground = Entity(model='plane', color=color.rgb(30, 140, 60), scale=20, collider='box')
Sky()
# load your 3D character model if available; fallback to cube
import os
if os.path.exists('human.glb'):
    player_model = 'human.glb'
else:
    player_model = 'cube'  # placeholder
player = Entity(model=player_model, scale=1.2, position=(0,0.5,0))
# third-person camera
camera.parent = player
camera.position = (0, 2.0, -5.0)
camera.rotation = (10, 0, 0)
# store smoothed velocities
vel = Vec3(0,0,0)
# utility: apply deadzone
def apply_deadzone(v, dz):
    if abs(v) < dz:
        return 0.0
    # rescale so movement begins at zero after deadzone
    sign = 1 if v > 0 else -1
    v2 = (abs(v) - dz) / (1.0 - dz)
    return sign * clamp01(v2)
last_time = time.time()
def update():
    global vel, last_time
    now = time.time()
    dt = now - last_time
    last_time = now
    # fallback to keyboard if serial not connected
    if not joy_state['connected']:
        # keyboard control
        move_x = (held_keys['d'] - held_keys['a']) * 1.0
        move_z = (held_keys['s'] - held_keys['w']) * 1.0
    else:
        # read shared state
        nx = normalized(joy_state['x'])  # -1..1
        ny = normalized(joy_state['y'])  # -1..1
        # typical joystick Y up is lower values; invert if necessary
        ny = -ny
        nx = apply_deadzone(nx, deadzone)
        ny = apply_deadzone(ny, deadzone)
        move_x = nx
        move_z = ny
    # desired velocity in world coordinates: x lateral, z forward
    desired = Vec3(move_x * SPEED, 0, move_z * SPEED)
    # smooth the velocity (lerp)
    vel = lerp(vel, desired, 5 * dt)
    # move the player
    player.position += vel * dt
    # rotate the player to face movement direction if moving
    if vel.length() > 0.01:
        target_dir = Vec3(vel.x, 0, vel.z)
        # compute desired yaw
        yaw = degrees(atan2(-target_dir.x, target_dir.z))
        # smooth rotate towards yaw
        current_yaw = player.rotation_y
        # shortest angle lerp
        diff = (yaw - current_yaw + 180) % 360 - 180
        player.rotation_y += clamp(diff, -ROT_SPEED * dt, ROT_SPEED * dt)
    # optional: button action
    if joy_state.get('btn', 0):
        # do something when button pressed (jump, action) - example: quick up impulse
        if player.y <= 1.1:
            # simple jump
            player.y += 0.2
# show connection info
def input(key):
    if key == 'escape':
        application.quit()
# small HUD to show serial status
status_text = Text(text='Connecting...', position=window.top_left + Vec2(0.12, -0.08), origin=(0,0))
def late_update():
    if joy_state['connected']:
        status_text.text = f"BT Connected: {COM_PORT}  x={joy_state['x']} y={joy_state['y']} btn={joy_state['btn']}"
    else:
        status_text.text = "BT not connected - use WASD"
app.run()