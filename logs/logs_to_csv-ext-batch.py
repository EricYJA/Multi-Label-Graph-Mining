import re
import csv
import sys
import os

def parse_log(log):
    steps = {}
    current_step = None
    current_batch = None

    # Pattern for the start of a step.
    step_start_re = re.compile(r"=+\s*Step (\d+)\s+Starts\s*=+")
    # Patterns for the three desired fields.
    input_re = re.compile(r"batched input freq_patterns size:\s*(\d+)")
    vmrss_re = re.compile(r"proc_mem after batch extension - VmRSS:\s*(\d+)")
    output_re = re.compile(r"batched output candidate_patterns size:\s*(\d+)")

    for line in log.splitlines():
        m_step = step_start_re.search(line)
        if m_step:
            current_step = m_step.group(1)
            steps[current_step] = []
            current_batch = None
            continue

        if current_step is None:
            continue

        m_in = input_re.search(line)
        if m_in:
            current_batch = {'input': int(m_in.group(1))}
            continue

        m_vmrss = vmrss_re.search(line)
        if current_batch is not None and m_vmrss:
            current_batch['vmrss'] = int(m_vmrss.group(1))
            continue

        m_out = output_re.search(line)
        if current_batch is not None and m_out:
            current_batch['output'] = int(m_out.group(1))
            steps[current_step].append(current_batch)
            current_batch = None
            continue

    return steps

def aggregate_batches(batches):
    # Calculate aggregates: total input, count, average input, average output,
    # maximum and minimum output, average vmrss, maximum and minimum vmrss.
    total_input = sum(batch['input'] for batch in batches)
    count = len(batches)
    avg_input = total_input / count if count > 0 else 0

    total_output = sum(batch['output'] for batch in batches)
    avg_output = total_output / count if count > 0 else 0
    max_output = max(batch['output'] for batch in batches) if count > 0 else 0
    min_output = min(batch['output'] for batch in batches) if count > 0 else 0

    total_vmrss = sum(batch['vmrss'] for batch in batches)
    avg_vmrss = total_vmrss / count if count > 0 else 0
    max_vmrss = max(batch['vmrss'] for batch in batches) if count > 0 else 0
    min_vmrss = min(batch['vmrss'] for batch in batches) if count > 0 else 0

    return total_input, count, avg_input, avg_output, max_output, min_output, avg_vmrss, max_vmrss, min_vmrss

def main(log_file):
    with open(log_file, 'r') as f:
        log = f.read()

    steps = parse_log(log)
    csv_file = os.path.splitext(log_file)[0] + ".csv"
    header = [
        "Step",
        "Total input frequent pattern size",
        "Total Batch Count",
        "Batch Input frequent pattern size",
        "Batch Avg output candidate pattern size",
        "Batch Max/Min output candidate pattern size",
        "Avg batch proc_mem_read extension",
        "Max/Min batch proc_mem_read extension"
    ]

    with open(csv_file, 'w', newline='') as csvf:
        writer = csv.writer(csvf)
        writer.writerow(header)
        # Process steps in numeric order.
        for step in sorted(steps, key=int):
            batches = steps[step]
            total_input, count, avg_input, avg_output, max_output, min_output, avg_vmrss, max_vmrss, min_vmrss = aggregate_batches(batches)
            row = [
                f"Step {step}",
                total_input,
                count,
                f"{avg_input:.2f}",
                f"{avg_output:.2f}",
                f"{max_output}/{min_output}",
                f"{avg_vmrss:.2f}",
                f"{max_vmrss}/{min_vmrss}"
            ]
            writer.writerow(row)

if __name__ == '__main__':
    if len(sys.argv) != 2:
        print("Usage: python script.py <log_file>")
        sys.exit(1)
    main(sys.argv[1])