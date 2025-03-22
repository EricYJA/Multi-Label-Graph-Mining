import re
import csv
import sys
import os

def parse_log(log):
    steps = {}
    current_step = None
    current_batch = None

    # Regex to detect the start of a step
    step_start_re = re.compile(r"=+\s*Step\s+(\d+)\s+Starts\s*=+")
    # Regex to detect the start of a matching batch block
    batch_start_re = re.compile(r"^--------\s*batch\s+\d+\s+starts with candidate_pattern_process_counter:")
    # Regex patterns for the three fields we need
    input_re = re.compile(r"batched input candidate_patterns size:\s*(\d+)")
    output_re = re.compile(r"batched output frequent_patterns size:\s*(\d+)")
    vmrss_re = re.compile(r"proc_mem after batched matching - VmRSS:\s*(\d+)")

    for line in log.splitlines():
        m_step = step_start_re.search(line)
        if m_step:
            if current_batch is not None and current_step is not None:
                steps[current_step].append(current_batch)
                current_batch = None
            current_step = m_step.group(1)
            steps[current_step] = []
            continue

        m_batch = batch_start_re.search(line)
        if m_batch:
            if current_batch is not None and current_step is not None:
                steps[current_step].append(current_batch)
            current_batch = {}
            continue

        if current_batch is not None:
            m_input = input_re.search(line)
            if m_input and 'input' not in current_batch:
                current_batch['input'] = m_input.group(1)
                continue

            m_output = output_re.search(line)
            if m_output and 'output' not in current_batch:
                current_batch['output'] = m_output.group(1)
                continue

            m_vmrss = vmrss_re.search(line)
            if m_vmrss and 'vmrss' not in current_batch:
                current_batch['vmrss'] = m_vmrss.group(1)
                continue

    if current_batch is not None and current_step is not None:
        steps[current_step].append(current_batch)
    return steps

def write_aggregated_csv(steps, csv_file):
    # Define header as requested.
    header = [
        "Step",
        "Total input candidate pattern size",
        "Total matching Batch Count",
        "Batch Input candidate pattern size",
        "Batch Avg output frequent pattern size",
        "Batch Max/Min output frequent pattern size",
        "Avg batch nproc_mem_read matching",
        "Max/Min batch proc_mem_read matching"
    ]
    
    with open(csv_file, 'w', newline='') as csvf:
        writer = csv.writer(csvf)
        writer.writerow(header)
        for step in sorted(steps, key=int):
            batches = steps[step]
            # Convert values to integers if available.
            input_sizes = [int(b['input']) for b in batches if 'input' in b]
            output_sizes = [int(b['output']) for b in batches if 'output' in b]
            vmrss_values = [int(b['vmrss']) for b in batches if 'vmrss' in b]
            
            total_input = sum(input_sizes)
            batch_count = len(batches)
            avg_input = total_input / batch_count if batch_count else 0
            avg_output = sum(output_sizes) / len(output_sizes) if output_sizes else 0
            max_output = max(output_sizes) if output_sizes else 0
            min_output = min(output_sizes) if output_sizes else 0
            avg_vmrss = sum(vmrss_values) / len(vmrss_values) if vmrss_values else 0
            max_vmrss = max(vmrss_values) if vmrss_values else 0
            min_vmrss = min(vmrss_values) if vmrss_values else 0
            
            row = [
                f"Step {step}",
                total_input,
                batch_count,
                round(avg_input, 2),
                round(avg_output, 2),
                f"{max_output}/{min_output}",
                round(avg_vmrss, 2),
                f"{max_vmrss}/{min_vmrss}"
            ]
            writer.writerow(row)

def main(log_file):
    with open(log_file, 'r') as f:
        log = f.read()
    steps = parse_log(log)
    base = os.path.splitext(log_file)[0]
    csv_file = base + ".csv"
    write_aggregated_csv(steps, csv_file)

if __name__ == '__main__':
    if len(sys.argv) != 2:
        print("Usage: python script.py <log_file>")
        sys.exit(1)
    main(sys.argv[1])