# Draws a crisp 32x32 pixel-art app icon scaled 32x to 1024x1024 (opaque RGB PNG, no external libs).
# Dual-screen handheld motif with a cosmic night sky & golden star/globe inspired by retro RPGs.
import zlib, struct, sys

W, H = 32, 32
S = 32  # 32 * 32 = 1024

BG_TOP = (20, 22, 46)
BG_BOT = (13, 14, 30)
SHELL  = (42, 46, 78)
SHELL_HI = (68, 74, 118)
SHELL_SH = (24, 26, 48)
HINGE  = (18, 20, 36)
GOLD   = (248, 198, 66)
GOLD_HI = (255, 236, 152)
RED    = (226, 76, 76)
BLUE   = (76, 156, 236)
GREEN  = (88, 204, 128)
SKY1   = (38, 66, 134)
SKY2   = (58, 108, 184)
GRASS  = (76, 168, 92)
GRASS2 = (54, 134, 72)
PANEL  = (26, 30, 56)
CREAM  = (244, 240, 224)

grid = [[BG_TOP if y < 16 else BG_BOT for x in range(W)] for y in range(H)]

def fill(x0, y0, x1, y1, col):
    for y in range(max(0, y0), min(H, y1)):
        for x in range(max(0, x0), min(W, x1)):
            grid[y][x] = col

# Subtle starfield background
for sx, sy in [(3,3),(27,4),(5,12),(28,11),(4,25),(27,27),(2,18),(29,21)]:
    grid[sy][sx] = (120, 136, 196)
for sx, sy in [(26,3),(4,6),(28,25)]:
    grid[sy][sx] = GOLD_HI

# Clamshell dual-screen body
fill(5, 3, 27, 15, SHELL)      # top half
fill(6, 2, 26, 3, SHELL_HI)
fill(5, 15, 27, 17, HINGE)     # fold crease
fill(5, 17, 27, 29, SHELL)     # bottom half
fill(6, 29, 26, 30, SHELL_SH)
# Hinge gold pins
grid[15][8] = GOLD; grid[16][8] = GOLD
grid[15][23] = GOLD; grid[16][23] = GOLD

# Top widescreen display (retro landscape + golden star)
fill(7, 4, 25, 14, SKY1)
fill(7, 8, 25, 11, SKY2)
fill(7, 11, 25, 14, GRASS)
fill(7, 13, 25, 14, GRASS2)
# Golden PSI/comet emblem on top screen
fill(15, 6, 17, 10, GOLD)
fill(14, 7, 18, 9, GOLD)
grid[7][15] = GOLD_HI; grid[7][16] = GOLD_HI
# Little red/blue pixel hero silhouette on grass
fill(10, 10, 12, 11, RED)
fill(10, 11, 12, 12, CREAM)
fill(10, 12, 12, 13, BLUE)

# Bottom companion display (centered between D-pad & A/B buttons)
fill(11, 18, 21, 27, PANEL)
# Mini party/HP bars inside bottom screen
fill(12, 19, 20, 21, GOLD)
fill(12, 22, 18, 23, GREEN)
fill(12, 24, 17, 25, BLUE)
fill(12, 26, 19, 26, CREAM)

# Left D-pad
fill(7, 21, 10, 22, CREAM)
fill(8, 20, 9, 23, CREAM)
# Right A/B buttons
grid[21][24] = RED
grid[22][23] = GOLD
grid[20][23] = BLUE
grid[21][22] = GREEN

# Scale up 32x -> 1024x1024
rows = []
for y in range(H):
    line = bytearray()
    for x in range(W):
        line += bytes(grid[y][x]) * S
    rows += [b'\x00' + bytes(line)] * S
raw = b''.join(rows)

def chunk(t, d):
    return struct.pack('>I', len(d)) + t + d + struct.pack('>I', zlib.crc32(t + d) & 0xffffffff)

png = (
    b'\x89PNG\r\n\x1a\n'
    + chunk(b'IHDR', struct.pack('>IIBBBBB', W * S, H * S, 8, 2, 0, 0, 0))
    + chunk(b'IDAT', zlib.compress(raw, 9))
    + chunk(b'IEND', b'')
)
open(sys.argv[1], 'wb').write(png)
