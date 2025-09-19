import matplotlib.pyplot as plt
import pandas as pd
import os
import glob
import re  # Import regular expressions module

# --- Configuration ---
# Directory containing your .dat files
RESULTS_DIR = "./" # Use "results" or "." if files are in the same dir as script
# The specific run number you want to plot (set to None to find any run)
# Setting it helps if you have results from multiple runs for the same speed
RNG_RUN_FILTER = 17 # Set to a number (e.g., 17) or None

# The handover algorithm to plot
HANDOVER_ALGO = "A3RSRP"
# Speeds to plot
speeds_to_plot = [10, 50, 100]
# --- End Configuration ---

# --- Plotting ---
fig, ax = plt.subplots(figsize=(12, 6))
title_parts = [] # To build a dynamic title

print(f"Searching for Throughput files in '{RESULTS_DIR}' for:")
print(f"  Algorithm: {HANDOVER_ALGO}")
print(f"  Speeds: {speeds_to_plot}")
print(f"  Run Filter: {'Any' if RNG_RUN_FILTER is None else RNG_RUN_FILTER}")
print("-" * 20)

plot_successful = False

# Loop through the required speeds
for speed in speeds_to_plot:
    # Construct the glob pattern using wildcards for run (if filter is None) and IMSI
    run_pattern = str(RNG_RUN_FILTER) if RNG_RUN_FILTER is not None else '*'

    # Update pattern for throughput files
    pattern = os.path.join(
        RESULTS_DIR,
        f"{HANDOVER_ALGO}_speed{speed}_run{run_pattern}_throughput_maxHO_ue*.dat" # Changed _rsrp_ to _throughput_
    )

    print(f"Searching for speed {speed} m/s with pattern: {pattern}")
    found_files = glob.glob(pattern)

    if len(found_files) >= 1:
        # If multiple files match, select the first one found
        filepath = found_files[0]
        print(f"  Using file: {filepath}")

        # --- Extract IMSI and Run from filename ---
        # Update regex for throughput filename structure
        match = re.search(r"_run(\d+)_throughput_maxHO_ue(\d+)\.dat$", filepath) # Changed _rsrp_ to _throughput_
        current_imsi = None
        current_rng_run = None
        if match:
            current_rng_run = int(match.group(1))
            current_imsi = int(match.group(2))
            print(f"    Extracted Run: {current_rng_run}, IMSI: {current_imsi}")
            # Add info for the title/legend
            title_parts.append(f"S{speed} R{current_rng_run} U{current_imsi}")
            line_label = f'{speed} m/s (UE {current_imsi}, Run {current_rng_run})'
        else:
            print(f"  WARNING: Could not extract IMSI or Run from filename: {filepath}. Using basic label.")
            line_label = f'{speed} m/s (File: {os.path.basename(filepath)})'
        # --- End Extraction ---

        # --- REMOVED CONSISTENCY CHECK ---

        try:
            # Read the data using pandas
            data = pd.read_csv(
                filepath,
                sep='\t',
                comment='#',
                header=None,
                skipinitialspace=True
            )
            # Update column names for throughput file
            data.columns = ['Time', 'Throughput_Mbps']

            # Plot Time vs Throughput
            ax.plot(data['Time'], data['Throughput_Mbps'], label=line_label)
            plot_successful = True

        except FileNotFoundError:
            print(f"  ERROR: File found by glob but couldn't be opened: {filepath}")
        except Exception as e:
            print(f"  ERROR: Could not read or plot file {filepath}: {e}")

    else: # No files found for this speed matching the pattern
        print(f"  ERROR: No file found matching pattern for speed {speed} m/s.")

print("-" * 20)

# --- Customize Plot ---
if plot_successful:
    ax.set_xlabel("Time (s)")
    # Update Y-axis label
    ax.set_ylabel("Instantaneous Throughput (Mbps)")
    # Create a more generic title if different UEs/Runs were plotted
    plot_title = f"Throughput Traces ({HANDOVER_ALGO})" # Updated title text
    if title_parts:
         plot_title += f" [{', '.join(title_parts)}]" # Add details like [S10 R17 U24, S50 R17 U13, ...]
    ax.set_title(plot_title)
    ax.grid(True)
    ax.legend(fontsize='small')
    # Optional: Adjust y-axis limits if needed, e.g., ax.set_ylim(0, 1.5)

    # --- Save and Show ---
    # Create a generic output filename
    output_filename = f"graph_throughput_comparison_{HANDOVER_ALGO}" # Updated filename
    if RNG_RUN_FILTER is not None:
        output_filename += f"_run{RNG_RUN_FILTER}"
    output_filename += ".png"

    plt.savefig(output_filename)
    print(f"Saved Throughput plot comparison to {output_filename}") # Updated message
    plt.show()
else:
    print("No data was successfully plotted. Skipping plot display and saving.")