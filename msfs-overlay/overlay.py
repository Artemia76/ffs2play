#!/usr/bin/env python3
"""Feasibility trial : callsigns drawn over MSFS 2024 by a transparent window which lets the mouse through. Cockpit view
only. MSFS must be windowed or borderless. Reads the simulator, changes nothing in it.
  python msfs-overlay/overlay.py [--seconds N]   runs until the settings window is closed
  python msfs-overlay/overlay.py --check         checks the projection, without MSFS"""
import argparse, ctypes, math, struct, sys, time
from ctypes import byref, c_char_p, c_float, c_uint32 as u32, c_void_p, wintypes

DLL = "C:/MSFS 2024 SDK/SimConnect SDK/lib/SimConnect.dll"
FEET, EARTH, KEY = 0.3048, 6371000.0, "#010101"
FLOAT64, STRING64, UNUSED = 4, 7, 0xFFFFFFFF
ONCE_PER_FRAME, AIRCRAFT, COCKPIT = 2, 2, 2
CAMERA = [("PLANE LATITUDE", "degrees"), ("PLANE LONGITUDE", "degrees"), ("PLANE ALTITUDE", "feet"),
          ("PLANE PITCH DEGREES", "degrees"), ("PLANE BANK DEGREES", "degrees"), ("PLANE HEADING DEGREES TRUE", "degrees"),
          ("CAMERA GAMEPLAY PITCH YAW:0", "degrees"), ("CAMERA GAMEPLAY PITCH YAW:1", "degrees"),
          ("CAMERA STATE", "number"), ("COCKPIT CAMERA ZOOM", "percent")]
TRAFFIC = [("ATC ID", None), ("AI TRAFFIC STATE", None), ("IS USER SIM", "number"), ("PLANE LATITUDE", "degrees"),
           ("PLANE LONGITUDE", "degrees"), ("PLANE ALTITUDE", "feet")]


def axes(heading, pitch, roll=0.0):
    """Right, forward and up vectors of a body, in a frame (x right or east, y ahead or north, z up).
    Degrees ; heading clockwise, pitch nose up, roll to the right."""
    h, p, r = (math.radians(v) for v in (heading, pitch, roll))
    forward = (math.sin(h) * math.cos(p), math.cos(h) * math.cos(p), math.sin(p))
    right = (math.cos(h), -math.sin(h), 0.0)
    up = (-math.sin(h) * math.sin(p), -math.cos(h) * math.sin(p), math.cos(p))
    return (tuple(a * math.cos(r) - b * math.sin(r) for a, b in zip(right, up)), forward,
            tuple(b * math.cos(r) + a * math.sin(r) for a, b in zip(right, up)))


def dot(a, b):
    return sum(x * y for x, y in zip(a, b))


def offset(origin, target):
    """East, north and up distances in metres between two (latitude, longitude, altitude in feet)."""
    north = math.radians(target[0] - origin[0]) * EARTH
    east = math.radians((target[1] - origin[1] + 180) % 360 - 180) * EARTH * math.cos(math.radians(origin[0]))
    return east, north, (target[2] - origin[2]) * FEET - (east * east + north * north) / (2 * EARTH)


def project(vector, plane, view, fov, width, height):
    """Pixel of a vector (east, north, up), or None behind the camera. plane : heading, pitch up, roll right ;
    view : yaw to the right and pitch up, relative to the aircraft ; fov : vertical, degrees."""
    body = [dot(vector, axis) for axis in axes(*plane)]
    x, depth, y = (dot(body, axis) for axis in axes(*view))
    if depth < 1:
        return None
    scale = height / 2 / math.tan(math.radians(fov) / 2)
    return width / 2 + x / depth * scale, height / 2 - y / depth * scale


def check():
    def near(got, want):
        assert got and max(abs(a - b) for a, b in zip(got, want)) < 0.01, (got, want)
    screen = (90, 2000, 1000)
    near(project((0, 100, 0), (0, 0, 0), (0, 0), *screen), (1000, 500))
    near(project((100, 0, 0), (90, 0, 0), (0, 0), *screen), (1000, 500))
    near(project((50, 100, 0), (0, 0, 0), (0, 0), *screen), (1250, 500))       # to the right
    near(project((0, 100, 50), (0, 0, 0), (0, 0), *screen), (1000, 250))       # above
    near(project((100, 0, 0), (0, 0, 0), (90, 0), *screen), (1000, 500))       # looking right
    near(project((0, 100, 100), (0, 0, 0), (0, 45), *screen), (1000, 500))     # looking up
    near(project((0, 100, 100), (0, 45, 0), (0, 0), *screen), (1000, 500))     # nose up
    near(project((50, 100, 0), (0, 0, 90), (0, 0), *screen), (1000, 250))      # right wing down : right becomes up
    assert project((0, -100, 0), (0, 0, 0), (0, 0), *screen) is None
    east, north, up = offset((49, 179.999, 0), (49, -179.999, 100))
    assert 140 < east < 150 and north == 0 and 30.4 < up < 30.5
    print("projection : ok")


class Simulator:
    def __init__(self):
        self.dll, self.handle = ctypes.WinDLL(DLL), c_void_p()
        for name, kinds in (("Open", [c_void_p, c_char_p, c_void_p, u32, c_void_p, u32]), ("Close", [c_void_p]),
                            ("AddToDataDefinition", [c_void_p, u32, c_char_p, c_char_p, u32, c_float, u32]),
                            ("RequestDataOnSimObject", [c_void_p] + [u32] * 8),
                            ("RequestDataOnSimObjectType", [c_void_p] + [u32] * 4),
                            ("GetNextDispatch", [c_void_p] * 3)):
            getattr(self.dll, "SimConnect_" + name).argtypes = kinds
        if self.call("Open", byref(self.handle), b"FFS2Play overlay trial", None, 0, None, 0, raw=True) != 0:
            sys.exit("MSFS does not answer")
        for definition, variables in ((1, CAMERA), (2, TRAFFIC)):
            for name, unit in variables:
                self.call("AddToDataDefinition", definition, name.encode(), unit and unit.encode(),
                          FLOAT64 if unit else STRING64, 0.0, UNUSED)
        self.call("RequestDataOnSimObject", 1, 1, 0, ONCE_PER_FRAME, 1, 0, 0, 0)
        self.camera, self.traffic, self.frames, self.asked, self.running = None, {}, 0, 0.0, True

    def call(self, name, *values, raw=False):
        return getattr(self.dll, "SimConnect_" + name)(*(values if raw else (self.handle,) + values))

    def update(self, radius):
        now = time.time()
        if now - self.asked > 0.1:
            self.asked = now
            self.call("RequestDataOnSimObjectType", 2, 2, radius, AIRCRAFT)
        data, size = c_void_p(), u32()
        while self.running and self.call("GetNextDispatch", byref(data), byref(size)) == 0:
            message = ctypes.string_at(data, size.value)
            code = struct.unpack_from("<I", message, 8)[0]
            if code == 1:
                print("SimConnect exception", struct.unpack_from("<3I", message, 12))
            elif code == 3:
                self.running = False
            elif code == 8:
                self.camera, self.frames = struct.unpack_from("<%dd" % len(CAMERA), message, 40), self.frames + 1
            elif code == 9 and len(message) >= 40 + 160:
                ident, state, user, *place = struct.unpack_from("<64s64s4d", message, 40)
                ident, state = (v.split(b"\0")[0].decode("utf-8", "replace") for v in (ident, state))
                if not user and state != "STATE_SLEEP":        # parked aircraft are only scenery
                    self.traffic[struct.unpack_from("<I", message, 16)[0]] = (now, ident, place)
        self.traffic = {k: v for k, v in self.traffic.items() if now - v[0] < 1.5}


def main(seconds):
    import tkinter as tk
    ctypes.windll.shcore.SetProcessDpiAwareness(2)
    user32 = ctypes.WinDLL("user32")
    user32.GetAncestor.restype = user32.GetForegroundWindow.restype = user32.FindWindowW.restype = wintypes.HWND
    user32.GetAncestor.argtypes = [wintypes.HWND, wintypes.UINT]
    user32.GetClientRect.argtypes = [wintypes.HWND, c_void_p]
    user32.ClientToScreen.argtypes = [wintypes.HWND, c_void_p]
    user32.GetWindowLongPtrW.argtypes, user32.GetWindowLongPtrW.restype = [wintypes.HWND, ctypes.c_int], ctypes.c_ssize_t
    user32.SetWindowLongPtrW.argtypes = [wintypes.HWND, ctypes.c_int, ctypes.c_ssize_t]
    sim, begin = Simulator(), time.time()

    panel = tk.Tk()
    panel.title("FFS2Play - essai des indicatifs")
    panel.attributes("-topmost", True)
    fov, above, radius = tk.DoubleVar(value=50), tk.DoubleVar(value=10), tk.DoubleVar(value=5)
    flip_yaw, flip_pitch = tk.BooleanVar(), tk.BooleanVar()
    for text, variable, low, high, step in (("Angle de champ vertical (degrés)", fov, 10, 110, 0.5),
                                            ("Hauteur du texte au-dessus de l'avion (m)", above, 0, 50, 1),
                                            ("Portée (km)", radius, 1, 40, 1)):
        tk.Scale(panel, label=text, variable=variable, from_=low, to=high, resolution=step, orient="horizontal",
                 length=420).pack(padx=8)
    tk.Checkbutton(panel, text="Inverser gauche / droite", variable=flip_yaw).pack(anchor="w", padx=8)
    tk.Checkbutton(panel, text="Inverser haut / bas", variable=flip_pitch).pack(anchor="w", padx=8)
    status = tk.Label(panel, justify="left", anchor="w", font=("Consolas", 10))
    status.pack(fill="x", padx=8, pady=6)

    glass = tk.Toplevel(panel)
    glass.overrideredirect(True)
    glass.attributes("-topmost", True, "-transparentcolor", KEY)
    canvas = tk.Canvas(glass, bg=KEY, highlightthickness=0)
    canvas.pack(fill="both", expand=True)
    glass.update()
    window = user32.GetAncestor(glass.winfo_id(), 2)
    # Layered, transparent to the mouse, never active, not in the task bar
    user32.SetWindowLongPtrW(window, -20, user32.GetWindowLongPtrW(window, -20) | 0x80000 | 0x20 | 0x08000000 | 0x80)

    shown = {"area": None, "visible": True, "labels": 0, "most": 0, "draws": 0, "told": 0.0, "frames": 0, "drawn": 0}

    def tick():
        sim.update(int(radius.get() * 1000))
        now = time.time()
        if not sim.running or (seconds and now - begin > seconds):
            panel.destroy()
            return
        game = user32.FindWindowW("AceApp", None)
        front = user32.GetForegroundWindow()
        visible = bool(game) and front in (game, user32.GetAncestor(panel.winfo_id(), 2))
        if visible:
            rect, corner = wintypes.RECT(), wintypes.POINT(0, 0)
            user32.GetClientRect(game, byref(rect))
            user32.ClientToScreen(game, byref(corner))
            area = (rect.right, rect.bottom, corner.x, corner.y)
            if area != shown["area"] and rect.right > 0:
                shown["area"] = area
                glass.geometry("%dx%d+%d+%d" % area)
        if visible != shown["visible"]:
            shown["visible"] = visible
            glass.deiconify() if visible else glass.withdraw()
        canvas.delete("all")
        shown["labels"], shown["draws"] = 0, shown["draws"] + 1
        if visible and shown["area"] and sim.camera and sim.camera[8] == COCKPIT:
            lat, lon, alt, pitch, bank, heading, look_pitch, look_yaw = sim.camera[:8]
            width, height = shown["area"][:2]
            plane = (heading, -pitch, -bank)                   # SimConnect : positive nose down and to the left
            view = (-look_yaw if flip_yaw.get() else look_yaw, -look_pitch if flip_pitch.get() else look_pitch)
            for _, ident, place in sim.traffic.values():
                vector = offset((lat, lon, alt), place)
                distance = math.sqrt(dot(vector, vector))
                centre = project(vector, plane, view, fov.get(), width, height)
                label = project((vector[0], vector[1], vector[2] + above.get()), plane, view, fov.get(), width, height)
                if not centre or not label or distance > radius.get() * 1000:
                    continue
                if not (0 <= centre[0] <= width and 0 <= centre[1] <= height):
                    continue
                shown["labels"] += 1
                x, y = centre
                canvas.create_line(x - 8, y, x + 9, y, fill="#00ff60", width=2)
                canvas.create_line(x, y - 8, x, y + 9, fill="#00ff60", width=2)
                text = canvas.create_text(label[0], label[1], text="%s  %.1f km" % (ident, distance / 1000), anchor="s",
                                          fill="#ffe000", font=("Segoe UI", 12, "bold"))
                back = canvas.create_rectangle(canvas.bbox(text), fill="#202020", outline="")
                canvas.tag_lower(back, text)
        shown["most"] = max(shown["most"], shown["labels"])
        if now - shown["told"] > 0.5:
            span = now - shown["told"]
            rates = (sim.frames - shown["frames"]) / span, (shown["draws"] - shown["drawn"]) / span
            shown.update(told=now, frames=sim.frames, drawn=shown["draws"])
            if sim.camera:
                status["text"] = ("Regard : haut/bas %.1f  gauche/droite %.1f\nVue %d (2 = cockpit)  zoom lu %.1f %%\n"
                                  "Avions suivis %d, à l'écran %d\nCaméra %.0f/s, dessin %.0f/s" % (
                                      sim.camera[6], sim.camera[7], sim.camera[8], sim.camera[9], len(sim.traffic),
                                      shown["labels"], *rates))
        panel.after(5, tick)

    final = {}
    tick()
    for variable, name in ((fov, "fov"), (above, "above"), (radius, "radius"), (flip_yaw, "flip_yaw"), (flip_pitch, "flip_pitch")):
        final[name] = variable.get()
        variable.trace_add("write", lambda *_, v=variable, n=name: final.__setitem__(n, v.get()))
    panel.mainloop()
    sim.call("Close")
    elapsed = time.time() - begin
    print("settings", final)
    print("window %s, most labels %d, traffic %d, camera %.0f/s, drawing %.0f/s" % (
        shown["area"], shown["most"], len(sim.traffic), sim.frames / elapsed, shown["draws"] / elapsed))


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--seconds", type=float, default=0)
    parser.add_argument("--check", action="store_true")
    options = parser.parse_args()
    check() if options.check else main(options.seconds)
