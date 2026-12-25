import tkinter as tk
import re

#gpt'd for ez map building
MAP_WIDTH = 24
MAP_HEIGHT = 23
TILE_SIZE = 25

TILE_INFO = {
    0: {"name": "floor",        "color": "#f5f5f5"},
    2: {"name": "wall",         "color": "#2b2b2b"},
    4: {"name": "window",       "color": "#8a8a8a"},
    5: {"name": "table",        "color": "#c98a3e"},
    6: {"name": "diag / norm",  "color": "#2b2b2b"},
    7: {"name": "diag \\ norm", "color": "#2b2b2b"},
    8: {"name": "diag / mirr",  "color": "#4a4a90"},
    9: {"name": "diag \\ mirr", "color": "#4a4a90"},
}

TILE_CYCLE = [0, 2, 4, 5, 6, 7, 8, 9]


def parse_c_array(text, width, height):
    nums = list(map(int, re.findall(r"-?\d+", text)))

    expected = width * height

    if len(nums) != expected:
        raise ValueError(f"Expected {expected} values, got {len(nums)}")

    map_data = [[0 for _ in range(height)] for _ in range(width)]

    idx = 0

    for y in range(height):
        for x in range(width):
            map_data[x][y] = nums[idx]
            idx += 1

    return map_data


class MapEditor:
    def __init__(self, root):
        self.root = root
        self.root.title("doom editor")

        self.selected_tile = 2

        self.map = [[0 for _ in range(MAP_HEIGHT)] for _ in range(MAP_WIDTH)]

        main = tk.Frame(root)
        main.pack(fill="both", expand=True)

        sidebar = tk.Frame(main, padx=8, pady=8)
        sidebar.pack(side="left", fill="y")

        canvas_frame = tk.Frame(main)
        canvas_frame.pack(side="left")

        self.canvas = tk.Canvas(
            canvas_frame,
            width=MAP_WIDTH * TILE_SIZE,
            height=MAP_HEIGHT * TILE_SIZE,
            bg="white"
        )
        self.canvas.pack()

        self.canvas.bind("<Button-1>", self.paint)
        self.canvas.bind("<B1-Motion>", self.paint)
        self.canvas.bind("<Button-3>", self.cycle)

        tk.Label(sidebar, text="Tile palette", font=("TkDefaultFont", 10, "bold")).pack(anchor="w")
        tk.Label(sidebar, text="(left-click paints selected tile,\nright-click cycles a tile)",
                 justify="left", fg="#555").pack(anchor="w", pady=(0, 6))

        self.palette_buttons = {}
        for tid in TILE_CYCLE:
            info = TILE_INFO[tid]
            btn = tk.Button(
                sidebar,
                text=f"{tid} - {info['name']}",
                anchor="w",
                width=16,
                bg=info["color"],
                fg="white" if tid != 0 else "black",
                relief="sunken" if tid == self.selected_tile else "raised",
                command=lambda t=tid: self.select_tile(t)
            )
            btn.pack(fill="x", pady=1)
            self.palette_buttons[tid] = btn

        tk.Frame(sidebar, height=12).pack()

        tk.Button(sidebar, text="Import C Array", command=self.import_map).pack(fill="x", pady=2)
        tk.Button(sidebar, text="Save C Array", command=self.save).pack(fill="x", pady=2)
        tk.Button(sidebar, text="Clear Map", command=self.clear_map).pack(fill="x", pady=2)

        for tid in TILE_CYCLE:
            root.bind(str(tid), lambda e, t=tid: self.select_tile(t))

        self.status = tk.Label(sidebar, text="", anchor="w", justify="left", fg="#333")
        self.status.pack(anchor="w", pady=(12, 0))

        self.draw()

    def select_tile(self, tid):
        self.selected_tile = tid
        for t, btn in self.palette_buttons.items():
            btn.config(relief="sunken" if t == tid else "raised")

    def draw(self):
        self.canvas.delete("all")

        for x in range(MAP_WIDTH):
            for y in range(MAP_HEIGHT):
                v = self.map[x][y]
                self.draw_tile(x, y, v)

    def draw_tile(self, x, y, v):
        x0 = x * TILE_SIZE
        y0 = y * TILE_SIZE
        x1 = x0 + TILE_SIZE
        y1 = y0 + TILE_SIZE

        info = TILE_INFO.get(v)
        color = info["color"] if info else "magenta"

        if v in (6, 7, 8, 9):
            self.canvas.create_rectangle(x0, y0, x1, y1, fill=TILE_INFO[0]["color"], outline="")

            if v == 6 or v == 8:
                points = [x1, y0, x1, y1, x0, y0]
            else:
                points = [x0, y0, x0, y1, x1, y0]

            self.canvas.create_polygon(points, fill=color, outline="")
            if v == 6 or v == 8:
                self.canvas.create_line(x0, y1, x1, y0, fill="#ff5555", width=2)
            else:
                self.canvas.create_line(x0, y0, x1, y1, fill="#ff5555", width=2)

            if v == 8 or v == 9:
                self.canvas.create_text(x0 + TILE_SIZE / 2, y0 + TILE_SIZE / 2,
                                         text="M", fill="white", font=("TkDefaultFont", 8, "bold"))

            self.canvas.create_rectangle(x0, y0, x1, y1, outline="gray")
        else:
            self.canvas.create_rectangle(x0, y0, x1, y1, fill=color, outline="gray")
            if v == 5:
                self.canvas.create_oval(x0 + 6, y0 + 6, x1 - 6, y1 - 6, outline="#5a3315", width=2)
            elif v == 4:
                self.canvas.create_rectangle(x0 + 5, y0 + 5, x1 - 5, y1 - 5,
                                              outline="#dcdcff", width=1, dash=(2, 2))
                self.canvas.create_line(x0 + 5, y0 + 5, x1 - 5, y1 - 5, fill="#dcdcff", width=1)
                self.canvas.create_line(x1 - 5, y0 + 5, x0 + 5, y1 - 5, fill="#dcdcff", width=1)

    def get_tile(self, event):
        x = event.x // TILE_SIZE
        y = event.y // TILE_SIZE

        if 0 <= x < MAP_WIDTH and 0 <= y < MAP_HEIGHT:
            return x, y
        return None, None

    def paint(self, event):
        x, y = self.get_tile(event)
        if x is None:
            return
        if self.map[x][y] != self.selected_tile:
            self.map[x][y] = self.selected_tile
            self.draw_tile(x, y, self.selected_tile)
        self.status.config(text=f"({x},{y}) = {self.selected_tile}")

    def cycle(self, event):
        x, y = self.get_tile(event)
        if x is None:
            return

        cur = self.map[x][y]
        if cur in TILE_CYCLE:
            idx = (TILE_CYCLE.index(cur) + 1) % len(TILE_CYCLE)
        else:
            idx = 0
        self.map[x][y] = TILE_CYCLE[idx]
        self.draw_tile(x, y, self.map[x][y])
        self.status.config(text=f"({x},{y}) = {self.map[x][y]}")

    def clear_map(self):
        self.map = [[0 for _ in range(MAP_HEIGHT)] for _ in range(MAP_WIDTH)]
        self.draw()

    def import_map(self):
        popup = tk.Toplevel(self.root)
        popup.title("Paste C Array")

        txt = tk.Text(popup, width=80, height=30)
        txt.pack()

        def load():
            try:
                data = txt.get("1.0", tk.END)
                self.map = parse_c_array(data, MAP_WIDTH, MAP_HEIGHT)
                self.draw()
                popup.destroy()
            except Exception as e:
                self.status.config(text=f"Import error: {e}")
                print("Import error:", e)

        tk.Button(popup, text="Load", command=load).pack()

    def save(self):
        popup = tk.Toplevel(self.root)
        popup.title("C Array Output")

        lines = ["int map[MAP_WIDTH][MAP_HEIGHT] = {"]
        for y in range(MAP_HEIGHT):
            row = [str(self.map[x][y]) for x in range(MAP_WIDTH)]
            lines.append("    {" + ",".join(row) + "},")
        lines.append("};")
        out = "\n".join(lines)

        txt = tk.Text(popup, width=90, height=30)
        txt.pack()
        txt.insert("1.0", out)

        print(out)


if __name__ == "__main__":
    root = tk.Tk()
    app = MapEditor(root)
    root.mainloop()