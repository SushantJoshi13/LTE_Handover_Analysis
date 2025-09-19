# LTE Handover Analysis

NS-3 simulation framework for evaluating LTE handover algorithms (A2-A4-RSRQ and A3-RSRP) with detailed analysis of SINR, RSRP, throughput, and handover performance across varying UE speeds and network conditions.

## Table of Contents
- [Project Overview](#project-overview)
- [Prerequisites](#prerequisites)
- [Simulation Parameters](#simulation-parameters)
- [Usage](#usage)
- [Generating Graphs](#generating-graphs)
  - [Graph 1: SINR REM](#graph-1-sinr-rem)
  - [Graph 2: RSRP Trace for UEx](#graph-2-rsrp-trace-for-uex)
  - [Graph 3: Instantaneous Throughput Trace](#graph-3-instantaneous-throughput-trace)
  - [Graph 4: Hysteresis vs. Handovers](#graph-4-hysteresis-vs-handovers)
  - [Graph 5: Offset vs. Handovers](#graph-5-offset-vs-handovers)
  - [Graph 6: Aggregate System Throughput](#graph-6-aggregate-system-throughput)
- [Scripts & Tools](#scripts--tools)
- [References](#references)

---

## Project Overview
This project implements and evaluates two LTE handover algorithms in NS-3:
- **A2-A4-RSRQ** algorithm
- **A3-RSRP (strongest cell)** algorithm

We simulate an 8-cell LTE network, varying UE mobility speeds (**10, 50, 100 m/s**) and RNG seeds to compare performance metrics:
- SINR Radio Environment Map (REM)
- RSRP trace
- Throughput
- Handover statistics

---

## Prerequisites
- **NS-3** (v3.xx or later) with LENA + X2 support
- **GNU toolchain**: `g++`, `make`, `python3`, `gnuplot`
- **Python 3**: with `matplotlib`, `pandas`

---

## Simulation Parameters

| Parameter                   | Value                                           |
|----------------------------|--------------------------------------------------|
| Number of eNBs             | 8                                                |
| UEs per eNB                | 3                                                |
| DL UDP flow per UE         | 1.2 Mbps (1500 bytes every 10 ms)                |
| Inter-site distance        | 250 m                                            |
| eNB Tx Power               | 20 dBm                                           |
| UE Speeds                  | 10, 50, 100 m/s                                  |
| Mobility Model             | `RandomWalk2d` within 8-cell bounds              |
| Placement                  | Random within 100 m of serving eNB              |
| RBs                        | 50 DL, 50 UL (FDD)                               |
| Scheduler                  | Proportional Fair                                |
| Simulation Time            | 10 seconds                                       |
| RNG Seeds                  | 5 seeds (e.g., RngRun = last two digits of roll number) |

---

## Usage

### Running the Simulation Scripts

We use two simulation scripts:
- `Task1.cc` &rarr; **Graph 1 (REM Plot)**
- `Task2_6.cc` &rarr; **Graphs 2 to 6**

#### Graph 1:
```bash
./ns3 run scratch/Task1.cc
```

#### Graphs 2 to 6:
```bash
./ns3 run "scratch/Task2_6 --HandoverAlgorithm=<algo> --Speed=<speed> --RngRun=<seed>"
```
- `<algo>`: `A3`, `A2A4`, or `NoOp`
- `<speed>`: `10`, `50`, or `100`
- `<seed>`: `1` to `5`

---

## Generating Graphs

### Graph 1: SINR REM
After running `Task1.cc`, the file `rem.out` is created. To visualize it:

Launch Gnuplot:
```bash
gnuplot
```
Then enter:
```gnuplot
plot 'rem.out' using ($1):($2):(10*log10($4)) with image title 'Data from rem.out'
```
This will generate the SINR Radio Environment Map.

---

### Graph 2: RSRP Trace for UEx with Most Handovers
After executing `Task2_6.cc`, a file like the following appears in `result/`:
```
A3RSRP_speed*_run*_rsrp_maxHO_ue*.dat
```
To plot the graph:
```bash
python3 plotGraph2.py
```
This shows RSRP fluctuations over time for the UE with the most handovers.

---

### Graph 3: Instantaneous Throughput Trace
After running `Task2_6.cc`, the trace file:
```
A3RSRP_speed*_run*_throughput_maxHO_ue*.dat
```
is created in `result/`. To plot:
```bash
python3 plotGraph3.py
```
This shows throughput (in Mbps) vs. time (seconds) for UE speeds: 10, 50, 100 m/s.

---

### Graph 4: Hysteresis vs. Handovers

Using **A3-RSRP** algorithm:
- Run `Task2_6.cc` for speeds: 10, 50, 100 m/s
- For each, try hysteresis values: **1, 3, 6 dB**
- Average handovers over 5 seeds

Plot with:
```bash
jupyter notebook plotGraph456.ipynb
```
This bar chart shows effect of hysteresis on handover frequency and potential failures.

---

### Graph 5: Offset vs. Handovers

Using **A2A4-RSRQ** algorithm:
- Run `Task2_6.cc` for speeds: 10, 50, 100 m/s
- Try offset values: **1, 2, 5 RSRQ**
- Average handovers over 5 seeds

Plot using:
```bash
jupyter notebook plotGraph456.ipynb
```
Helps evaluate the impact of offset on handover count and stability.

---

### Graph 6: UE Speed vs. Average Aggregated Throughput

- Run `Task2_6.cc` for speeds: 10, 50, 100 m/s
- For each speed, test 3 algorithms: `NoOp`, `A3`, `A2A4`
- Use best settings from Graph 4 (Hysteresis) and Graph 5 (Offset)
- For each run, compute total throughput across all 8 eNBs (24 UEs)
- Average across 5 seeds

Plot using the notebook:
```bash
jupyter notebook plotGraph456.ipynb
```
This graph compares how different handover algorithms scale with mobility.

---

## Scripts & Tools

| Script              | Description                                                |
|--------------------|------------------------------------------------------------|
| `run_experiments.sh` | Automates runs over speeds, seeds, and algorithms          |
| `collect_stats.py`   | Parses RLC/RSRP/FlowMonitor logs from NS-3                 |
| `plotGraph2.py`      | Plots RSRP trace for max-HO UE                            |
| `plotGraph3.py`      | Plots throughput trace for max-HO UE                      |
| `plotGraph456.ipynb` | Jupyter notebook to plot Graphs 4, 5, and 6               |
| `gnuplot/*.gp`       | Optional Gnuplot scripts for users preferring gnuplot     |

---

## References
1. 3GPP TS 36.331: RRC Protocol Specifications
2. NS-3 LENA Module Documentation
3. NS-3 Examples: `lena-x2-handover.cc`, `lena-x2-handover-measures.cc`
4. Assignment brief and scripts provided on GC portal
