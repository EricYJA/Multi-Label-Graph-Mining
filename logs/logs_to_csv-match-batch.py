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
            # End previous batch if any
            if current_batch is not None and current_step is not None:
                steps[current_step].append(current_batch)
                current_batch = None
            current_step = m_step.group(1)
            steps[current_step] = []
            continue

        m_batch = batch_start_re.search(line)
        if m_batch:
            # Save the current batch if it exists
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

def main(log_file):
    with open(log_file, 'r') as f:
        log = f.read()
    steps = parse_log(log)
    max_batches = max((len(batches) for batches in steps.values()), default=0)

    header = ['step']
    for i in range(1, max_batches + 1):
        header.append(f"{i} batched input candidate_patterns size")
        header.append(f"{i} batched output frequent_patterns size")
        header.append(f"{i} proc_mem after batched matching - VmRSS")

    base = os.path.splitext(log_file)[0]
    csv_file = base + ".csv"
    with open(csv_file, 'w', newline='') as csvf:
        writer = csv.writer(csvf)
        writer.writerow(header)
        for step in sorted(steps, key=int):
            row = [step]
            batches = steps[step]
            for i in range(max_batches):
                if i < len(batches):
                    row.append(batches[i].get('input', ''))
                    row.append(batches[i].get('output', ''))
                    row.append(batches[i].get('vmrss', ''))
                else:
                    row.extend(['', '', ''])
            writer.writerow(row)

if __name__ == '__main__':
    if len(sys.argv) != 2:
        print("Usage: python script.py <log_file>")
        sys.exit(1)
    main(sys.argv[1])