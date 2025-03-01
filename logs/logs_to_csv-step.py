import re
import csv
import sys
import os

def parse_log(log):
    steps = {}
    current_step = None
    step_start_re = re.compile(r"=+\s*Step (\d+)\s+Starts\s*=+")
    candidate_pattern_re = re.compile(r"Step (\d+): candidate_patterns size:\s*(\d+)")
    frequent_pattern_re = re.compile(r"Step (\d+): frequent_patterns size:\s*(\d+)")
    proc_mem_extension_re = re.compile(r"proc_mem after extension - VmRSS:\s*([\d]+)")
    # proc_mem_labeling_re = re.compile(r"proc_mem after labeling generation - VmSize:\s*([\d]+)")
    proc_mem_all_re = re.compile(r"proc_mem after all matching - VmRSS:\s*([\d]+)")
    
    for line in log.splitlines():
        step_match = step_start_re.search(line)
        if step_match:
            current_step = step_match.group(1)
            if current_step not in steps:
                steps[current_step] = {}
            continue

        candidate_match = candidate_pattern_re.search(line)
        if candidate_match:
            step = candidate_match.group(1)
            if step not in steps:
                steps[step] = {}
            if 'candidate_pattern_size' not in steps[step]:
                steps[step]['candidate_pattern_size'] = candidate_match.group(2)
            continue

        frequent_match = frequent_pattern_re.search(line)
        if frequent_match:
            step = frequent_match.group(1)
            if step not in steps:
                steps[step] = {}
            if 'frequent_pattern_size' not in steps[step]:
                steps[step]['frequent_pattern_size'] = frequent_match.group(2)
            continue

        if current_step is not None:
            mem_ext_match = proc_mem_extension_re.search(line)
            if mem_ext_match and 'proc_mem_after_extension' not in steps[current_step]:
                steps[current_step]['proc_mem_after_extension'] = mem_ext_match.group(1)
                continue

            # mem_lab_match = proc_mem_labeling_re.search(line)
            # if mem_lab_match and 'proc_mem_after_labeling_generation' not in steps[current_step]:
            #     steps[current_step]['proc_mem_after_labeling_generation'] = mem_lab_match.group(1)
            #     continue

            mem_all_match = proc_mem_all_re.search(line)
            if mem_all_match and 'proc_mem_after_all_matching' not in steps[current_step]:
                steps[current_step]['proc_mem_after_all_matching'] = mem_all_match.group(1)
                continue
    return steps

def main(log_file):
    with open(log_file, 'r') as f:
        log = f.read()
    steps = parse_log(log)
    base = os.path.splitext(log_file)[0]
    csv_file = base + ".csv"
    with open(csv_file, 'w', newline='') as csvf:
        writer = csv.writer(csvf)
        writer.writerow(['step', 'frequent_pattern_size', 'candidate_pattern_size',
                         'proc_mem after extension', # 'proc_mem after labeling generation',
                         'proc_mem after all matching'])
        for step in sorted(steps, key=int):
            row = [
                step,
                steps[step].get('frequent_pattern_size', ''),
                steps[step].get('candidate_pattern_size', ''),
                steps[step].get('proc_mem_after_extension', ''),
                # steps[step].get('proc_mem_after_labeling_generation', ''),
                steps[step].get('proc_mem_after_all_matching', '')
            ]
            writer.writerow(row)

if __name__ == '__main__':
    if len(sys.argv) != 2:
        print("Usage: python script.py <log_file>")
        sys.exit(1)
    main(sys.argv[1])