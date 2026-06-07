#!/usr/bin/env python3
"""Backend pentru interfata web Game of Life.

Spre deosebire de motorul JavaScript din browser, acest server ruleaza efectiv
binarul C/MPI (gol_mpi) prin mpirun, colecteaza cadrele scrise de procesele MPI
(frame_NNNNN.pgm, generate prin gather la rank 0) si le trimite browserului ca
animatie, impreuna cu statisticile reale raportate de MPI (numar procese, timp
total, timp de calcul, timp de comunicatie).

Foloseste doar biblioteca standard Python (fara dependinte), ca sa ruleze
identic local si in containerul Docker.
"""

import json
import os
import re
import shutil
import subprocess
import sys
import tempfile
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.dirname(os.path.abspath(__file__))
PROJECT_ROOT = os.path.dirname(ROOT)
MPI_BIN = os.path.join(PROJECT_ROOT, "gol_mpi")
MPI2D_BIN = os.path.join(PROJECT_ROOT, "gol_mpi2d")

PORT = int(os.environ.get("PORT", "8080"))

# Limite de siguranta pentru un demo interactiv (grile mici, raspuns rapid).
MAX_DIM = 256
MAX_STEPS = 400
MAX_PROCS = 32
MAX_FRAMES = 300
VALID_PATTERNS = {"random", "glider", "oscillator"}


def clamp(value, low, high):
    return max(low, min(high, value))


def read_pgm(path):
    """Citeste un PGM binar (P5) si intoarce (rows, cols, sir de '0'/'1')."""
    with open(path, "rb") as f:
        data = f.read()

    # Antet: "P5\n<cols> <rows>\n255\n" urmat de cols*rows octeti.
    if not data.startswith(b"P5"):
        raise ValueError("not a P5 PGM")
    idx = 2
    fields = []
    while len(fields) < 3:
        # sare peste spatii albe
        while idx < len(data) and data[idx:idx + 1].isspace():
            idx += 1
        start = idx
        while idx < len(data) and not data[idx:idx + 1].isspace():
            idx += 1
        fields.append(int(data[start:idx]))
    idx += 1  # consuma exact un caracter de spatiu alb dupa maxval
    cols, rows, _maxval = fields
    pixels = data[idx:idx + cols * rows]
    # 255 -> '1' (viu), 0 -> '0' (mort)
    bitmap = "".join("1" if b else "0" for b in pixels)
    return rows, cols, bitmap


def compile_project():
    """Compileaza gol_serial si gol_mpi ruland 'make' (echivalentul butonului Compileaza)."""
    make = shutil.which("make")
    if make is None:
        raise RuntimeError("make nu a fost gasit in PATH.")
    proc = subprocess.run(
        [make], cwd=PROJECT_ROOT, capture_output=True, text=True, timeout=120
    )
    output = ((proc.stdout or "") + (proc.stderr or "")).strip()
    if not output:
        output = "Binarele sunt deja compilate (nimic de facut)."
    return {
        "ok": proc.returncode == 0,
        "output": output,
        "mpi_bin": os.path.exists(MPI_BIN),
    }


def run_simulation(params):
    rows = clamp(int(params.get("rows", 100)), 5, MAX_DIM)
    cols = clamp(int(params.get("cols", 100)), 5, MAX_DIM)
    steps = clamp(int(params.get("steps", 100)), 1, MAX_STEPS)
    procs = clamp(int(params.get("procs", 4)), 1, MAX_PROCS)
    seed = clamp(int(params.get("seed", 1)), 0, 2_000_000_000)
    pattern = params.get("pattern", "random")
    if pattern not in VALID_PATTERNS:
        pattern = "random"

    # Varianta MPI: 1D pe linii (gol_mpi) sau 2D carteziana (gol_mpi2d).
    variant = "2d" if str(params.get("variant", "1d")) == "2d" else "1d"
    binary = MPI2D_BIN if variant == "2d" else MPI_BIN
    bin_name = os.path.basename(binary)

    # gol_mpi cere ca numarul de linii sa fie >= numarul de procese.
    procs = min(procs, rows)

    # Alegem cat de des salvam cadre, ca sa nu depasim MAX_FRAMES.
    every = max(1, -(-(steps + 1) // MAX_FRAMES))  # ceil((steps+1)/MAX_FRAMES)

    if not os.path.exists(binary):
        raise RuntimeError(
            "Binarul %s nu exista. Ruleaza 'make' in radacina proiectului." % bin_name
        )

    mpirun = shutil.which("mpirun")
    if mpirun is None:
        raise RuntimeError("mpirun nu a fost gasit in PATH.")

    cmd = [mpirun, "--oversubscribe"]
    if hasattr(os, "geteuid") and os.geteuid() == 0:
        cmd.append("--allow-run-as-root")
    cmd += [
        "-np", str(procs), binary,
        "--rows", str(rows),
        "--cols", str(cols),
        "--steps", str(steps),
        "--pattern", pattern,
        "--seed", str(seed),
        "--output-every", str(every),
    ]

    workdir = tempfile.mkdtemp(prefix="gol_")
    try:
        proc = subprocess.run(
            cmd, cwd=workdir, capture_output=True, text=True, timeout=120
        )
        if proc.returncode != 0:
            raise RuntimeError(
                "mpirun a esuat (cod %d):\n%s\n%s"
                % (proc.returncode, proc.stdout, proc.stderr)
            )

        # Statistici reale raportate de MPI pe stdout (rank 0).
        meta = {
            "mode": "mpi2d" if variant == "2d" else "mpi",
            "variant": variant,
            "processes": procs,
            "rows": rows,
            "cols": cols,
            "steps": steps,
            "pattern": pattern,
            "seed": seed,
            "every": every,
            "grid": None,
        }
        for key in ("time", "compute", "comm"):
            m = re.search(r"%s=([0-9.]+)" % key, proc.stdout)
            meta[key] = float(m.group(1)) if m else None
        # Pentru 2D, extrage grila de procese (ex. "grid=2x2").
        gm = re.search(r"grid=(\d+x\d+)", proc.stdout)
        if gm:
            meta["grid"] = gm.group(1)

        # Colecteaza cadrele in ordinea generatiilor.
        frame_files = sorted(
            f for f in os.listdir(workdir)
            if f.startswith("frame_") and f.endswith(".pgm")
        )
        frames = []
        generations = []
        for name in frame_files:
            gen = int(name[len("frame_"):-len(".pgm")])
            _r, _c, bitmap = read_pgm(os.path.join(workdir, name))
            frames.append(bitmap)
            generations.append(gen)

        return {"meta": meta, "frames": frames, "generations": generations}
    finally:
        shutil.rmtree(workdir, ignore_errors=True)


class Handler(BaseHTTPRequestHandler):
    def _send_json(self, obj, status=200):
        payload = json.dumps(obj).encode("utf-8")
        self.send_response(status)
        self.send_header("Content-Type", "application/json; charset=utf-8")
        self.send_header("Content-Length", str(len(payload)))
        self.end_headers()
        self.wfile.write(payload)

    def _send_file(self, path, content_type):
        with open(path, "rb") as f:
            body = f.read()
        self.send_response(200)
        self.send_header("Content-Type", content_type)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def do_GET(self):
        if self.path in ("/", "/index.html"):
            self._send_file(os.path.join(ROOT, "index.html"), "text/html; charset=utf-8")
        elif self.path == "/health":
            self._send_json({"ok": True, "mpi_bin": os.path.exists(MPI_BIN)})
        else:
            self.send_error(404, "Not found")

    def do_POST(self):
        try:
            if self.path == "/api/compile":
                self._send_json(compile_project())
                return
            if self.path == "/api/simulate":
                length = int(self.headers.get("Content-Length", "0"))
                body = self.rfile.read(length) if length else b"{}"
                params = json.loads(body or b"{}")
                self._send_json(run_simulation(params))
                return
            self.send_error(404, "Not found")
        except Exception as exc:  # raporteaza eroarea catre browser
            self._send_json({"error": str(exc)}, status=400)

    def log_message(self, fmt, *args):
        sys.stderr.write("[server] " + (fmt % args) + "\n")


def main():
    server = ThreadingHTTPServer(("0.0.0.0", PORT), Handler)
    print("Game of Life - backend MPI")
    print("  binar gol_mpi: %s (%s)" % (MPI_BIN, "gasit" if os.path.exists(MPI_BIN) else "LIPSA - ruleaza make"))
    print("  deschide in browser: http://localhost:%d" % PORT)
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        print("\nopresc serverul")
        server.shutdown()


if __name__ == "__main__":
    main()
