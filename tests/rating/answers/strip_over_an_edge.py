# The right answer of "A sheet with more than half of it over a sharp edge slides off against friction"
# (ClothFrictionTests.cpp): a strip 1 cm wide of 20 cm, 12 of them over the edge of a flat table, let go from rest.
# A chain of points in the plane of the fall, without the solver: stretch along the strip, bending, weight, the corner and
# the flat of the table, friction. Every step is solved to its end (backward Euler, Newton). In cm, g and s. Needs numpy.
# Arguments: friction, cm between points, steps a second.
import sys
import numpy as np

friction, h, rate = (float(each) for each in sys.argv[1:4])
dt, gap, strip, over = 1.0 / rate, 0.1, 20.0, 12.0
weight, bends, stretches, presses, grips = 0.02, 50.0, 4.9e6, 2e5, 0.5 * dt
n = round(strip / h) + 1
mass = np.full(n, weight * h)
mass[[0, -1]] /= 2
M, down = np.repeat(mass, 2), np.tile([0.0, -981.0], n)
second = np.zeros((n - 2, n))
for i in range(n - 2):
    second[i, i:i + 3] = 1, -2, 1
bending = np.kron(bends / h**3 * second.T @ second, np.eye(2))


def row(shares, way):
    made = np.zeros(2 * n)
    for i, share in shares:
        made[2 * i:2 * i + 2] += share * way
    return made


def contacts(q):
    # The points over the flat (y = 0, x < 0), and the corner (0, 0) under the piece of the strip that lies on it. The way
    # it is pushed goes evenly from piece to piece, as the cloth is round there and not a row of corners.
    p = q.reshape(-1, 2)
    d = np.diff(p, axis=0)
    across = np.stack([-d[:, 1], d[:, 0]], 1)
    at = np.zeros_like(p)
    at[:-1] += across
    at[1:] += across
    at /= np.hypot(*at.T)[:, None]
    found = [(row([(i, 1.0)], np.array([0.0, 1.0])), row([(i, 1.0)], np.array([1.0, 0.0])), p[i, 1])
             for i in range(n) if p[i, 0] < 0 and -gap < p[i, 1] < 2 * gap]
    for i in range(n - 1):
        u = -(p[i] @ d[i]) / (d[i] @ d[i])
        if 0 <= u < 1:
            off = (p[i] + u * d[i]) @ across[i] / np.hypot(*across[i])
            way = (1 - u) * at[i] + u * at[i + 1]
            way /= np.hypot(*way)
            if -gap < off < 2 * gap:
                shares = [(i, 1 - u), (i + 1, u)]
                found.append((row(shares, way), row(shares, np.array([way[1], -way[0]])), off))
    return found


def step(q, v):
    free = q + dt * v + dt * dt * down
    z, pressed = q + dt * v, []
    for _ in range(4 if friction else 1):  # what presses is taken from the round before for the friction
        for _ in range(60):
            G, H = M * (z - free) / dt**2 + bending @ z, np.diag(M / dt**2) + bending
            d = np.diff(z.reshape(-1, 2), axis=0)
            for i, each in enumerate(d):
                long = np.hypot(*each)
                u = each / long
                pull = stretches / h * (long - h) * u
                K = stretches / h * (np.outer(u, u) + max(0.0, 1 - h / long) * (np.eye(2) - np.outer(u, u)))
                a = slice(2 * i, 2 * i + 2)
                b = slice(2 * i + 2, 2 * i + 4)
                G[a] -= pull
                G[b] += pull
                H[a, a] += K
                H[b, b] += K
                H[a, b] -= K
                H[b, a] -= K
            for normal, _, off in contacts(z):
                if off < gap:
                    G -= presses * (gap - off) * normal
                    H += presses * np.outer(normal, normal)
            for along, pressure in pressed:
                slid = along @ (z - q)
                holds = friction * pressure / max(abs(slid), grips)
                G += holds * slid * along
                H += holds * np.outer(along, along)
            moves = np.linalg.solve(H, -G)
            most = np.abs(moves).max()
            z = z + moves * min(1.0, 0.3 / max(most, 1e-30))
            if most < 1e-5:
                break
        pressed = [(along, presses * (gap - off)) for _, along, off in contacts(z) if off < gap]
    return z, (z - q) / dt


q = np.stack([np.linspace(over - strip, over, n), np.full(n, gap)], 1).ravel()
v = np.zeros(2 * n)
t = 0.0
while (q[1::2] > -gap).any() and t < 2.0:
    q, v = step(q, v)
    t += dt
print(f"friction {friction}, points {h} cm, {rate:.0f} steps a second: off after {60 * t:.1f} steps of 1/60 s", flush=True)
