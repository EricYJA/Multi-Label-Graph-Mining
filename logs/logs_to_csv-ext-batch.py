import re
import csv
import sys
import os

def parse_log(log):
    steps = {}
    current_step = None
    current_batch = None

    # Regex for the start of a step
    step_start_re = re.compile(r"=+\s*Step (\d+)\s+Starts\s*=+")
    # Regex for the three desired fields
    input_re = re.compile(r"batched input freq_patterns size:\s*(\d+)")
    vmrss_re = re.compile(r"proc_mem after batch extension - VmRSS:\s*(\d+)")
    output_re = re.compile(r"batched output candidate_patterns size:\s*(\d+)")

    for line in log.splitlines():
        # Look for the start of a new step
        m_step = step_start_re.search(line)
        if m_step:
            current_step = m_step.group(1)
            steps[current_step] = []
            current_batch = None
            continue

        if current_step is None:
            continue

        # When a batched input freq_patterns size is found, start a new batch record
        m_in = input_re.search(line)
        if m_in:
            current_batch = {'input': m_in.group(1)}
            continue

        # Look for the VmRSS value
        m_vmrss = vmrss_re.search(line)
        if current_batch is not None and m_vmrss:
            current_batch['vmrss'] = m_vmrss.group(1)
            continue

        # Look for the batched output candidate_patterns size
        m_out = output_re.search(line)
        if current_batch is not None and m_out:
            current_batch['output'] = m_out.group(1)
            # Save the complete triple and reset current_batch
            steps[current_step].append(current_batch)
            current_batch = None
            continue

    return steps

def main(log_file):
    with open(log_file, 'r') as f:
        log = f.read()
    steps = parse_log(log)
    # Determine the maximum number of batch extension triples across all steps
    max_batches = max((len(batches) for batches in steps.values()), default=0)
    # Build CSV header: one column for step and then three columns for each batch number
    header = ['step']
    for i in range(1, max_batches + 1):
        header.append(f"{i} batched input freq_patterns size")
        header.append(f"{i} batched output candidate_patterns size")
        header.append(f"{i} proc_mem after batch extension - VmRSS")

    base = os.path.splitext(log_file)[0]
    csv_file = base + ".csv"
    with open(csv_file, 'w', newline='') as csvf:
        writer = csv.writer(csvf)
        writer.writerow(header)
        # Write rows for each step in numeric order
        for step in sorted(steps, key=int):
            row = [step]
            batches = steps[step]
            for i in range(max_batches):
                if i < len(batches):
                    # Order the triple as input, output, then vmrss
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