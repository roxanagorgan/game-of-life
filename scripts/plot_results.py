#!/usr/bin/env python3
import csv
from pathlib import Path

import matplotlib.pyplot as plt


def read_csv(path):
    with open(path, newline="", encoding="utf-8") as f:
        return list(csv.DictReader(f))


def plot_strong(path):
    rows = read_csv(path)
    p = [int(r["processes"]) for r in rows]
    t = [float(r["total_time"]) for r in rows]
    compute = [float(r["compute_time"]) for r in rows]
    comm = [float(r["comm_time"]) for r in rows]
    base = t[0]
    speedup = [base / x for x in t]
    efficiency = [s / proc for s, proc in zip(speedup, p)]

    plt.figure()
    plt.plot(p, speedup, marker="o")
    plt.xlabel("Procese")
    plt.ylabel("Speedup")
    plt.title("Strong scaling - speedup")
    plt.grid(True)
    plt.savefig("results/strong_speedup.png", dpi=160, bbox_inches="tight")

    plt.figure()
    plt.plot(p, efficiency, marker="o")
    plt.xlabel("Procese")
    plt.ylabel("Eficienta")
    plt.title("Strong scaling - eficienta")
    plt.grid(True)
    plt.savefig("results/strong_efficiency.png", dpi=160, bbox_inches="tight")

    plt.figure()
    plt.plot(p, compute, marker="o", label="calcul")
    plt.plot(p, comm, marker="o", label="comunicatie")
    plt.xlabel("Procese")
    plt.ylabel("Timp (s)")
    plt.title("Timp calcul vs. comunicatie")
    plt.legend()
    plt.grid(True)
    plt.savefig("results/strong_compute_comm.png", dpi=160, bbox_inches="tight")


def plot_weak(path):
    rows = read_csv(path)
    p = [int(r["processes"]) for r in rows]
    t = [float(r["total_time"]) for r in rows]

    plt.figure()
    plt.plot(p, t, marker="o")
    plt.xlabel("Procese")
    plt.ylabel("Timp total (s)")
    plt.title("Weak scaling - timp total")
    plt.grid(True)
    plt.savefig("results/weak_time.png", dpi=160, bbox_inches="tight")


def main():
    strong = Path("results/strong_scaling.csv")
    weak = Path("results/weak_scaling.csv")
    if strong.exists():
        plot_strong(strong)
    if weak.exists():
        plot_weak(weak)
    if not strong.exists() and not weak.exists():
        raise SystemExit("Nu exista CSV-uri in results/. Ruleaza mai intai scripturile de scaling.")


if __name__ == "__main__":
    main()
